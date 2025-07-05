#include <linux/module.h>
#include <linux/device.h>
#include <linux/dma-buf.h>
#include <linux/dmaengine.h>
#include <linux/slab.h>

static struct device *importer_dev; // Should be set to the importer's device
static struct dma_chan *dma_chan;   // Should be set to the importer's DMA channel

// Function to set up DMA transfer using the DMA-BUF
static int setup_dma_transfer(struct dma_buf *dmabuf)
{
    struct dma_buf_attachment *attachment;
    struct sg_table *sgt;
    enum dma_data_direction direction = DMA_BIDIRECTIONAL; // Adjust as needed

    // Attach to the DMA-BUF
    attachment = dma_buf_attach(dmabuf, importer_dev);
    if (IS_ERR(attachment)) {
        pr_err("Failed to attach to DMA-BUF\n");
        return PTR_ERR(attachment);
    }

    // Map the attachment
    sgt = dma_buf_map_attachment(attachment, direction);
    if (IS_ERR(sgt)) {
        pr_err("Failed to map DMA-BUF attachment\n");
        dma_buf_detach(dmabuf, attachment);
        return PTR_ERR(sgt);
    }

    // Set up DMA transfer
    struct dma_async_tx_descriptor *desc;
    desc = dmaengine_prep_slave_sg(dma_chan, sgt->sgl, sgt->nents, direction, DMA_PREP_INTERRUPT);
    if (!desc) {
        pr_err("Failed to prepare DMA transfer\n");
        goto cleanup;
    }

    dma_cookie_t cookie = dmaengine_submit(desc);
    if (dma_submit_error(cookie)) {
        pr_err("Failed to submit DMA transfer\n");
        goto cleanup;
    }

    dma_async_issue_pending(dma_chan);
    pr_info("DMA transfer started\n");

    // Cleanup (in practice, wait for transfer completion)
    dma_buf_unmap_attachment(attachment, sgt, direction);
    dma_buf_detach(dmabuf, attachment);
    return 0;

cleanup:
    dma_buf_unmap_attachment(attachment, sgt, direction);
    dma_buf_detach(dmabuf, attachment);
    return -EIO;
}

static int __init importer_init(void)
{
    struct dma_buf *dmabuf;

    // For simplicity, importer_dev and dma_chan are not initialized here
    // In practice, set these appropriately (e.g., via DMA engine API)
    importer_dev = NULL; // Placeholder; replace with real device in production
    dma_chan = NULL;     // Placeholder; replace with real DMA channel

    // Get the DMA-BUF from the exporter
    dmabuf = get_exporter_dmabuf();
    if (!dmabuf) {
        pr_err("Failed to get DMA-BUF from exporter\n");
        return -ENODEV;
    }

    // Set up the DMA transfer
    int ret = setup_dma_transfer(dmabuf);
    if (ret) {
        pr_err("Failed to set up DMA transfer\n");
        return ret;
    }

    pr_info("Importer module loaded and DMA transfer initiated\n");
    return 0;
}

static void __exit importer_exit(void)
{
    // Cleanup if needed
    pr_info("Importer module unloaded\n");
}

module_init(importer_init);
module_exit(importer_exit);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("Raghu Bharadwaj");
MODULE_DESCRIPTION("DMA-BUF Importer Module");
MODULE_SOFTDEP("pre: exporter");
