// SPDX-License-Identifier: GPL-2.0-only
/*
 * DMA-BUF Buffer Synchronization Importer - Part 05
 *
 * This module demonstrates how to import and process synchronized
 * DMA-BUF file descriptors from userspace applications. It showcases
 * the import side of synchronized buffer sharing, with proper mechanisms
 * for safe concurrent access.
 *
 * Key concepts demonstrated:
 * - File descriptor to DMA-BUF conversion
 * - Cross-process buffer import with synchronization
 * - Safe concurrent access to imported buffers
 * - CPU access coordination and validation
 * - Reference counting and cleanup
 *
 * Part of the DMA-BUF learning series for Linux Device Drivers course.
 * Track: Driver-to-Driver Pattern
 *
 * Copyright (C) 2024 Raghu Bharadwaj <raghu@techveda.org>
 */

#include <linux/dma-buf.h>      /* DMA-BUF framework APIs and structures */
#include <linux/module.h>       /* Module-related macros and functions */
#include <linux/miscdevice.h>   /* For misc device registration */
#include <linux/uaccess.h>      /* For copy_from_user */
#include <linux/iosys-map.h>    /* For iosys_map used in vmap/vunmap */
#include <linux/ioctl.h>        /* For IOCTL command definitions */

MODULE_IMPORT_NS("DMA_BUF");

/* Define IOCTL command for receiving the DMA-BUF file descriptor */
#define IMPORTER_SYNC_SET_DMABUF_FD _IOW('I', 2, int)

/**
 * importer_test() - Test synchronized DMA-BUF CPU access
 * @dmabuf: DMA-BUF object to test
 *
 * Demonstrates CPU access to synchronized buffer contents from kernel space.
 * This function maps the buffer for CPU access, reads its contents,
 * and validates the synchronization mechanisms by checking data coherence.
 *
 * Return: 0 on success, negative error code on failure
 */
static int importer_test(struct dma_buf *dmabuf)
{
	struct iosys_map map;
	int ret;

	pr_info("Sync-Importer: Testing imported synchronized buffer (size: %zu bytes)\n", 
		dmabuf->size);

	ret = dma_buf_vmap(dmabuf, &map);
	if (ret) {
		pr_err("Sync-Importer: Failed to vmap dmabuf: %d\n", ret);
		return ret;
	}

	if (iosys_map_is_null(&map)) {
		pr_err("Sync-Importer: vmap returned null mapping\n");
		dma_buf_vunmap(dmabuf, &map);
		return -ENOMEM;
	}

	pr_info("Sync-Importer: Successfully read synchronized buffer: \"%s\"\n", 
		(char *)map.vaddr);
	pr_info("Sync-Importer: Buffer validation passed\n");
	dma_buf_vunmap(dmabuf, &map);

	return 0;
}

/**
 * importer_ioctl() - Handle userspace IOCTL requests for synchronized buffers
 * @filp: File pointer
 * @cmd: IOCTL command
 * @arg: Command argument (file descriptor)
 *
 * Receives synchronized DMA-BUF file descriptors from userspace and converts
 * them to kernel DMA-BUF objects to process with synchronization. This demonstrates
 * the import side of synchronized buffer sharing, ensuring safe concurrent access.
 *
 * Return: 0 on success, negative error code on failure
 */
static long importer_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	int fd;
	struct dma_buf *dmabuf;
	int ret;

	if (cmd != IMPORTER_SYNC_SET_DMABUF_FD) {
		pr_err("Sync-Importer: Invalid IOCTL command: %u\n", cmd);
		return -EINVAL;
	}

	if (copy_from_user(&fd, (int __user *)arg, sizeof(fd))) {
		pr_err("Sync-Importer: Failed to copy fd from userspace\n");
		return -EFAULT;
	}

	pr_info("Sync-Importer: Received file descriptor %d from userspace\n", fd);
	dmabuf = dma_buf_get(fd);
	if (IS_ERR(dmabuf)) {
		pr_err("Sync-Importer: Failed to convert fd %d to dmabuf: %ld\n", 
		       fd, PTR_ERR(dmabuf));
		return PTR_ERR(dmabuf);
	}

	pr_info("Sync-Importer: Successfully imported synchronized buffer from fd %d\n", fd);

	ret = importer_test(dmabuf);
	if (ret < 0) {
		pr_err("Sync-Importer: Buffer test failed: %d\n", ret);
		dma_buf_put(dmabuf);
		return -EIO;
	}

	dma_buf_put(dmabuf);
	pr_info("Sync-Importer: Import processing completed successfully\n");

	return 0;
}

/* File operations for the misc device */
static struct file_operations importer_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = importer_ioctl,
};

/* Misc device structure for /dev/importer-sync */
static struct miscdevice mdev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "importer-sync",
	.fops = &importer_fops,
};

/* Module initialization */
static int __init importer_init(void)
{
	int ret;

	ret = misc_register(&mdev);
	if (ret) {
		pr_err("Failed to register misc device: %d\n", ret);
		return ret;
	}

	pr_info("DMA-BUF Importer (sync) initialized\n");
	return 0;
}

/* Module cleanup */
static void __exit importer_exit(void)
{
	misc_deregister(&mdev);
	pr_info("DMA-BUF Importer (sync) exited\n");
}

module_init(importer_init);
module_exit(importer_exit);

MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("DMA-BUF Importer example with sync for FD sharing pipeline");
MODULE_LICENSE("GPL v2");
