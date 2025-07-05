// SPDX-License-Identifier: GPL-2.0-only
/*
 * DMA-BUF Basic Exporter Example - Part 01
 *
 * This module demonstrates the fundamental concepts of DMA-BUF buffer
 * exporting using CPU-accessible memory. It creates a simple buffer,
 * exports it as a DMA-BUF, and makes it available to other kernel modules.
 *
 * Key concepts demonstrated:
 * - Basic DMA-BUF export workflow
 * - Virtual memory mapping (vmap) for CPU access
 * - Reference counting and cleanup
 * - Global symbol export for inter-module communication
 *
 * Copyright (C) 2024 Raghu Bharadwaj <raghu@techveda.org>
 */

#include <linux/dma-buf.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/iosys-map.h>

/*
 * Global DMA-BUF pointer exported to other modules
 * 
 * This global variable holds the exported DMA-BUF and is made available
 * to other kernel modules through EXPORT_SYMBOL_GPL. This allows the
 * importer module to access the same buffer.
 */
struct dma_buf *dmabuf_exported;
EXPORT_SYMBOL_GPL(dmabuf_exported);

/*
 * DMA-BUF Operations Implementation
 * 
 * These functions implement the dma_buf_ops interface. For this basic
 * example, we only support CPU access (vmap) and don't implement
 * actual DMA operations.
 */

/**
 * exporter_map_dma_buf() - Map buffer for DMA access
 * @attachment: DMA-BUF attachment
 * @dir: DMA data direction
 *
 * This would normally return a scatter-gather table for DMA access.
 * Since this is a CPU-only example, we return NULL to indicate no
 * DMA support.
 *
 * Return: NULL (no DMA support in this example)
 */
static struct sg_table *exporter_map_dma_buf(struct dma_buf_attachment *attachment,
					     enum dma_data_direction dir)
{
	pr_debug("DMA mapping requested but not supported in this example\n");
	return NULL;
}

/**
 * exporter_unmap_dma_buf() - Unmap DMA buffer
 * @attachment: DMA-BUF attachment
 * @table: Scatter-gather table to unmap
 * @dir: DMA data direction
 *
 * Cleanup function for DMA mapping. Since map_dma_buf returns NULL,
 * this is effectively a no-op.
 */
static void exporter_unmap_dma_buf(struct dma_buf_attachment *attachment,
				   struct sg_table *table,
				   enum dma_data_direction dir)
{
	/* No-op: no DMA mapping to clean up */
}

/**
 * exporter_release() - Release DMA-BUF resources
 * @dmabuf: DMA-BUF to release
 *
 * Called when the reference count reaches zero. This function is responsible
 * for freeing any resources allocated for the buffer. In our case, we free
 * the private buffer data that was allocated with kzalloc().
 */
static void exporter_release(struct dma_buf *dmabuf)
{
	if (dmabuf && dmabuf->priv) {
		pr_info("Releasing DMA-BUF private data (size: %zu bytes)\n", 
			dmabuf->size);
		kfree(dmabuf->priv);
		dmabuf->priv = NULL;
	}
}

/**
 * exporter_vmap() - Map buffer into kernel virtual address space
 * @dmabuf: DMA-BUF to map
 * @map: iosys_map structure to fill with mapping information
 *
 * This function provides CPU access to the buffer by mapping it into kernel
 * virtual address space. Since our buffer is already allocated with kzalloc(),
 * we simply return the existing virtual address.
 *
 * Return: 0 on success
 */
static int exporter_vmap(struct dma_buf *dmabuf, struct iosys_map *map)
{
	pr_debug("Mapping buffer for CPU access (vaddr: %p)\n", dmabuf->priv);
	iosys_map_set_vaddr(map, dmabuf->priv);
	return 0;
}

/**
 * exporter_vunmap() - Unmap kernel virtual mapping
 * @dmabuf: DMA-BUF to unmap
 * @map: iosys_map structure with mapping information
 *
 * Cleanup function for virtual mapping. Since our buffer uses static
 * allocation (kzalloc), no cleanup is needed.
 */
static void exporter_vunmap(struct dma_buf *dmabuf, struct iosys_map *map)
{
	pr_debug("Unmapping buffer from CPU access\n");
	/* No cleanup needed for kzalloc'd buffer */
}

/**
 * exporter_mmap() - Map buffer to userspace (not implemented)
 * @dmabuf: DMA-BUF to map
 * @vma: Virtual memory area for mapping
 *
 * This function would allow userspace to map the buffer. Not implemented
 * in this basic example - see Part 04 for mmap functionality.
 *
 * Return: -ENODEV (not supported)
 */
static int exporter_mmap(struct dma_buf *dmabuf, struct vm_area_struct *vma)
{
	pr_debug("Userspace mmap not supported in this example\n");
	return -ENODEV;
}

/*
 * DMA-BUF operations structure
 * 
 * This structure defines the callback functions that the DMA-BUF framework
 * will call for various operations on our buffer. We implement basic CPU
 * access (vmap/vunmap) but don't support DMA operations in this example.
 */
static const struct dma_buf_ops exp_dmabuf_ops = {
	.map_dma_buf = exporter_map_dma_buf,
	.unmap_dma_buf = exporter_unmap_dma_buf,
	.release = exporter_release,
	.vmap = exporter_vmap,
	.vunmap = exporter_vunmap,
	.mmap = exporter_mmap,
};

/**
 * exporter_alloc_page() - Allocate and export a DMA-BUF
 *
 * Creates a page-sized buffer, fills it with test data, and exports it
 * as a DMA-BUF that other modules can access.
 *
 * Return: DMA-BUF pointer on success, ERR_PTR on failure
 */
static struct dma_buf *exporter_alloc_page(void)
{
	DEFINE_DMA_BUF_EXPORT_INFO(exp_info);
	struct dma_buf *dmabuf;
	void *vaddr;

	/* Allocate a page-sized buffer */
	vaddr = kzalloc(PAGE_SIZE, GFP_KERNEL);
	if (!vaddr) {
		pr_err("Failed to allocate %lu bytes\n", PAGE_SIZE);
		return ERR_PTR(-ENOMEM);
	}

	/* Setup export information */
	exp_info.ops = &exp_dmabuf_ops;
	exp_info.size = PAGE_SIZE;
	exp_info.flags = O_CLOEXEC;
	exp_info.priv = vaddr;

	/* Export the buffer as a DMA-BUF */
	dmabuf = dma_buf_export(&exp_info);
	if (IS_ERR(dmabuf)) {
		pr_err("Failed to export DMA-BUF: %ld\n", PTR_ERR(dmabuf));
		kfree(vaddr);
		return dmabuf;
	}

	/* Fill buffer with test data */
	strscpy(vaddr, "hello world!", PAGE_SIZE);
	pr_info("Created DMA-BUF with test data: '%s'\n", (char *)vaddr);
	
	return dmabuf;
}

/**
 * exporter_init() - Module initialization function
 *
 * Called when the module is loaded. Creates and exports a DMA-BUF that
 * other modules can import and use.
 *
 * Return: 0 on success, negative error code on failure
 */
static int __init exporter_init(void)
{
	pr_info("DMA-BUF Basic Exporter (Part 01) - Initializing\n");
	
	dmabuf_exported = exporter_alloc_page();
	if (IS_ERR(dmabuf_exported)) {
		int ret = PTR_ERR(dmabuf_exported);
		pr_err("Failed to create and export DMA-BUF: %d\n", ret);
		return ret;
	}

	pr_info("DMA-BUF Exporter initialized successfully\n");
	pr_info("Buffer size: %zu bytes, available as 'dmabuf_exported'\n", 
		dmabuf_exported->size);
	return 0;
}

/**
 * exporter_exit() - Module cleanup function
 *
 * Called when the module is unloaded. Drops our reference to the DMA-BUF,
 * which may trigger its release if no other modules are using it.
 *
 * Note: If CONFIG_DMA_SHARED_BUFFER_DEBUG is enabled, debugfs may hold
 * an additional reference that prevents cleanup.
 */
static void __exit exporter_exit(void)
{
	pr_info("DMA-BUF Basic Exporter (Part 01) - Cleaning up\n");
	
	if (!IS_ERR_OR_NULL(dmabuf_exported)) {
		pr_info("Dropping exporter's reference to DMA-BUF\n");
		dma_buf_put(dmabuf_exported);
		dmabuf_exported = NULL;
		
		/*
		 * Note: debugfs may hold a reference if CONFIG_DMA_SHARED_BUFFER_DEBUG
		 * is enabled, preventing complete cleanup and module unloading.
		 */
		pr_info("If module unload fails, try 'rmmod -f' (debugfs may hold reference)\n");
	}
	
	pr_info("DMA-BUF Exporter cleanup complete\n");
}

/* Module entry points */
module_init(exporter_init);
module_exit(exporter_exit);

/* Module metadata */
MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("DMA-BUF Basic Exporter");
MODULE_LICENSE("GPL");
MODULE_VERSION("1.0");
MODULE_IMPORT_NS("DMA_BUF");
MODULE_ALIAS("dmabuf-basic-exporter");
