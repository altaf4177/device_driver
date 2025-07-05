#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include <linux/dma-buf.h>
#include <linux/dma-mapping.h>
#include <linux/iosys-map.h>
#include <linux/scatterlist.h>
#include <linux/delay.h>
#include <linux/signal.h>
#include <linux/poll.h>

#define MY_DMA_IOCTL_PROCESS_ASYNC _IOW('M', 7, int)


/* Forward declaration for the fasync callback */
static int my_dma_fasync(int fd, struct file *filp, int on);
/* Global dummy platform device pointer */
static struct platform_device *dummy_dma_pdev;
/* Global pointer for asynchronous notification */
static struct fasync_struct *async_queue;

/*
 * simulate_dma_transfer - Simulate programming a DMA transfer.
 * @dma_addr: The DMA address of the buffer.
 * @size:     The size of the DMA buffer.
 *
 * In a real driver, you would program your DMA engine by writing to
 * device registers. This function prints the DMA address and size,
 * then simulates a transfer delay.
 */
static int simulate_dma_transfer(dma_addr_t dma_addr, size_t size)
{
    pr_info("simulate_dma_transfer: Programming DMA transfer:\n");
    pr_info("  DMA Source Address: %pad\n", &dma_addr);
    pr_info("  Transfer Size: %zu bytes\n", size);

    /*
     * Real hardware code might look like:
     *
     *   writel(dma_addr, DMA_SRC_ADDR_REG);
     *   writel(dest_addr, DMA_DST_ADDR_REG);
     *   writel(size, DMA_TRANSFER_SIZE_REG);
     *   writel(DMA_START | control_flags, DMA_CONTROL_REG);
     *
     *   // Optionally, wait for transfer completion or set an interrupt.
     */

    msleep(100);  /* Simulate transfer delay */
    pr_info("simulate_dma_transfer: DMA transfer simulated successfully.\n");
    return 0;
}

/*
 * my_dma_ioctl - Handles asynchronous DMA processing.
 *
 * Expects a dma_buf file descriptor from userspace.
 * Steps:
 *   1. Retrieve the dma_buf.
 *   2. Begin CPU access synchronization.
 *   3. Attach the buffer to our dummy device.
 *   4. Map the attachment to get an sg_table and DMA address.
 *   5. Print the string in the buffer and the DMA address.
 *   6. Simulate a DMA transfer.
 *   7. Unmap, detach, end CPU access, and signal the application via SIGIO.
 */
static long my_dma_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    int user_fd;
    struct dma_buf *dmabuf;
    int ret;
    struct dma_buf_attachment *attachment;
    struct sg_table *sgt;
    enum dma_data_direction direction = DMA_BIDIRECTIONAL;
    dma_addr_t dma_addr;
    size_t size;
    struct iosys_map map;
    struct device *dev = &dummy_dma_pdev->dev;

    switch (cmd) {
    case MY_DMA_IOCTL_PROCESS_ASYNC:
        if (copy_from_user(&user_fd, (int __user *)arg, sizeof(user_fd)))
            return -EFAULT;
        pr_info("dma_async: Received DMA buf fd: %d\n", user_fd);

        dmabuf = dma_buf_get(user_fd);
        if (IS_ERR(dmabuf)) {
            pr_err("dma_async: Failed to get dma_buf\n");
            return PTR_ERR(dmabuf);
        }
        pr_info("dma_async: Imported dma_buf at %p, size: %zu\n", dmabuf, dmabuf->size);
        size = dmabuf->size;

        ret = dma_buf_begin_cpu_access(dmabuf, DMA_BIDIRECTIONAL);
        if (ret) {
            pr_err("dma_async: dma_buf_begin_cpu_access failed: %d\n", ret);
            dma_buf_put(dmabuf);
            return ret;
        }

        attachment = dma_buf_attach(dmabuf, dev);
        if (IS_ERR(attachment)) {
            pr_err("dma_async: Failed to attach dma_buf\n");
            dma_buf_end_cpu_access(dmabuf, DMA_BIDIRECTIONAL);
            dma_buf_put(dmabuf);
            return PTR_ERR(attachment);
        }

        sgt = dma_buf_map_attachment(attachment, direction);
        if (IS_ERR(sgt)) {
            pr_err("dma_async: Failed to map attachment\n");
            dma_buf_detach(dmabuf, attachment);
            dma_buf_end_cpu_access(dmabuf, DMA_BIDIRECTIONAL);
            dma_buf_put(dmabuf);
            return PTR_ERR(sgt);
        }

        if (sgt->sgl) {
            dma_addr = sg_dma_address(sgt->sgl);
            pr_info("dma_async: Retrieved DMA address: %pad\n", &dma_addr);
        } else {
            pr_err("dma_async: sg_table is empty\n");
            ret = -EINVAL;
            goto unmap_detach;
        }

        /* Print the string in the DMA buffer */
        ret = dma_buf_vmap(dmabuf, &map);
        if (ret) {
            pr_err("dma_async: dma_buf_vmap failed: %d\n", ret);
            goto unmap_detach;
        }
        pr_info("dma_async: Buffer content: %s\n", (char *)map.vaddr);
        dma_buf_vunmap(dmabuf, &map);

        /* Simulate a DMA transfer using the retrieved DMA address */
        ret = simulate_dma_transfer(dma_addr, size);
        if (ret)
            pr_err("dma_async: simulate_dma_transfer failed: %d\n", ret);

unmap_detach:
        dma_buf_unmap_attachment(attachment, sgt, direction);
        dma_buf_detach(dmabuf, attachment);
        ret = dma_buf_end_cpu_access(dmabuf, DMA_BIDIRECTIONAL);
        if (ret)
            pr_err("dma_async: dma_buf_end_cpu_access failed: %d\n", ret);
        dma_buf_put(dmabuf);

        /* Signal the application that processing is complete */
        kill_fasync(&async_queue, SIGIO, POLL_IN);
        break;
    default:
        return -EINVAL;
    }
    return 0;
}

static int my_dma_open(struct inode *inode, struct file *file)
{
    return 0;
}

static int my_dma_release(struct inode *inode, struct file *file)
{
    my_dma_fasync(-1, file, 0);
    return 0;
}

static int my_dma_fasync(int fd, struct file *filp, int on)
{
    return fasync_helper(fd, filp, on, &async_queue);
}

static const struct file_operations my_dma_fops = {
    .owner          = THIS_MODULE,
    .open           = my_dma_open,
    .release        = my_dma_release,
    .unlocked_ioctl = my_dma_ioctl,
    .fasync         = my_dma_fasync,
};

static struct miscdevice my_dma_misc_device = {
    .minor = MISC_DYNAMIC_MINOR,
    .name  = "dummy_dma_async_device",
    .fops  = &my_dma_fops,
};

static int __init dummy_dma_init(void)
{
    int ret;

    /* Register a dummy platform device */
    dummy_dma_pdev = platform_device_register_simple("dummy_dma_async", -1, NULL, 0);
    if (IS_ERR(dummy_dma_pdev)) {
        pr_err("dma_async: Failed to register dummy platform device\n");
        return PTR_ERR(dummy_dma_pdev);
    }
    pr_info("dma_async: Dummy platform device registered\n");

    ret = dma_set_mask_and_coherent(&dummy_dma_pdev->dev, DMA_BIT_MASK(32));
    if (ret) {
        pr_err("dma_async: Failed to set DMA mask\n");
        platform_device_unregister(dummy_dma_pdev);
        return ret;
    }

    ret = misc_register(&my_dma_misc_device);
    if (ret) {
        pr_err("dma_async: Failed to register misc device\n");
        platform_device_unregister(dummy_dma_pdev);
        return ret;
    }
    pr_info("dma_async: Device registered as /dev/%s\n", my_dma_misc_device.name);
    return 0;
}

static void __exit dummy_dma_exit(void)
{
    misc_deregister(&my_dma_misc_device);
    platform_device_unregister(dummy_dma_pdev);
    kill_fasync(&async_queue, SIGIO, 0);
    pr_info("dma_async: Module unloaded\n");
}

module_init(dummy_dma_init);
module_exit(dummy_dma_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj");
MODULE_DESCRIPTION("Dummy DMA driver with asynchronous processing that prints frame string, DMA address, simulates DMA transfer, and signals application");
MODULE_IMPORT_NS(DMA_BUF);

