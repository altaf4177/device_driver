// SPDX-License-Identifier: GPL-2.0-only
/*
 * DMA-BUF Scatter-Gather Importer - Part 02
 *
 * NEW CONCEPTS: Imports from DMA-capable exporter (vs CPU-only in part1).
 *
 * What's NEW in Part 02:
 * - Import from scatter-gather capable exporter
 * - Shows CPU access to DMA-capable buffer
 * - Understanding exporter DMA capabilities don't affect importer CPU access
 *
 * Builds on: Part 01 (basic import, vmap, buffer reading)
 *
 * Copyright (C) 2024 Raghu Bharadwaj <raghu@techveda.org>
 */

#include <linux/dma-buf.h>
#include <linux/iosys-map.h>
#include <linux/module.h>
#include <linux/printk.h>

MODULE_IMPORT_NS("DMA_BUF");

/* NEW: Import from scatter-gather capable exporter */
extern struct dma_buf *dmabuf_sg_exported;

/* NOTE: CPU access method unchanged from part1 */
static int importer_test(struct dma_buf *dmabuf)
{
	struct iosys_map map;
	int ret;

	if (!dmabuf)
		return -EINVAL;

	/* Same CPU access as part1 */
	ret = dma_buf_vmap(dmabuf, &map);
	if (ret)
		return ret;

	if (iosys_map_is_null(&map)) {
		dma_buf_vunmap(dmabuf, &map);
		return -ENOMEM;
	}

	/* NEW: Buffer now comes from DMA-capable exporter */
	pr_info("SG-Importer: Read from DMA-capable buffer: '%s'\n", 
		(char *)map.vaddr);

	dma_buf_vunmap(dmabuf, &map);
	return 0;
}

/* Init/exit functions same pattern as part1 */
static int __init importer_init(void)
{
	int ret;

	if (!dmabuf_sg_exported)
		return -ENODEV;

	ret = importer_test(dmabuf_sg_exported);
	if (ret)
		return ret;

	pr_info("SG-Importer: CPU access to DMA-capable buffer successful\n");
	return 0;
}

static void __exit importer_exit(void)
{
	pr_info("DMA-BUF SG-Importer exited\n");
}

/* Module entry points */
module_init(importer_init);
module_exit(importer_exit);

/* Module metadata */
MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("DMA-BUF Scatter-Gather Importer - Track A, Part 02 of DMA-BUF Learning Series");
MODULE_LICENSE("GPL");
MODULE_VERSION("1.0");
MODULE_ALIAS("dmabuf-sg-importer");
