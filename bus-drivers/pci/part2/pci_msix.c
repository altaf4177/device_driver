/*
 * Simple PCI MSI-X (Message Signaled Interrupts Extended) driver example
 * Demonstrates MSI-X allocation, setup, and handling with DMA tables
 */

#include <linux/module.h>
#include <linux/pci.h>
#include <linux/interrupt.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/miscdevice.h>

#define DRIVER_NAME "pci_msix"
#define DEVICE_NAME "pci_msix_dev"
#define VENDOR_ID 0x1234
#define DEVICE_ID 0x5679
#define MAX_MSIX_VECTORS 4

/* MSI-X table entry structure */
struct msix_table_entry {
	u32 msg_addr_low;
	u32 msg_addr_high;
	u32 msg_data;
	u32 vector_control;
};

struct pci_msix_private {
	struct pci_dev *pdev;
	struct miscdevice misc_dev;
	int irq_count;
	int *irq_numbers;
	void **irq_data;
	u8 msix_cap_offset;
	u16 msix_table_size;
	struct msix_table_entry *msix_table;
	dma_addr_t msix_table_dma;
	u32 *msix_pba;
	dma_addr_t msix_pba_dma;
	spinlock_t lock;
	u32 interrupt_count;
	u32 last_vector;
	u32 vector_counts[MAX_MSIX_VECTORS];
	char debug_info[256];
};

/* Forward declarations */
static int msix_probe(struct pci_dev *pdev, const struct pci_device_id *id);
static void msix_remove(struct pci_dev *pdev);
static irqreturn_t msix_handler(int irq, void *dev_id);
static int msix_open(struct inode *inode, struct file *file);
static int msix_release(struct inode *inode, struct file *file);
static ssize_t msix_read(struct file *file, char __user *buf, 
                            size_t count, loff_t *ppos);

static const struct file_operations pci_msix_fops = {
	.owner = THIS_MODULE,
	.open = msix_open,
	.release = msix_release,
	.read = msix_read,
	.llseek = noop_llseek,
};

/* PCI device ID table */
static const struct pci_device_id msix_ids[] = {
	{ PCI_DEVICE(VENDOR_ID, DEVICE_ID) },
	{ 0, }
};
MODULE_DEVICE_TABLE(pci, msix_ids);

/* PCI driver structure */
static struct pci_driver pci_msix_driver = {
	.name = DRIVER_NAME,
	.id_table = msix_ids,
	.probe = msix_probe,
	.remove = msix_remove,
};

/*
 * Setup MSI-X interrupts:
 * 1. Find MSI-X capability
 * 2. Read MSI-X control register
 * 3. Allocate MSI-X vectors
 * 4. Allocate DMA memory for MSI-X table and PBA
 * 5. Setup IRQ handlers
 * 6. Enable MSI-X, disable legacy INTx
 */
static int setup_msix(struct pci_msix_private *priv)
{
	int ret, i;
	u16 msix_control;
	
	/* Find MSI-X capability */
	priv->msix_cap_offset = pci_find_capability(priv->pdev, PCI_CAP_ID_MSIX);
	if (!priv->msix_cap_offset) {
		dev_err(&priv->pdev->dev, "Device does not support MSI-X\n");
		return -ENODEV;
	}
	
	/* Read MSI-X control register */
	ret = pci_read_config_word(priv->pdev, 
	                          priv->msix_cap_offset + PCI_MSIX_FLAGS, 
	                          &msix_control);
	if (ret) {
		dev_err(&priv->pdev->dev, "Failed to read MSI-X control: %d\n", ret);
		return ret;
	}
	
	priv->msix_table_size = (msix_control & PCI_MSIX_FLAGS_QSIZE) + 1;
	
	/* Limit vectors to use */
	priv->irq_count = min((int)priv->msix_table_size, MAX_MSIX_VECTORS);
	
	/* Allocate MSI-X vectors */
	ret = pci_alloc_irq_vectors(priv->pdev, 1, priv->irq_count, PCI_IRQ_MSIX);
	if (ret < 0) {
		dev_err(&priv->pdev->dev, "Failed to allocate MSI-X vectors: %d\n", ret);
		return ret;
	}
	
	priv->irq_count = ret;
	
	/* Allocate DMA memory for MSI-X table */
	priv->msix_table = dma_alloc_coherent(&priv->pdev->dev,
	                                     priv->irq_count * sizeof(struct msix_table_entry),
	                                     &priv->msix_table_dma, GFP_KERNEL);
	if (!priv->msix_table) {
		dev_err(&priv->pdev->dev, "Failed to allocate MSI-X table\n");
		ret = -ENOMEM;
		goto cleanup_vectors;
	}
	
	/* Allocate DMA memory for PBA */
	priv->msix_pba = dma_alloc_coherent(&priv->pdev->dev,
	                                   ((priv->irq_count + 31) / 32) * sizeof(u32),
	                                   &priv->msix_pba_dma, GFP_KERNEL);
	if (!priv->msix_pba) {
		dev_err(&priv->pdev->dev, "Failed to allocate MSI-X PBA\n");
		dma_free_coherent(&priv->pdev->dev,
		                 priv->irq_count * sizeof(struct msix_table_entry),
		                 priv->msix_table, priv->msix_table_dma);
		ret = -ENOMEM;
		goto cleanup_vectors;
	}
	
	/* Initialize MSI-X table entries */
	for (i = 0; i < priv->irq_count; i++) {
		priv->msix_table[i].msg_addr_low = 0;
		priv->msix_table[i].msg_addr_high = 0;
		priv->msix_table[i].msg_data = i;
		priv->msix_table[i].vector_control = 0;
	}
	
	memset(priv->msix_pba, 0, ((priv->irq_count + 31) / 32) * sizeof(u32));
	
	/* Allocate IRQ arrays */
	priv->irq_numbers = kcalloc(priv->irq_count, sizeof(int), GFP_KERNEL);
	priv->irq_data = kcalloc(priv->irq_count, sizeof(void *), GFP_KERNEL);
	
	if (!priv->irq_numbers || !priv->irq_data) {
		dev_err(&priv->pdev->dev, "Failed to allocate IRQ arrays\n");
		ret = -ENOMEM;
		goto cleanup_vectors;
	}
	
	/* Setup IRQ handlers for each vector */
	for (i = 0; i < priv->irq_count; i++) {
		priv->irq_numbers[i] = pci_irq_vector(priv->pdev, i);
		priv->irq_data[i] = priv; /* Pass driver data to handler */
		
		ret = request_irq(priv->irq_numbers[i], msix_handler,
		                 0, DRIVER_NAME, priv->irq_data[i]);
		if (ret) {
			dev_err(&priv->pdev->dev, "Failed to request IRQ %d: %d\n",
			        priv->irq_numbers[i], ret);
			goto cleanup_irqs;
		}
	}
	
	/* Enable MSI-X, disable legacy INTx */
	pci_intx(priv->pdev, 0);
	pci_set_master(priv->pdev);
	
	return priv->irq_count;
	
cleanup_irqs:
	/* Cleanup any IRQs we successfully registered */
	for (i--; i >= 0; i--) {
		free_irq(priv->irq_numbers[i], priv->irq_data[i]);
	}
	kfree(priv->irq_numbers);
	kfree(priv->irq_data);
	priv->irq_numbers = NULL;
	priv->irq_data = NULL;
	
	/* Free DMA memory */
	if (priv->msix_table) {
		dma_free_coherent(&priv->pdev->dev,
		                 priv->irq_count * sizeof(struct msix_table_entry),
		                 priv->msix_table, priv->msix_table_dma);
	}
	if (priv->msix_pba) {
		dma_free_coherent(&priv->pdev->dev,
		                 ((priv->irq_count + 31) / 32) * sizeof(u32),
		                 priv->msix_pba, priv->msix_pba_dma);
	}
	
cleanup_vectors:
	pci_free_irq_vectors(priv->pdev);
	priv->irq_count = 0;
	
	return ret;
}

/*
 * MSI-X interrupt handler:
 * 1. Find which vector generated interrupt
 * 2. Update statistics
 * 3. Check PBA (optional)
 * 4. Handle based on vector type
 */
static irqreturn_t msix_handler(int irq, void *dev_id)
{
	struct pci_msix_private *priv = (struct pci_msix_private *)dev_id;
	unsigned long flags;
	int vector;
	
	/* Find which vector generated this interrupt */
	for (vector = 0; vector < priv->irq_count; vector++) {
		if (priv->irq_numbers[vector] == irq)
			break;
	}
	
	if (vector >= priv->irq_count) {
		dev_err(&priv->pdev->dev, "Unknown IRQ %d\n", irq);
		return IRQ_NONE;
	}
	
	/* Update interrupt statistics atomically */
	spin_lock_irqsave(&priv->lock, flags);
	priv->interrupt_count++;
	priv->last_vector = vector;
	priv->vector_counts[vector]++;
	spin_unlock_irqrestore(&priv->lock, flags);
	
	/* Check PBA for demonstration */
	if (priv->msix_pba && vector < 32) {
		u32 pba_value = priv->msix_pba[0];
	}
	
	/* Handle based on vector type */
	switch (vector) {
	case 0:
		/* RX interrupt */
		break;
	case 1:
		/* TX interrupt */
		break;
	case 2:
		/* Administrative interrupt */
		break;
	case 3:
		/* Error interrupt */
		break;
	default:
		/* General interrupt */
		break;
	}
	
	return IRQ_HANDLED;
}

/*
 * Cleanup MSI-X interrupts:
 * 1. Free interrupt handlers
 * 2. Free IRQ arrays
 * 3. Free MSI-X DMA memory (table and PBA)
 * 4. Free MSI-X vectors
 */
static void cleanup_msix(struct pci_msix_private *priv)
{
	int i;
	
	/* Free interrupt handlers */
	if (priv->irq_numbers && priv->irq_data) {
		for (i = 0; i < priv->irq_count; i++) {
			if (priv->irq_numbers[i] > 0) {
				free_irq(priv->irq_numbers[i], priv->irq_data[i]);
			}
		}
	}
	
	/* Free resources */
	kfree(priv->irq_numbers);
	kfree(priv->irq_data);
	priv->irq_numbers = NULL;
	priv->irq_data = NULL;
	
	/* Free MSI-X DMA memory */
	if (priv->msix_table) {
		dma_free_coherent(&priv->pdev->dev,
		                 priv->irq_count * sizeof(struct msix_table_entry),
		                 priv->msix_table, priv->msix_table_dma);
		priv->msix_table = NULL;
	}
	if (priv->msix_pba) {
		dma_free_coherent(&priv->pdev->dev,
		                 ((priv->irq_count + 31) / 32) * sizeof(u32),
		                 priv->msix_pba, priv->msix_pba_dma);
		priv->msix_pba = NULL;
	}
	pci_free_irq_vectors(priv->pdev);
	priv->irq_count = 0;
}

/* PCI device probe function */
static int msix_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
	struct pci_msix_private *priv;
	int ret;
	
	/* Allocate private data */
	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv) {
		dev_err(&pdev->dev, "Failed to allocate private data\n");
		return -ENOMEM;
	}
	
	priv->pdev = pdev;
	pci_set_drvdata(pdev, priv);
	
	spin_lock_init(&priv->lock);
	
	/* Enable device */
	ret = pci_enable_device(pdev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to enable PCI device: %d\n", ret);
		return ret;
	}
	
	/* Setup MSI-X interrupts */
	ret = setup_msix(priv);
	if (ret < 0) {
		dev_err(&pdev->dev, "Failed to setup MSI-X: %d\n", ret);
		goto out_disable;
	}
	
	/* Create debug interface */
	priv->misc_dev.minor = MISC_DYNAMIC_MINOR;
	priv->misc_dev.name = DEVICE_NAME;
	priv->misc_dev.fops = &pci_msix_fops;
	priv->misc_dev.parent = &pdev->dev;
	
	ret = misc_register(&priv->misc_dev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to register misc device: %d\n", ret);
		goto out_cleanup_interrupts;
	}
	
	snprintf(priv->debug_info, sizeof(priv->debug_info),
	         "MSI-X device with %d vectors", priv->irq_count);
	
	return 0;
	
out_cleanup_interrupts:
	cleanup_msix(priv);
	
out_disable:
	pci_disable_device(pdev);
	return ret;
}

/* PCI device remove function */
static void msix_remove(struct pci_dev *pdev)
{
	struct pci_msix_private *priv = pci_get_drvdata(pdev);
	
	if (priv) {
		misc_deregister(&priv->misc_dev);
		cleanup_msix(priv);
	}
	
	pci_disable_device(pdev);
}

/* Debug interface functions */
static int msix_open(struct inode *inode, struct file *file)
{
	struct pci_msix_private *priv = container_of(file->private_data,
	                                            struct pci_msix_private, misc_dev);
	
	file->private_data = priv;
	return 0;
}

static int msix_release(struct inode *inode, struct file *file)
{
	struct pci_msix_private *priv = file->private_data;
	
	return 0;
}

static ssize_t msix_read(struct file *file, char __user *buf, 
                            size_t count, loff_t *ppos)
{
	struct pci_msix_private *priv = file->private_data;
	char info[512];
	int len, i;
	
	len = snprintf(info, sizeof(info),
	               "MSI-X Device Statistics:\n"
	               "  IRQ Count: %d\n"
	               "  Total Interrupts: %u\n"
	               "  Last Vector: %u\n"
	               "  MSI-X Table Size: %d\n"
	               "  MSI-X Capability Offset: 0x%02x\n"
	               "  MSI-X Table DMA: 0x%llx\n"
	               "  MSI-X PBA DMA: 0x%llx\n\n"
	               "Per-Vector Statistics:\n",
	               priv->irq_count, priv->interrupt_count, 
	               priv->last_vector, priv->msix_table_size,
	               priv->msix_cap_offset,
	               (unsigned long long)priv->msix_table_dma,
	               (unsigned long long)priv->msix_pba_dma);
	
	for (i = 0; i < priv->irq_count && len < sizeof(info) - 50; i++) {
		len += snprintf(info + len, sizeof(info) - len,
		               "  Vector %d (IRQ %d): %u interrupts\n",
		               i, priv->irq_numbers[i], priv->vector_counts[i]);
	}
	
	if (*ppos >= len)
		return 0;
	if (*ppos + count > len)
		count = len - *ppos;
	if (copy_to_user(buf, info + *ppos, count))
		return -EFAULT;
	
	*ppos += count;
	return count;
}

/* Module init/exit */
static int __init msix_init(void)
{
	return pci_register_driver(&pci_msix_driver);
}

static void __exit msix_exit(void)
{
	pci_unregister_driver(&pci_msix_driver);
}

module_init(msix_init);
module_exit(msix_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("PCI driver with simplified MSI-X interrupt handling");
MODULE_VERSION("1.0");

/*
 * ============================================================================
 * MAINLINE KERNEL DRIVER REFERENCES:
 * 
 * Real drivers using MSI-X in the Linux kernel mainline:
 * 
 * 1. Intel e1000e Ethernet Driver:
 *    File: drivers/net/ethernet/intel/e1000e/netdev.c
 *    Function: e1000_request_msix() around line 2100
 *    MSI-X setup: e1000e_set_interrupt_capability() around line 2050
 * 
 * 2. Intel ixgbe 10GbE Driver:
 *    File: drivers/net/ethernet/intel/ixgbe/ixgbe_main.c
 *    Function: ixgbe_acquire_msix_vectors() around line 5100
 *    MSI-X allocation: ixgbe_set_interrupt_capability() around line 5200
 * 
 * 3. Mellanox mlx5 Driver:
 *    File: drivers/net/ethernet/mellanox/mlx5/core/pci_irq.c
 *    Function: mlx5_irq_table_create() around line 400
 *    MSI-X management: mlx5_irq_affinity_irqs() around line 300
 * 
 * 4. NVMe Driver:
 *    File: drivers/nvme/host/pci.c
 *    Function: nvme_setup_irqs() around line 2200
 *    MSI-X setup: nvme_calc_irq_sets() around line 2100
 * 
 * 5. Virtio PCI Driver:
 *    File: drivers/virtio/virtio_pci_common.c
 *    Function: vp_find_vqs_msix() around line 200
 *    MSI-X allocation: vp_request_msix_vectors() around line 150
 * 
 * Study these drivers to see real-world MSI-X usage patterns and advanced
 * techniques like per-CPU interrupt affinity, dynamic vector allocation,
 * and interrupt coalescing.
 * ============================================================================
 */
