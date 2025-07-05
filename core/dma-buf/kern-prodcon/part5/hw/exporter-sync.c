#include <linux/module.h>
#include <linux/device.h>
#include <linux/dma-buf.h>
#include <linux/dma-mapping.h>
#include <linux/slab.h>
#include <linux/miscdevice.h>
#include <linux/platform_device.h>
#include "dmabuf_example.h"

#define BUFFER_SIZE 4096

static struct platform_device *exporter_pdev;
static struct device *exporter_dev;

struct exporter_buffer {
    void *buf;
    dma_addr_t dma_handle;
};

/* DMA-BUF Operations */
static int exporter_attach(struct dma_buf *dmabuf, struct dma_buf_attachment *attachment)
{
    pr_info("Exporter: Importer attached to DMA-BUF\n");
    return 0;
}

static void exporter_detach(struct dma_buf *dmabuf, struct dma_buf_attachment *attachment)
{
    pr_info("Exporter: Importer detached from DMA-BUF\n");
}

static struct sg_table *exporter_map_dmabuf(struct dma_buf_attachment *attachment,
                                            enum dma_data_direction direction)
{
    struct exporter_buffer *exbuf = attachment->dmabuf->priv;
    struct sg_table *sgt = kmalloc(sizeof(*sgt), GFP_KERNEL);
    if (!sgt)
        return ERR_PTR(-ENOMEM);
    if (sg_alloc_table(sgt, 1, GFP_KERNEL)) {
        kfree(sgt);
        return ERR_PTR(-ENOMEM);
    }
    sg_set_page(sgt->sgl, virt_to_page(exbuf->buf), BUFFER_SIZE, offset_in_page(exbuf->buf));
    dma_map_sg(attachment->dev, sgt->sgl, 1, direction);
    return sgt;
}

static void exporter_unmap_dmabuf(struct dma_buf_attachment *attachment,
                                  struct sg_table *sgt,
                                  enum dma_data_direction direction)
{
    dma_unmap_sg(attachment->dev, sgt->sgl, 1, direction);
    sg_free_table(sgt);
    kfree(sgt);
}

static void exporter_release_dmabuf(struct dma_buf *dmabuf)
{
    struct exporter_buffer *exbuf = dmabuf->priv;
    dma_free_coherent(exporter_dev, BUFFER_SIZE, exbuf->buf, exbuf->dma_handle);
    kfree(exbuf);
    pr_info("Exporter: DMA-BUF released\n");
}

static const struct dma_buf_ops exporter_dmabuf_ops = {
    .attach = exporter_attach,
    .detach = exporter_detach,
    .map_dma_buf = exporter_map_dmabuf,
    .unmap_dma_buf = exporter_unmap_dmabuf,
    .release = exporter_release_dmabuf,
};

/* Ioctl Handler */
static long exporter_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    if (cmd == EXPORTER_IOC_GET_DMABUF) {
        struct exporter_buffer *exbuf = kmalloc(sizeof(*exbuf), GFP_KERNEL);
        if (!exbuf)
            return -ENOMEM;
        exbuf->buf = dma_alloc_coherent(exporter_dev, BUFFER_SIZE, &exbuf->dma_handle, GFP_KERNEL);
        if (!exbuf->buf) {
            kfree(exbuf);
            return -ENOMEM;
        }
        struct dma_buf *dmabuf = dma_buf_export(&(struct dma_buf_export_info){
            .exp_name = "exporter_buffer",
            .owner = THIS_MODULE,
            .ops = &exporter_dmabuf_ops,
            .size = BUFFER_SIZE,
            .flags = O_RDWR,
            .priv = exbuf,
        });
        if (IS_ERR(dmabuf)) {
            dma_free_coherent(exporter_dev, BUFFER_SIZE, exbuf->buf, exbuf->dma_handle);
            kfree(exbuf);
            return PTR_ERR(dmabuf);
        }
        int fd = dma_buf_fd(dmabuf, O_CLOEXEC);
        if (fd < 0) {
            dma_buf_put(dmabuf); /* Drop the reference if fd creation fails */
            return fd;
        }
        pr_info("Exporter: DMA-BUF fd %d created\n", fd);
        return fd; /* Return the fd to user-space */
    }
    return -EINVAL;
}

static const struct file_operations exporter_fops = {
    .owner = THIS_MODULE,
    .unlocked_ioctl = exporter_ioctl,
};

static struct miscdevice exporter_misc = {
    .minor = MISC_DYNAMIC_MINOR,
    .name = "exporter",
    .fops = &exporter_fops,
};

/* Module Initialization and Cleanup */
static int __init exporter_init(void)
{
    int ret;
    exporter_pdev = platform_device_register_simple("exporter", -1, NULL, 0);
    if (IS_ERR(exporter_pdev))
        return PTR_ERR(exporter_pdev);
    exporter_dev = &exporter_pdev->dev;
    exporter_misc.parent = exporter_dev;
    ret = misc_register(&exporter_misc);
    if (ret) {
        platform_device_unregister(exporter_pdev);
        return ret;
    }
    pr_info("Exporter module loaded\n");
    return 0;
}

static void __exit exporter_exit(void)
{
    misc_deregister(&exporter_misc);
    platform_device_unregister(exporter_pdev);
    pr_info("Exporter module unloaded\n");
}

module_init(exporter_init);
module_exit(exporter_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj");
MODULE_DESCRIPTION("DMA-BUF Exporter Module with Synchronization");
