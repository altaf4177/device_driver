// SPDX-License-Identifier: GPL-2.0-only
/*
 * DMA-BUF File Descriptor Sharing Importer - Part 04
 *
 * This module demonstrates how to receive and process DMA-BUF file descriptors
 * from userspace applications. It showcases the import side of FD-based buffer
 * sharing, where kernel modules receive buffers created by other components.
 *
 * Key concepts demonstrated:
 * - File descriptor to DMA-BUF conversion
 * - Cross-process buffer import
 * - Kernel-side buffer validation and processing
 * - CPU access to imported buffers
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

/* Import the DMA_BUF namespace for out-of-tree module symbol access */
MODULE_IMPORT_NS("DMA_BUF");

/* Define IOCTL command for receiving the DMA-BUF file descriptor from userspace */
#define IMPORTER_SHARE_SET_DMABUF_FD _IOW('I', 1, int)

/**
 * importer_test() - Test CPU access to imported DMA-BUF
 * @dmabuf: DMA-BUF object to test
 *
 * Demonstrates how to access imported buffer contents from kernel space.
 * This function maps the buffer for CPU access, reads its contents,
 * and validates the data transfer.
 *
 * Return: 0 on success, negative error code on failure
 */
static int importer_test(struct dma_buf *dmabuf)
{
	struct iosys_map map;
	int ret;

	pr_info("FD-Importer: Testing imported buffer (size: %zu bytes)\n", 
		dmabuf->size);

	/* Map the DMA-BUF for CPU access in the kernel */
	ret = dma_buf_vmap(dmabuf, &map);
	if (ret) {
		pr_err("FD-Importer: Failed to vmap dmabuf: %d\n", ret);
		return ret;
	}

	/* Validate the mapping */
	if (iosys_map_is_null(&map)) {
		pr_err("FD-Importer: vmap returned null mapping\n");
		dma_buf_vunmap(dmabuf, &map);
		return -ENOMEM;
	}

	/* Read and validate buffer contents */
	if (map.vaddr) {
		pr_info("FD-Importer: Successfully read buffer: \"%s\"\n", 
			(char *)map.vaddr);
		pr_info("FD-Importer: Buffer validation passed\n");
	} else {
		pr_err("FD-Importer: Invalid virtual address in mapping\n");
		dma_buf_vunmap(dmabuf, &map);
		return -EFAULT;
	}

	/* Clean up the mapping */
	dma_buf_vunmap(dmabuf, &map);
	pr_debug("FD-Importer: Unmapped buffer successfully\n");

	return 0;
}

/**
 * importer_ioctl() - Handle userspace IOCTL requests
 * @filp: File pointer
 * @cmd: IOCTL command
 * @arg: Command argument (file descriptor)
 *
 * Receives DMA-BUF file descriptors from userspace and converts them
 * to kernel DMA-BUF objects for processing. This demonstrates the
 * import side of FD-based buffer sharing.
 *
 * Return: 0 on success, negative error code on failure
 */
static long importer_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	int fd;
	struct dma_buf *dmabuf;
	int ret;

	/* Validate the IOCTL command */
	if (cmd != IMPORTER_SHARE_SET_DMABUF_FD) {
		pr_err("FD-Importer: Invalid IOCTL command: 0x%x\n", cmd);
		return -EINVAL;
	}

	/* Copy the file descriptor from userspace */
	if (copy_from_user(&fd, (int __user *)arg, sizeof(fd))) {
		pr_err("FD-Importer: Failed to copy fd from userspace\n");
		return -EFAULT;
	}

	pr_info("FD-Importer: Received file descriptor %d from userspace\n", fd);

	/* Convert the FD to a DMA-BUF object */
	dmabuf = dma_buf_get(fd);
	if (IS_ERR(dmabuf)) {
		pr_err("FD-Importer: Failed to convert fd %d to dmabuf: %ld\n", 
		       fd, PTR_ERR(dmabuf));
		return PTR_ERR(dmabuf);
	}

	pr_info("FD-Importer: Successfully imported DMA-BUF from fd %d\n", fd);

	/* Test the imported DMA-BUF */
	ret = importer_test(dmabuf);
	if (ret < 0) {
		pr_err("FD-Importer: Buffer test failed: %d\n", ret);
		dma_buf_put(dmabuf);
		return -EIO;
	}

	/* Release our reference to the DMA-BUF */
	dma_buf_put(dmabuf);
	pr_info("FD-Importer: Import processing completed successfully\n");

	return 0;
}

/* File operations for the misc device */
static struct file_operations importer_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = importer_ioctl,
};

/* Misc device structure for /dev/importer-share */
static struct miscdevice mdev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "importer-share", /* Unique name to avoid conflicts */
	.fops = &importer_fops,
};

/* Module initialization: register the misc device */
static int __init importer_init(void)
{
	int ret;

	ret = misc_register(&mdev);
	if (ret) {
		pr_err("Failed to register misc device: %d\n", ret);
		return ret;
	}

	pr_info("DMA-BUF Importer (share) initialized\n");
	return 0;
}

/* Module cleanup: deregister the misc device */
static void __exit importer_exit(void)
{
	misc_deregister(&mdev);
	pr_info("DMA-BUF Importer (share) exited\n");
}

module_init(importer_init);
module_exit(importer_exit);

MODULE_AUTHOR("Raghu Bharadwaj <raghu@techveda.org>");
MODULE_DESCRIPTION("DMA-BUF Importer example for converting FD to dma_buf in pipeline");
MODULE_LICENSE("GPL v2");
