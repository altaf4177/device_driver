/*
 * Simple PCI MSI (Message Signaled Interrupts) driver example
 * Demonstrates MSI allocation, setup, and handling
 */

#include <linux/module.h>
#include <linux/pci.h>
#include <linux/interrupt.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/miscdevice.h>

#define DRIVER_NAME "pci_msi"
#define DEVICE_NAME "pci_msi_dev"
#define VENDOR_ID 0x1234
#define DEVICE_ID 0x5678
#define MAX_MSI_VECTORS 4

struct pci_msi_private {
	struct pci_dev *pdev;
	struct miscdevice misc_dev;
	int irq_count;
	int *irq_numbers;
	void **irq_data;
	spinlock_t lock;
	u32 interrupt_count;
	u32 last_vector;
	char debug_info[256];
};

/* Forward declarations */
static int msi_probe(struct pci_dev *pdev, const struct pci_device_id *id);
static void msi_remove(struct pci_dev *pdev);
static irqreturn_t msi_handler(int irq, void *dev_id);
static int msi_open(struct inode *inode, struct file *file);
static int msi_release(struct inode *inode, struct file *file);
static ssize_t msi_read(struct file *file, char __user *buf, 
                           size_t count, loff_t *ppos);

static const struct file_operations pci_msi_fops = {
	.owner = THIS_MODULE,
	.open = msi_open,
	.release = msi_release,
	.read = msi_read,
	.llseek = noop_llseek,
};

/* PCI device ID table */
static const struct pci_device_id msi_ids[] = {
	{ PCI_DEVICE(VENDOR_ID, DEVICE_ID) },
	{ 0, }
};
MODULE_DEVICE_TABLE(pci, msi_ids);

/* PCI driver structure */
static struct pci_driver pci_msi_driver = {
	.name = DRIVER_NAME,
	.id_table = msi_ids,
	.probe = msi_probe,
	.remove = msi_remove,
};

/*
 * Setup MSI interrupts:
 * 1. Check MSI capability
 * 2. Allocate MSI vectors
 * 3. Setup IRQ handlers
 * 4. Enable MSI, disable legacy INTx
 */
static int setup_msi(struct pci_msi_private *priv)
{
	int ret, i;
	
	/* Check MSI capability */
	if (!pci_find_capability(priv->pdev, PCI_CAP_ID_MSI)) {
		dev_err(&priv->pdev->dev, "Device does not support MSI\n");
		return -ENODEV;
	}
	
	/* Allocate MSI vectors */
	ret = pci_alloc_irq_vectors(priv->pdev, 1, MAX_MSI_VECTORS, PCI_IRQ_MSI);
	if (ret < 0) {
		dev_err(&priv->pdev->dev, "Failed to allocate MSI vectors: %d\n", ret);
		return ret;
	}
	
	priv->irq_count = ret;
	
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
		
		ret = request_irq(priv->irq_numbers[i], msi_handler,
		                 0, DRIVER_NAME, priv->irq_data[i]);
		if (ret) {
			dev_err(&priv->pdev->dev, "Failed to request IRQ %d: %d\n",
			        priv->irq_numbers[i], ret);
			goto cleanup_irqs;
		}
	}
	
	/* Enable MSI, disable legacy INTx */
	pci_intx(priv->pdev, 0);
	pci_set_master(priv->pdev);
	
	return priv->irq_count;
	
cleanup_irqs:
	/* Cleanup any IRQs we successfully registered */
	for (i--; i >= 0; i--) {
		free_irq(priv->irq_numbers[i], priv->irq_data[i]);
	}
	
cleanup_vectors:
	pci_free_irq_vectors(priv->pdev);
	kfree(priv->irq_numbers);
	kfree(priv->irq_data);
	priv->irq_numbers = NULL;
	priv->irq_data = NULL;
	priv->irq_count = 0;
	
	return ret;
}

/*
 * MSI interrupt handler:
 * 1. Find which vector generated interrupt
 * 2. Update statistics
 * 3. Handle based on vector type
 */
static irqreturn_t msi_handler(int irq, void *dev_id)
{
	struct pci_msi_private *priv = (struct pci_msi_private *)dev_id;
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
	spin_unlock_irqrestore(&priv->lock, flags);
	
	/* Handle based on vector type */
	switch (vector) {
	case 0:
		/* Data transfer complete */
		break;
	case 1:
		/* Error condition */
		break;
	case 2:
		/* Status update */
		break;
	default:
		/* General interrupt */
		break;
	}
	
	return IRQ_HANDLED;
}

/*
 * Cleanup MSI interrupts:
 * 1. Free interrupt handlers
 * 2. Free IRQ arrays
 * 3. Free MSI vectors
 */
static void cleanup_msi(struct pci_msi_private *priv)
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
	pci_free_irq_vectors(priv->pdev);
	priv->irq_count = 0;
}

/* PCI device probe function */
static int msi_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
	struct pci_msi_private *priv;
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
	
	/* Setup MSI interrupts */
	ret = setup_msi(priv);
	if (ret < 0) {
		dev_err(&pdev->dev, "Failed to setup MSI: %d\n", ret);
		goto out_disable;
	}
	
	/* Create debug interface */
	priv->misc_dev.minor = MISC_DYNAMIC_MINOR;
	priv->misc_dev.name = DEVICE_NAME;
	priv->misc_dev.fops = &pci_msi_fops;
	priv->misc_dev.parent = &pdev->dev;
	
	ret = misc_register(&priv->misc_dev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to register misc device: %d\n", ret);
		goto out_cleanup_interrupts;
	}
	
	snprintf(priv->debug_info, sizeof(priv->debug_info),
	         "MSI device with %d vectors", priv->irq_count);
	
	return 0;
	
out_cleanup_interrupts:
	cleanup_msi(priv);
	
out_disable:
	pci_disable_device(pdev);
	return ret;
}

/* PCI device remove function */
static void msi_remove(struct pci_dev *pdev)
{
	struct pci_msi_private *priv = pci_get_drvdata(pdev);
	
	if (priv) {
		misc_deregister(&priv->misc_dev);
		cleanup_msi(priv);
	}
	
	pci_disable_device(pdev);
}

/* Debug interface functions */
static int msi_open(struct inode *inode, struct file *file)
{
	struct pci_msi_private *priv = container_of(file->private_data,
	                                           struct pci_msi_private, misc_dev);
	
	file->private_data = priv;
	return 0;
}

static int msi_release(struct inode *inode, struct file *file)
{
	struct pci_msi_private *priv = file->private_data;
	
	return 0;
}

static ssize_t msi_read(struct file *file, char __user *buf, 
                           size_t count, loff_t *ppos)
{
	struct pci_msi_private *priv = file->private_data;
	char info[512];
	int len;
	
	snprintf(info, sizeof(info),
	         "MSI Device Statistics:\n"
	         "  IRQ Count: %d\n"
	         "  Interrupts Received: %u\n"
	         "  Last Vector: %u\n"
	         "  Debug Info: %s\n",
	         priv->irq_count, priv->interrupt_count, 
	         priv->last_vector, priv->debug_info);
	
	len = strlen(info);
	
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
static int __init msi_init(void)
{
	return pci_register_driver(&pci_msi_driver);
}

static void __exit msi_exit(void)
{
	pci_unregister_driver(&pci_msi_driver);
}

module_init(msi_init);
module_exit(msi_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("PCI driver with basic MSI interrupt handling");
MODULE_VERSION("1.0");

/*
 * ============================================================================
 * MAINLINE KERNEL DRIVER REFERENCES:
 * 
 * Real drivers using MSI in the Linux kernel mainline:
 * 
 * 1. Intel e1000 Ethernet Driver:
 *    File: drivers/net/ethernet/intel/e1000/e1000_main.c
 *    Function: e1000_test_msi() around line 3500
 *    MSI setup: e1000_request_irq() around line 3300
 * 
 * 2. Intel i915 Graphics Driver:
 *    File: drivers/gpu/drm/i915/i915_irq.c
 *    Function: intel_irq_init() around line 4500
 *    MSI allocation: i915_driver_irq_postinstall() around line 4200
 * 
 * 3. Broadcom b44 Ethernet Driver:
 *    File: drivers/net/ethernet/broadcom/b44.c
 *    Function: b44_open() around line 1400
 *    MSI request: request_irq() with MSI around line 1450
 * 
 * 4. AHCI SATA Driver:
 *    File: drivers/ata/ahci.c
 *    Function: ahci_host_activate() around line 1600
 *    MSI setup: ahci_init_interrupts() around line 1400
 * 
 * 5. USB XHCI Driver:
 *    File: drivers/usb/host/xhci-pci.c
 *    Function: xhci_try_enable_msi() around line 200
 *    MSI allocation: usb_hcd_request_irqs() around line 250
 * 
 * Study these drivers to see real-world MSI usage patterns, fallback
 * strategies (MSI → legacy), and performance optimizations.
 * ============================================================================
 */
