#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include <linux/dma-buf.h>
#include <linux/dma-mapping.h>
#include <linux/scatterlist.h>

#define MY_DMA_IOCTL_MAP _IOW('M', 2, int)

/* Global pointer to our dummy platform device */
static struct platform_device *dummy_dma_pdev;

static long my_dma_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    int user_fd;
    struct dma_buf *dmabuf;
    struct dma_buf_attachment *attachment;
    struct sg_table *sgt;
    enum dma_data_direction direction = DMA_BIDIRECTIONAL;
    int ret = 0;
    dma_addr_t dma_addr;
    struct device *dev = &dummy_dma_pdev->dev;  /* Use our dummy platform device's dev */

    switch (cmd) {
    case MY_DMA_IOCTL_MAP:
        if (copy_from_user(&user_fd, (int __user *)arg, sizeof(user_fd)))
            return -EFAULT;
        pr_info("dummy_dma: Received DMA buf fd: %d\n", user_fd);

        dmabuf = dma_buf_get(user_fd);
        if (IS_ERR(dmabuf)) {
            pr_err("dummy_dma: Failed to import dma_buf\n");
            return PTR_ERR(dmabuf);
        }
        pr_info("dummy_dma: Imported dma_buf at %p, size: %zu\n", dmabuf, dmabuf->size);

        attachment = dma_buf_attach(dmabuf, dev);
        if (IS_ERR(attachment)) {
            pr_err("dummy_dma: Failed to attach dma_buf\n");
            ret = PTR_ERR(attachment);
            goto err_put;
        }

        sgt = dma_buf_map_attachment(attachment, direction);
        if (IS_ERR(sgt)) {
            pr_err("dummy_dma: Failed to map attachment\n");
            ret = PTR_ERR(sgt);
            dma_buf_detach(dmabuf, attachment);
            goto err_put;
        }

        if (sgt->sgl) {
            dma_addr = sg_dma_address(sgt->sgl);
            pr_info("dummy_dma: DMA address of buffer: %pad\n", &dma_addr);
        } else {
            pr_err("dummy_dma: sg_table is empty\n");
        }

        dma_buf_unmap_attachment(attachment, sgt, direction);
        dma_buf_detach(dmabuf, attachment);
err_put:
        dma_buf_put(dmabuf);
        break;
    default:
        ret = -EINVAL;
        break;
    }
    return ret;
}

static const struct file_operations my_dma_fops = {
    .owner          = THIS_MODULE,
    .unlocked_ioctl = my_dma_ioctl,
    .compat_ioctl   = my_dma_ioctl,
};

static struct miscdevice my_dma_misc_device = {
    .minor = MISC_DYNAMIC_MINOR,
    .name  = "dummy_dma_map_device",
    .fops  = &my_dma_fops,
};

static int __init dummy_dma_init(void)
{
    int ret;

    /* Create a dummy platform device with no resources */
    dummy_dma_pdev = platform_device_register_simple("dummy_dma", -1, NULL, 0);
    if (IS_ERR(dummy_dma_pdev)) {
        pr_err("dummy_dma: Failed to register dummy platform device\n");
        return PTR_ERR(dummy_dma_pdev);
    }
    pr_info("dummy_dma: Dummy platform device registered\n");

    /* Set a DMA mask for the dummy device (adjust if 64-bit DMA is needed) */
    ret = dma_set_mask_and_coherent(&dummy_dma_pdev->dev, DMA_BIT_MASK(32));
    if (ret) {
        pr_err("dummy_dma: Failed to set DMA mask\n");
        platform_device_unregister(dummy_dma_pdev);
        return ret;
    }

    ret = misc_register(&my_dma_misc_device);
    if (ret) {
        pr_err("dummy_dma: Failed to register misc device\n");
        platform_device_unregister(dummy_dma_pdev);
        return ret;
    }
    pr_info("dummy_dma: Device registered as /dev/%s\n", my_dma_misc_device.name);
    return 0;
}

static void __exit dummy_dma_exit(void)
{
    misc_deregister(&my_dma_misc_device);
    platform_device_unregister(dummy_dma_pdev);
    pr_info("dummy_dma: Module unloaded\n");
}

module_init(dummy_dma_init);
module_exit(dummy_dma_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj");
MODULE_DESCRIPTION("Dummy Platform Device for DMA mapping using dma_buf");
MODULE_IMPORT_NS(DMA_BUF);

