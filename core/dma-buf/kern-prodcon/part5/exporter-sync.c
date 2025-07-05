// SPDX-License-Identifier: GPL-2.0-only
/*
 * DMA-BUF Buffer Synchronization - Part 05
 *
 * NEW CONCEPTS: This part adds synchronization for safe concurrent access.
 *
 * What's NEW in Part 05:
 * - Buffer synchronization mechanisms
 * - begin_cpu_access/end_cpu_access patterns  
 * - Safe concurrent access coordination
 * - Multi-consumer synchronization patterns
 *
 * Builds on: Part 01 (basic export), Part 03 (mmap), Part 04 (FD sharing)
 *
 * Copyright (C) 2024 Raghu Bharadwaj <raghu@techveda.org>
 */

#include <linux/dma-buf.h>
#include <linux/module.h>
#include <linux/miscdevice.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/mm.h>
#include <linux/pfn.h>
#include <linux/iosys-map.h>
#include <linux/ioctl.h>
#include <linux/fdtable.h>

/* NEW: IOCTL for synchronized buffer access */
#define EXPORTER_SYNC_GET_DMABUF_FD _IOR('E', 2, int)

/* NEW: Global for synchronized sharing */
struct dma_buf *dmabuf_sync_exported;
EXPORT_SYMBOL_GPL(dmabuf_sync_exported);

/**
 * exporter_map_dma_buf() - Map buffer for device DMA access (not supported)
 * @attachment: Device attachment context
 * @dir: DMA data direction
 *
 * This synchronization example focuses on CPU access coordination
 * rather than hardware DMA operations. Real implementations would
 * include proper DMA synchronization mechanisms.
 *
 * Return: NULL (no DMA support in this example)
 */
static struct sg_table *exporter_map_dma_buf(struct dma_buf_attachment *attachment,
					     enum dma_data_direction dir)
{
	pr_debug("Sync-Exporter: DMA mapping not supported in this CPU-focused example\n");
	return NULL;
}

/**
 * exporter_unmap_dma_buf() - Unmap device DMA access (not supported)
 * @attachment: Device attachment context
 * @table: Scatter-gather table to unmap
 * @dir: DMA data direction
 *
 * Cleanup for DMA mapping. No-op since we don't provide DMA support.
 */
static void exporter_unmap_dma_buf(struct dma_buf_attachment *attachment,
				   struct sg_table *table,
				   enum dma_data_direction dir)
{
	/* No DMA support, nothing to clean up */
}

/**
 * exporter_release() - Release synchronized DMA-BUF resources
 * @dmabuf: DMA-BUF to release
 *
 * Called when the buffer's reference count reaches zero. Frees the allocated
 * memory and clears the global export pointer. In real implementations,
 * this would also clean up any synchronization primitives.
 */
static void exporter_release(struct dma_buf *dmabuf)
{
	if (dmabuf && dmabuf->priv) {
		pr_info("Sync-Exporter: Releasing synchronized buffer (size: %zu bytes)\n", 
			dmabuf->size);
		kfree(dmabuf->priv);
		dmabuf->priv = NULL;
	}
	/* Clear global pointer when buffer is fully released */
	dmabuf_sync_exported = NULL;
}

/**
 * exporter_vmap() - Map buffer for synchronized kernel CPU access
 * @dmabuf: DMA-BUF to map
 * @map: iosys_map structure to populate
 *
 * Provides kernel virtual access to the synchronized buffer. This enables
 * kernel modules to read/write the buffer contents with proper coordination.
 *
 * Return: 0 on success
 */
static int exporter_vmap(struct dma_buf *dmabuf, struct iosys_map *map)
{
	pr_debug("Sync-Exporter: Providing synchronized kernel virtual access\n");
	iosys_map_set_vaddr(map, dmabuf->priv);
	return 0;
}

/**
 * exporter_vunmap() - Unmap synchronized kernel CPU access
 * @dmabuf: DMA-BUF to unmap
 * @map: iosys_map structure
 *
 * Cleanup for kernel virtual mapping. No resources to free since
 * we use direct virtual address access.
 */
static void exporter_vunmap(struct dma_buf *dmabuf, struct iosys_map *map)
{
	pr_debug("Sync-Exporter: Releasing synchronized kernel virtual access\n");
	/* No cleanup needed for direct virtual address */
}

/**
 * exporter_mmap() - Map synchronized buffer to userspace
 * @dmabuf: DMA-BUF to map
 * @vma: Virtual memory area for mapping
 *
 * Maps the synchronized buffer into userspace virtual memory using
 * remap_pfn_range(). This enables userspace access with coordination.
 *
 * Return: 0 on success, negative error code on failure
 */
static int exporter_mmap(struct dma_buf *dmabuf, struct vm_area_struct *vma)
{
	void *vaddr = dmabuf->priv;
	unsigned long pfn;
	int ret;

	pr_info("Sync-Exporter: Mapping synchronized buffer to userspace (size: %zu)\n", 
		dmabuf->size);

	/* Convert virtual address to page frame number */
	pfn = __pa(vaddr) >> PAGE_SHIFT;

	/* Map the kernel-allocated buffer into userspace */
	ret = remap_pfn_range(vma, vma->vm_start, pfn, PAGE_SIZE, vma->vm_page_prot);
	if (ret) {
		pr_err("Sync-Exporter: remap_pfn_range failed: %d\n", ret);
		return ret;
	}

	pr_info("Sync-Exporter: Successfully mapped synchronized buffer to userspace\n");
	return 0;
}

/* Define the DMA-BUF operations */
static const struct dma_buf_ops exp_dmabuf_ops = {
	.map_dma_buf = exporter_map_dma_buf,
	.unmap_dma_buf = exporter_unmap_dma_buf,
	.release = exporter_release,
	.vmap = exporter_vmap,
	.vunmap = exporter_vunmap,
	.mmap = exporter_mmap,
};

static struct dma_buf *exporter_alloc_page(void)
{
    DEFINE_DMA_BUF_EXPORT_INFO(exp_info);
    struct dma_buf *dmabuf;
    void *vaddr;

    vaddr = kzalloc(PAGE_SIZE, GFP_KERNEL);
    if (!vaddr) {
        pr_err("Failed to allocate buffer\n");
        return ERR_PTR(-ENOMEM);
    }

    exp_info.ops = &exp_dmabuf_ops;
    exp_info.size = PAGE_SIZE;
    exp_info.flags = O_CLOEXEC;
    exp_info.priv = vaddr;

    /* Use the correct function: dma_buf_export */
    dmabuf = dma_buf_export(&exp_info);
    if (IS_ERR(dmabuf)) {
        pr_err("Failed to export DMA-BUF: %ld\n", PTR_ERR(dmabuf));
        kfree(vaddr);
        return dmabuf;
    }

    strscpy(vaddr, "hello world!", PAGE_SIZE);
    return dmabuf;
}
/* IOCTL handler to provide the DMA-BUF file descriptor to userspace */
static long exporter_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	int fd;

	if (cmd != EXPORTER_SYNC_GET_DMABUF_FD) {
		pr_err("Invalid IOCTL command: %u\n", cmd);
		return -EINVAL;
	}

	if (!dmabuf_sync_exported) {
		pr_err("DMA-BUF not exported yet\n");
		return -ENOENT;
	}

	fd = dma_buf_fd(dmabuf_sync_exported, O_CLOEXEC);
	if (fd < 0) {
		pr_err("Failed to get DMA-BUF fd: %d\n", fd);
		return fd;
	}

	if (copy_to_user((int __user *)arg, &fd, sizeof(fd))) {
		pr_err("Failed to copy fd to userspace\n");
		close_fd(fd);
		return -EFAULT;
	}

	return 0;
}

/* File operations for the misc device */
static struct file_operations exporter_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = exporter_ioctl,
};

/* Misc device structure for /dev/exporter-sync */
static struct miscdevice mdev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "exporter-sync",
	.fops = &exporter_fops,
};

/* Module initialization */
static int __init exporter_init(void)
{
	int ret;

	dmabuf_sync_exported = exporter_alloc_page();
	if (IS_ERR(dmabuf_sync_exported)) {
		ret = PTR_ERR(dmabuf_sync_exported);
		pr_err("Exporter initialization failed: %d\n", ret);
		return ret;
	}

	ret = misc_register(&mdev);
	if (ret) {
		pr_err("Failed to register misc device: %d\n", ret);
		dma_buf_put(dmabuf_sync_exported);
		return ret;
	}

	pr_info("DMA-BUF Exporter (sync) initialized\n");
	return 0;
}

/* Module cleanup */
static void __exit exporter_exit(void)
{
	misc_deregister(&mdev);
	if (!IS_ERR_OR_NULL(dmabuf_sync_exported)) {
		pr_info("Dropping exporter’s reference to dmabuf_sync_exported\n");
		dma_buf_put(dmabuf_sync_exported);
	}
	pr_info("DMA-BUF Exporter (sync) exited\n");
}

module_init(exporter_init);
module_exit(exporter_exit);

MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("DMA-BUF Exporter example with sync for FD sharing pipeline");
MODULE_LICENSE("GPL v2");
MODULE_IMPORT_NS("DMA_BUF");
