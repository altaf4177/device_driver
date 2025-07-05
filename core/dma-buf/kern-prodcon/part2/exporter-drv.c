#include <linux/module.h>
#include <linux/device.h>
#include <linux/dma-buf.h>
#include <linux/dma-mapping.h>
#include <linux/slab.h>

#define BUFFER_SIZE 4096

static struct device *exporter_dev; // Should be set to the exporter's device
static void *buf;
static dma_addr_t dma_handle;
static struct dma_buf *dmabuf;

// DMA-BUF operations
static int exporter_attach(struct dma_buf *dmabuf, struct dma_buf_attachment *attachment)
{
    pr_info("Importer attached to DMA-BUF\n");
    return 0;
}

static void exporter_detach(struct dma_buf *dmabuf, struct dma_buf_attachment *attachment)
{
    pr_info("Importer detached from DMA-BUF\n");
}

static struct sg_table *exporter_map_dmabuf(struct dma_buf_attachment *attachment,
                                            enum dma_data_direction direction)
{
    struct sg_table *sgt;

    sgt = kmalloc(sizeof(*sgt), GFP_KERNEL);
    if (!sgt)
        return ERR_PTR(-ENOMEM);

    if (sg_alloc_table(sgt, 1, GFP_KERNEL)) {
        kfree(sgt);
        return ERR_PTR(-ENOMEM);
    }

    sg_set_page(sgt->sgl, virt_to_page(buf), BUFFER_SIZE, offset_in_page(buf));

    if (dma_map_sg(attachment->dev, sgt->sgl, 1, direction) == 0) {
        sg_free_table(sgt);
        kfree(sgt);
        return ERR_PTR(-EIO);
    }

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
    dma_free_coherent(exporter_dev, BUFFER_SIZE, buf, dma_handle);
    pr_info("DMA-BUF released and memory freed\n");
}

static const struct dma_buf_ops exporter_dmabuf_ops = {
    .attach = exporter_attach,
    .detach = exporter_detach,
    .map_dma_buf = exporter_map_dmabuf,
    .unmap_dma_buf = exporter_unmap_dmabuf,
    .release = exporter_release_dmabuf,
};

// Exported function for the importer to access the DMA-BUF
struct dma_buf *get_exporter_dmabuf(void)
{
    return dmabuf;
}
EXPORT_SYMBOL(get_exporter_dmabuf);

static int __init exporter_init(void)
{
    int ret;

    // For simplicity, exporter_dev is not initialized here
    // In practice, set this to the actual device (e.g., &pdev->dev)
    exporter_dev = NULL; // Placeholder; replace with real device in production

    // Allocate DMA memory
    buf = dma_alloc_coherent(exporter_dev, BUFFER_SIZE, &dma_handle, GFP_KERNEL);
    if (!buf) {
        pr_err("Failed to allocate DMA memory\n");
        return -ENOMEM;
    }

    // Create DMA-BUF
    struct dma_buf_export_info exp_info = {
        .exp_name = "exporter_buffer",
        .owner = THIS_MODULE,
        .ops = &exporter_dmabuf_ops,
        .size = BUFFER_SIZE,
        .flags = O_RDWR,
        .priv = buf, // Optional private data
    };

    dmabuf = dma_buf_export(&exp_info);
    if (IS_ERR(dmabuf)) {
        pr_err("Failed to export DMA-BUF\n");
        ret = PTR_ERR(dmabuf);
        dma_free_coherent(exporter_dev, BUFFER_SIZE, buf, dma_handle);
        return ret;
    }

    pr_info("Exporter module loaded, DMA-BUF created\n");
    return 0;
}

static void __exit exporter_exit(void)
{
    // DMA-BUF cleanup handled by release callback
    pr_info("Exporter module unloaded\n");
}

module_init(exporter_init);
module_exit(exporter_exit);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj");
MODULE_DESCRIPTION("DMA-BUF Exporter Module");
