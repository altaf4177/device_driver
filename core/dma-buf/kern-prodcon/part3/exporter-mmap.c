// SPDX-License-Identifier: GPL-2.0-only
/*
 * DMA-BUF Userspace Memory Mapping - Part 03
 *
 * NEW CONCEPTS: This part adds userspace access to DMA-BUF.
 *
 * What's NEW in Part 03:
 * - mmap() implementation for userspace access
 * - Misc device interface (/dev/exporter)
 * - IOCTL for FD retrieval
 * - remap_pfn_range() for kernel→user mapping
 *
 * Builds on: Part 01 (basic export), Part 02 (DMA support optional)
 *
 * Copyright (C) 2024 Raghu Bharadwaj <raghu@techveda.org>
 */

#include <linux/dma-buf.h>      /* DMA-BUF framework APIs and structures */
#include <linux/module.h>       /* Module-related macros and functions */
#include <linux/miscdevice.h>   /* For misc device registration */
#include <linux/slab.h>         /* Kernel memory allocation (kzalloc, kfree) */
#include <linux/uaccess.h>      /* For copy_to_user */
#include <linux/mm.h>           /* For remap_pfn_range */
#include <linux/iosys-map.h>    /* For iosys_map used in vmap/vunmap */
#include <linux/fdtable.h>      /* For close_fd */
#include <asm/page.h>           /* For virt_to_pfn */

/* NEW: IOCTL for userspace to get DMA-BUF file descriptor */
#define EXPORTER_GET_DMABUF_FD _IOR('E', 0, int)

/* NEW: Global for mmap-enabled DMA-BUF */
struct dma_buf *dmabuf_mmap_exported;
EXPORT_SYMBOL_GPL(dmabuf_mmap_exported);

/* Basic operations unchanged from previous parts */
static struct sg_table *exporter_map_dma_buf(struct dma_buf_attachment *attachment,
					     enum dma_data_direction dir)
{
	return NULL; /* No DMA support in this example */
}

static void exporter_unmap_dma_buf(struct dma_buf_attachment *attachment,
				   struct sg_table *table,
				   enum dma_data_direction dir)
{
	/* No-op */
}

static void exporter_release(struct dma_buf *dmabuf)
{
	if (dmabuf && dmabuf->priv) {
		kfree(dmabuf->priv);
		dmabuf->priv = NULL;
	}
	dmabuf_mmap_exported = NULL;
}

static int exporter_vmap(struct dma_buf *dmabuf, struct iosys_map *map)
{
	iosys_map_set_vaddr(map, dmabuf->priv);
	return 0;
}

static void exporter_vunmap(struct dma_buf *dmabuf, struct iosys_map *map)
{
	/* No cleanup needed */
}

/* NEW: The key function - enables userspace access via mmap() */
static int exporter_mmap(struct dma_buf *dmabuf, struct vm_area_struct *vma)
{
	void *vaddr = dmabuf->priv;
	unsigned long pfn;
	int ret;

	pr_info("Mmap-Exporter: Mapping buffer to userspace (size: %zu)\n", 
		dmabuf->size);

	/* NEW Step 1: Convert kernel virtual addr to physical page number */
	pfn = __pa(vaddr) >> PAGE_SHIFT;

	/* NEW Step 2: Map kernel buffer into userspace virtual memory */
	ret = remap_pfn_range(vma, vma->vm_start, pfn, PAGE_SIZE, vma->vm_page_prot);
	if (ret)
		return ret;

	return 0;
}

/* NEW: Operations structure now includes mmap for userspace access */
static const struct dma_buf_ops exp_dmabuf_ops = {
	.map_dma_buf = exporter_map_dma_buf,   /* basic */
	.unmap_dma_buf = exporter_unmap_dma_buf, /* basic */
	.release = exporter_release,           /* basic */
	.vmap = exporter_vmap,                 /* basic */
	.vunmap = exporter_vunmap,             /* basic */
	.mmap = exporter_mmap,                 /* NEW: userspace access */
};

/* Allocation function unchanged from part1 */
static struct dma_buf *exporter_alloc_page(void)
{
	DEFINE_DMA_BUF_EXPORT_INFO(exp_info);
	struct dma_buf *dmabuf;
	void *vaddr;

	/* Allocate DMA-capable memory for userspace mapping */
	vaddr = kzalloc(PAGE_SIZE, GFP_KERNEL | GFP_DMA32);
	if (!vaddr) {
		pr_err("Mmap-Exporter: Failed to allocate %lu bytes\n", PAGE_SIZE);
		return ERR_PTR(-ENOMEM);
	}

	/* Configure export information for mmap support */
	exp_info.ops = &exp_dmabuf_ops;
	exp_info.size = PAGE_SIZE;
	exp_info.flags = O_CLOEXEC;
	exp_info.priv = vaddr;

	/* Export the buffer with mmap capabilities */
	dmabuf = dma_buf_export(&exp_info);
	if (IS_ERR(dmabuf)) {
		pr_err("Mmap-Exporter: Failed to export DMA-BUF: %ld\n", PTR_ERR(dmabuf));
		kfree(vaddr);
		return dmabuf;
	}

	/* Initialize buffer with test data */
	strscpy(vaddr, "hello world!", PAGE_SIZE);
	pr_info("Mmap-Exporter: Created mmap-capable buffer with test data\n");

	return dmabuf;
}

/**
 * exporter_ioctl() - Handle userspace IOCTL requests
 * @filp: File pointer
 * @cmd: IOCTL command
 * @arg: Command argument
 *
 * Provides the DMA-BUF file descriptor to userspace applications
 * so they can mmap the buffer directly.
 *
 * Return: 0 on success, negative error code on failure
 */
static long exporter_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	int fd;

	if (cmd != EXPORTER_GET_DMABUF_FD) {
		pr_err("Mmap-Exporter: Invalid IOCTL command: 0x%x\n", cmd);
		return -EINVAL;
	}

	if (!dmabuf_mmap_exported) {
		pr_err("Mmap-Exporter: DMA-BUF not available\n");
		return -ENOENT;
	}

	/* Convert DMA-BUF to file descriptor for userspace */
	fd = dma_buf_fd(dmabuf_mmap_exported, O_CLOEXEC);
	if (fd < 0) {
		pr_err("Mmap-Exporter: Failed to create file descriptor: %d\n", fd);
		return fd;
	}

	/* Return file descriptor to userspace */
	if (copy_to_user((int __user *)arg, &fd, sizeof(fd))) {
		pr_err("Mmap-Exporter: Failed to copy fd to userspace\n");
		close_fd(fd);
		return -EFAULT;
	}

	pr_info("Mmap-Exporter: Provided fd %d to userspace for mmap\n", fd);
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
	.name = "exporter",
	.fops = &exporter_fops,
};

/* Module initialization: create the DMA-BUF and register the misc device */
static int __init exporter_init(void)
{
	int ret;

	dmabuf_mmap_exported = exporter_alloc_page();
	if (IS_ERR(dmabuf_mmap_exported)) {
		ret = PTR_ERR(dmabuf_mmap_exported);
		pr_err("Exporter initialization failed: %d\n", ret);
		return ret;
	}

	ret = misc_register(&mdev);
	if (ret) {
		pr_err("Failed to register misc device: %d\n", ret);
		dma_buf_put(dmabuf_mmap_exported); /* Drop reference on failure */
		return ret;
	}

	pr_info("DMA-BUF Exporter (mmap) initialized\n");
	return 0;
}

/* Module cleanup: deregister the misc device and drop the DMA-BUF reference */
static void __exit exporter_exit(void)
{
	misc_deregister(&mdev);
	if (!IS_ERR_OR_NULL(dmabuf_mmap_exported)) {
		pr_info("Dropping exporter’s reference to dmabuf_mmap_exported\n");
		dma_buf_put(dmabuf_mmap_exported);
		/* Note: debugfs may pin the module; use rmmod -f if needed */
	}
	pr_info("DMA-BUF Exporter (mmap) exited\n");
}

module_init(exporter_init);
module_exit(exporter_exit);

MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("DMA-BUF Exporter example for CPU access with userspace mmap");
MODULE_LICENSE("GPL v2");
MODULE_IMPORT_NS("DMA_BUF"); /* Import DMA_BUF namespace for 6.8.x */
