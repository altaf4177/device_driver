// SPDX-License-Identifier: GPL-2.0-only
/*
 * DMA-BUF File Descriptor Sharing Test Application - Part 04
 *
 * This userspace application demonstrates the complete FD sharing pipeline
 * between exporter and importer kernel modules. It orchestrates the buffer
 * sharing process by obtaining a DMA-BUF file descriptor from an exporter
 * and passing it to an importer for processing.
 *
 * Key concepts demonstrated:
 * - Multi-device IOCTL communication
 * - File descriptor passing between kernel modules
 * - Cross-process buffer sharing coordination
 * - Pipeline-based buffer processing
 * - Proper error handling and cleanup
 *
 * Part of the DMA-BUF learning series for Linux Device Drivers course.
 * Track: Driver-to-Driver Pattern
 *
 * Copyright (C) 2024 Raghu Bharadwaj <raghu@techveda.org>
 */

#include <stdio.h>          /* printf, perror */
#include <stdlib.h>         /* exit codes */
#include <fcntl.h>          /* open flags */
#include <unistd.h>         /* close */
#include <sys/ioctl.h>      /* ioctl */
#include <linux/ioctl.h>    /* IOCTL macros */
#include <errno.h>          /* errno */

/* IOCTL commands matching the kernel modules */
#define EXPORTER_SHARE_GET_DMABUF_FD _IOR('E', 1, int)
#define IMPORTER_SHARE_SET_DMABUF_FD _IOW('I', 1, int)

/**
 * main() - Demonstrate FD sharing pipeline
 *
 * This application performs the complete FD sharing workflow:
 * 1. Connect to the exporter module
 * 2. Request a DMA-BUF file descriptor
 * 3. Connect to the importer module
 * 4. Pass the file descriptor for processing
 * 5. Clean up all resources
 *
 * Return: 0 on success, 1 on failure
 */
int main(void)
{
	int exporter_fd = -1;
	int importer_fd = -1;
	int dmabuf_fd = -1;
	int ret = 0;

	printf("DMA-BUF FD Sharing Pipeline Test Starting...\n");

	/* Step 1: Open the exporter device */
	exporter_fd = open("/dev/exporter-share", O_RDWR);
	if (exporter_fd < 0) {
		perror("Failed to open /dev/exporter-share");
		printf("Make sure exporter-fd.ko module is loaded\n");
		return 1;
	}
	printf("Successfully opened exporter device (fd: %d)\n", exporter_fd);

	/* Step 2: Get DMA-BUF file descriptor from exporter */
	if (ioctl(exporter_fd, EXPORTER_SHARE_GET_DMABUF_FD, &dmabuf_fd) < 0) {
		perror("Failed to get DMA-BUF FD from exporter");
		ret = 1;
		goto cleanup_exporter;
	}
	printf("Received DMA-BUF file descriptor: %d\n", dmabuf_fd);

	/* Step 3: Open the importer device */
	importer_fd = open("/dev/importer-share", O_RDWR);
	if (importer_fd < 0) {
		perror("Failed to open /dev/importer-share");
		printf("Make sure importer-fd.ko module is loaded\n");
		ret = 1;
		goto cleanup_dmabuf;
	}
	printf("Successfully opened importer device (fd: %d)\n", importer_fd);

	/* Step 4: Pass DMA-BUF file descriptor to importer */
	if (ioctl(importer_fd, IMPORTER_SHARE_SET_DMABUF_FD, &dmabuf_fd) < 0) {
		perror("Failed to set DMA-BUF FD in importer");
		ret = 1;
		goto cleanup_importer;
	}
	printf("Successfully passed DMA-BUF FD to importer for processing\n");

	printf("FD sharing pipeline completed successfully!\n");
	printf("Check kernel logs (dmesg) for detailed processing information\n");

	/* Step 5: Clean up all resources */
cleanup_importer:
	if (importer_fd >= 0) {
		close(importer_fd);
		printf("Closed importer device\n");
	}

cleanup_dmabuf:
	if (dmabuf_fd >= 0) {
		close(dmabuf_fd);
		printf("Closed DMA-BUF file descriptor\n");
	}

cleanup_exporter:
	close(exporter_fd);
	printf("Closed exporter device\n");

	return ret;
}
