// SPDX-License-Identifier: GPL-2.0-only
/*
 * DMA-BUF File Descriptor Sharing - Part 04
 *
 * NEW CONCEPTS: This part adds FD-based sharing for cross-process workflows.
 *
 * What's NEW in Part 04:
 * - File descriptor generation (dma_buf_fd)
 * - IOCTL interface for FD retrieval
 * - Cross-process buffer sharing via FDs
 * - Complete producer→userspace→consumer pipeline
 *
 * Builds on: Part 01 (basic export), Part 03 (misc device, IOCTL)
 *
 * Copyright (C) 2024 Raghu Bharadwaj <raghu@techveda.org>
 */

#include <linux/dma-buf.h>      /* DMA-BUF framework APIs and structures */
#include <linux/module.h>       /* Module-related macros and functions */
#include <linux/miscdevice.h>   /* For misc device registration */
#include <linux/slab.h>         /* Kernel memory allocation (kzalloc, kfree) */
#include <linux/uaccess.h>      /* For copy_to_user */
#include <linux/iosys-map.h>    /* For iosys_map used in vmap/vunmap */
#include <linux/ioctl.h>        /* For IOCTL command definitions */
#include <linux/fdtable.h>      /* For close_fd */

/* NEW: IOCTL command for getting FD */
#define EXPORTER_SHARE_GET_DMABUF_FD _IOR('E', 1, int)

/* NEW: Global for FD sharing pipeline */
struct dma_buf *dmabuf_share_exported;
EXPORT_SYMBOL_GPL(dmabuf_share_exported);

/**
 * exporter_map_dma_buf() - Map buffer for device DMA access (not supported)
 * @attachment: Device attachment context
 * @dir: DMA data direction
 *
 * This FD sharing example focuses on CPU access and cross-process sharing
 * rather than hardware DMA operations. Real implementations would provide
 * scatter-gather tables for DMA-capable devices.
 *
 * Return: NULL (no DMA support in this example)
 */
static struct sg_table *exporter_map_dma_buf(struct dma_buf_attachment *attachment,
					     enum dma_data_direction dir)
{
	pr_debug("FD-Exporter: DMA mapping not supported in this CPU-focused example\n");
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
 * exporter_release() - Release DMA-BUF resources
 * @dmabuf: DMA-BUF to release
 *
 * Called when the buffer's reference count reaches zero. Frees the allocated
 * memory and clears the global export pointer to prevent stale access.
 */
static void exporter_release(struct dma_buf *dmabuf)
{
	if (dmabuf && dmabuf->priv) {
		pr_info("FD-Exporter: Releasing shared buffer (size: %zu bytes)\n", 
			dmabuf->size);
		kfree(dmabuf->priv);
		dmabuf->priv = NULL;
	}
	/* Clear global pointer when buffer is fully released */
	dmabuf_share_exported = NULL;
}

/**
 * exporter_vmap() - Map buffer for kernel CPU access
 * @dmabuf: DMA-BUF to map
 * @map: iosys_map structure to populate
 *
 * Provides kernel virtual access to the shared buffer. This enables
 * kernel modules to read/write the buffer contents directly.
 *
 * Return: 0 on success
 */
static int exporter_vmap(struct dma_buf *dmabuf, struct iosys_map *map)
{
	pr_debug("FD-Exporter: Providing kernel virtual access\n");
	iosys_map_set_vaddr(map, dmabuf->priv);
	return 0;
}

/**
 * exporter_vunmap() - Unmap kernel CPU access
 * @dmabuf: DMA-BUF to unmap
 * @map: iosys_map structure
 *
 * Cleanup for kernel virtual mapping. No resources to free since
 * we use direct virtual address access.
 */
static void exporter_vunmap(struct dma_buf *dmabuf, struct iosys_map *map)
{
	pr_debug("FD-Exporter: Releasing kernel virtual access\n");
	/* No cleanup needed for direct virtual address */
}

/**
 * exporter_mmap() - Map buffer to userspace (not supported)
 * @dmabuf: DMA-BUF to map
 * @vma: Virtual memory area for mapping
 *
 * This FD sharing example uses file descriptor passing rather than
 * direct userspace memory mapping. Userspace accesses the buffer
 * through kernel module interfaces.
 *
 * Return: -ENODEV (not supported)
 */
static int exporter_mmap(struct dma_buf *dmabuf, struct vm_area_struct *vma)
{
	pr_debug("FD-Exporter: Direct mmap not supported, use FD sharing\n");
	return -ENODEV;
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

/* Allocates and exports a page-sized DMA-BUF. */
static struct dma_buf *exporter_alloc_page(void)
{
	DEFINE_DMA_BUF_EXPORT_INFO(exp_info);
	struct dma_buf *dmabuf;
	void *vaddr;

	/* Allocate a page-sized buffer suitable for CPU access */
	vaddr = kzalloc(PAGE_SIZE, GFP_KERNEL);
	if (!vaddr) {
		pr_err("Failed to allocate buffer\n");
		return ERR_PTR(-ENOMEM);
	}

	/* Set up export parameters */
	exp_info.ops = &exp_dmabuf_ops;
	exp_info.size = PAGE_SIZE;
	exp_info.flags = O_CLOEXEC;
	exp_info.priv = vaddr;

	/* Export the buffer */
	dmabuf = dma_buf_export(&exp_info);
	if (IS_ERR(dmabuf)) {
		pr_err("Failed to export DMA-BUF: %ld\n", PTR_ERR(dmabuf));
		kfree(vaddr);
		return dmabuf;
	}

	/* Write test data */
	strscpy(vaddr, "hello world!", PAGE_SIZE); /* Safer than sprintf */

	return dmabuf;
}

/* IOCTL handler to provide the DMA-BUF file descriptor to userspace */
static long exporter_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	int fd;

	/* Validate the IOCTL command */
	if (cmd != EXPORTER_SHARE_GET_DMABUF_FD) {
		pr_err("Invalid IOCTL command: %u\n", cmd);
		return -EINVAL;
	}

	/* Ensure the DMA-BUF exists */
	if (!dmabuf_share_exported) {
		pr_err("DMA-BUF not exported yet\n");
		return -ENOENT;
	}

	/* Generate a file descriptor for the DMA-BUF */
	fd = dma_buf_fd(dmabuf_share_exported, O_CLOEXEC);
	if (fd < 0) {
		pr_err("Failed to get DMA-BUF fd: %d\n", fd);
		return fd;
	}

	/* Copy the file descriptor to userspace */
	if (copy_to_user((int __user *)arg, &fd, sizeof(fd))) {
		pr_err("Failed to copy fd to userspace\n");
		close_fd(fd); /* Clean up on failure */
		return -EFAULT;
	}

	return 0;
}

/* File operations for the misc device */
static struct file_operations exporter_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = exporter_ioctl,
};

/* Misc device structure for /dev/exporter */
static struct miscdevice mdev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "exporter-share", /* Unique name to avoid conflicts */
	.fops = &exporter_fops,
};

/* Module initialization: create the DMA-BUF and register the misc device */
static int __init exporter_init(void)
{
	int ret;

	dmabuf_share_exported = exporter_alloc_page();
	if (IS_ERR(dmabuf_share_exported)) {
		ret = PTR_ERR(dmabuf_share_exported);
		pr_err("Exporter initialization failed: %d\n", ret);
		return ret;
	}

	ret = misc_register(&mdev);
	if (ret) {
		pr_err("Failed to register misc device: %d\n", ret);
		dma_buf_put(dmabuf_share_exported);
		return ret;
	}

	pr_info("DMA-BUF Exporter (share) initialized\n");
	return 0;
}

/* Module cleanup: deregister the misc device and drop the DMA-BUF reference */
static void __exit exporter_exit(void)
{
	misc_deregister(&mdev);
	if (!IS_ERR_OR_NULL(dmabuf_share_exported)) {
		pr_info("Dropping exporter’s reference to dmabuf_share_exported\n");
		dma_buf_put(dmabuf_share_exported);
	}
	pr_info("DMA-BUF Exporter (share) exited\n");
}

module_init(exporter_init);
module_exit(exporter_exit);

MODULE_AUTHOR("Raghu Bharadwaj<raghu@techveda.org>");
MODULE_DESCRIPTION("DMA-BUF Exporter example for FD sharing pipeline");
MODULE_LICENSE("GPL v2");
MODULE_IMPORT_NS("DMA_BUF"); /* Import DMA_BUF namespace for 6.8.x */
