// SPDX-License-Identifier: GPL-2.0-only
/*
 * DMA-BUF Scatter-Gather Exporter - Part 02
 *
 * NEW CONCEPTS: This part adds hardware DMA support to the basic exporter.
 * 
 * What's NEW in Part 02:
 * - Scatter-gather table creation for hardware DMA
 * - Device attach/detach callbacks
 * - DMA mapping (dma_map_single/dma_unmap_single)
 * - Support for actual hardware access patterns
 *
 * Builds on: Part 01 (basic export, vmap, reference counting)
 *
 * Copyright (C) 2024 Raghu Bharadwaj <raghu@techveda.org>
 */

#include <linux/dma-buf.h>      /* DMA-BUF framework APIs and structures */
#include <linux/module.h>       /* Module-related macros and functions */
#include <linux/slab.h>         /* Kernel memory allocation (kzalloc, kfree) */
#include <linux/iosys-map.h>    /* For iosys_map used in vmap/vunmap */
#include <linux/dma-mapping.h>  /* DMA mapping functions (dma_map_single, etc.) */

/* NEW: Unique global for scatter-gather enabled DMA-BUF */
struct dma_buf *dmabuf_sg_exported;
EXPORT_SYMBOL_GPL(dmabuf_sg_exported);

/* NEW: Enhanced operations - now with real DMA support via scatter-gather */

/* NEW: Device lifecycle callbacks for hardware DMA */
static int exporter_attach(struct dma_buf *dmabuf, struct dma_buf_attachment *attachment)
{
	pr_info("SG-Exporter: Device %s attached to DMA-BUF\n", 
		dev_name(attachment->dev));
	return 0;
}

static void exporter_detach(struct dma_buf *dmabuf, struct dma_buf_attachment *attachment)
{
	pr_info("SG-Exporter: Device %s detached from DMA-BUF\n", 
		dev_name(attachment->dev));
}

/* NEW: The key difference - real scatter-gather table for hardware DMA */
static struct sg_table *exporter_map_dma_buf(struct dma_buf_attachment *attachment,
					     enum dma_data_direction dir)
{
	void *vaddr = attachment->dmabuf->priv;
	struct sg_table *table;
	dma_addr_t dma_addr;
	int err;

	pr_debug("SG-Exporter: Mapping buffer for DMA (direction: %d)\n", dir);

	/* NEW Step 1: Allocate scatter-gather table structure */
	table = kmalloc(sizeof(*table), GFP_KERNEL);
	if (!table)
		return ERR_PTR(-ENOMEM);

	/* NEW Step 2: Initialize sg_table with one entry */
	err = sg_alloc_table(table, 1, GFP_KERNEL);
	if (err) {
		kfree(table);
		return ERR_PTR(err);
	}

	/* NEW Step 3: Create DMA mapping for hardware access */
	dma_addr = dma_map_single(attachment->dev, vaddr, PAGE_SIZE, dir);
	if (dma_mapping_error(attachment->dev, dma_addr)) {
		sg_free_table(table);
		kfree(table);
		return ERR_PTR(-ENOMEM);
	}

	/* NEW Step 4: Store DMA address in scatter-gather entry */
	sg_dma_address(table->sgl) = dma_addr;
	sg_dma_len(table->sgl) = PAGE_SIZE;

	pr_info("SG-Exporter: Buffer mapped for DMA at address %pad\n", &dma_addr);
	return table;
}

/* NEW: Cleanup scatter-gather resources */
static void exporter_unmap_dma_buf(struct dma_buf_attachment *attachment,
				   struct sg_table *table,
				   enum dma_data_direction dir)
{
	dma_addr_t dma_addr = sg_dma_address(table->sgl);
	dma_unmap_single(attachment->dev, dma_addr, PAGE_SIZE, dir);
	sg_free_table(table);
	kfree(table);
}

/* Unchanged from part1: release, vmap, vunmap, mmap */
static void exporter_release(struct dma_buf *dmabuf)
{
	if (dmabuf && dmabuf->priv) {
		kfree(dmabuf->priv);
		dmabuf->priv = NULL;
	}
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

static int exporter_mmap(struct dma_buf *dmabuf, struct vm_area_struct *vma)
{
	return -ENODEV; /* See part3 for mmap */
}

/* NEW: Now includes attach/detach + real DMA mapping callbacks */
static const struct dma_buf_ops exp_dmabuf_ops = {
	.attach = exporter_attach,        /* NEW */
	.detach = exporter_detach,        /* NEW */
	.map_dma_buf = exporter_map_dma_buf,    /* NEW: real implementation */
	.unmap_dma_buf = exporter_unmap_dma_buf, /* NEW: real implementation */
	.release = exporter_release,      /* from part1 */
	.vmap = exporter_vmap,            /* from part1 */
	.vunmap = exporter_vunmap,        /* from part1 */
	.mmap = exporter_mmap,            /* from part1 */
};

/* NEW: Now exports with full DMA capabilities (vs CPU-only in part1) */
static struct dma_buf *exporter_alloc_page(void)
{
	DEFINE_DMA_BUF_EXPORT_INFO(exp_info);
	struct dma_buf *dmabuf;
	void *vaddr;

	/* Allocate buffer memory */
	vaddr = kzalloc(PAGE_SIZE, GFP_KERNEL);
	if (!vaddr) {
		pr_err("SG-Exporter: Failed to allocate %lu bytes\n", PAGE_SIZE);
		return ERR_PTR(-ENOMEM);
	}

	/* Configure export information */
	exp_info.ops = &exp_dmabuf_ops;
	exp_info.size = PAGE_SIZE;
	exp_info.flags = O_CLOEXEC;
	exp_info.priv = vaddr;

	/* Export the buffer with DMA capabilities */
	dmabuf = dma_buf_export(&exp_info);
	if (IS_ERR(dmabuf)) {
		pr_err("SG-Exporter: Failed to export DMA-BUF: %ld\n", PTR_ERR(dmabuf));
		kfree(vaddr);
		return dmabuf;
	}

	/* Initialize buffer with test data */
	strscpy(vaddr, "hello world!", PAGE_SIZE);
	pr_info("SG-Exporter: Created DMA-capable buffer with test data\n");
	
	return dmabuf;
}

/**
 * exporter_init() - Module initialization function
 *
 * Initializes the scatter-gather capable DMA-BUF exporter.
 *
 * Return: 0 on success, negative error code on failure
 */
static int __init exporter_init(void)
{
	pr_info("DMA-BUF Scatter-Gather Exporter (Track A, Part 02) - Initializing\n");
	
	dmabuf_sg_exported = exporter_alloc_page();
	if (IS_ERR(dmabuf_sg_exported)) {
		int ret = PTR_ERR(dmabuf_sg_exported);
		pr_err("SG-Exporter: Initialization failed: %d\n", ret);
		return ret;
	}

	pr_info("SG-Exporter: Initialized successfully\n");
	pr_info("SG-Exporter: Buffer available as 'dmabuf_sg_exported' with DMA support\n");
	return 0;
}

/**
 * exporter_exit() - Module cleanup function
 *
 * Drops the module's reference to the DMA-BUF, potentially triggering
 * cleanup if no other modules are using it.
 */
static void __exit exporter_exit(void)
{
	pr_info("DMA-BUF Scatter-Gather Exporter (Track A, Part 02) - Cleaning up\n");
	
	if (!IS_ERR_OR_NULL(dmabuf_sg_exported)) {
		pr_info("SG-Exporter: Dropping reference to DMA-BUF\n");
		dma_buf_put(dmabuf_sg_exported);
		dmabuf_sg_exported = NULL;
		
		pr_info("SG-Exporter: If unload fails, debugfs may hold reference (use rmmod -f)\n");
	}
	
	pr_info("SG-Exporter: Cleanup complete\n");
}

/* Module entry points */
module_init(exporter_init);
module_exit(exporter_exit);

/* Module metadata */
MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("DMA-BUF Scatter-Gather Exporter - Track A, Part 02 of DMA-BUF Learning Series");
MODULE_LICENSE("GPL");
MODULE_VERSION("1.0");
MODULE_IMPORT_NS("DMA_BUF");
MODULE_ALIAS("dmabuf-sg-exporter");
