// SPDX-License-Identifier: GPL-2.0-only
/*
 * DMA-BUF Buffer Synchronization Test Application - Part 05
 *
 * This userspace application demonstrates the complete synchronized buffer sharing
 * pipeline between exporter and importer kernel modules. It orchestrates the buffer
 * sharing process with proper synchronization, including both userspace memory
 * mapping and kernel-side processing validation.
 *
 * Key concepts demonstrated:
 * - Multi-device IOCTL communication with synchronization
 * - File descriptor passing with concurrent access coordination
 * - Userspace memory mapping with synchronization awareness
 * - Cross-process buffer sharing with safe access patterns
 * - Complete pipeline testing and validation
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
#include <sys/mman.h>       /* mmap, munmap */
#include <linux/ioctl.h>    /* IOCTL macros */
#include <errno.h>          /* errno */
#include <string.h>         /* strerror, strlen */

/* IOCTL commands matching the kernel modules */
#define EXPORTER_SYNC_GET_DMABUF_FD _IOR('E', 2, int)
#define IMPORTER_SYNC_SET_DMABUF_FD _IOW('I', 2, int)

/* Buffer size (matches PAGE_SIZE in kernel) */
#define BUFFER_SIZE 4096

/**
 * main() - Demonstrate synchronized buffer sharing pipeline
 *
 * This application performs the complete synchronized FD sharing workflow:
 * 1. Connect to the synchronized exporter module
 * 2. Request a DMA-BUF file descriptor
 * 3. Test userspace memory mapping with synchronization
 * 4. Connect to the synchronized importer module
 * 5. Pass the file descriptor for coordinated processing
 * 6. Clean up all resources
 *
 * Return: 0 on success, 1 on failure
 */
int main(void)
{
	int exporter_fd = -1;
	int importer_fd = -1;
	int dmabuf_fd = -1;
	void *mapped_addr = NULL;
	int ret = 0;

	printf("DMA-BUF Buffer Synchronization Test Starting...\n");

	/* Step 1: Open the synchronized exporter device */
	exporter_fd = open("/dev/exporter-sync", O_RDWR);
	if (exporter_fd < 0) {
		printf("Failed to open /dev/exporter-sync: %s\n", strerror(errno));
		printf("Make sure exporter-sync.ko module is loaded\n");
		return 1;
	}
	printf("Successfully opened synchronized exporter device (fd: %d)\n", exporter_fd);

	/* Step 2: Get synchronized DMA-BUF file descriptor */
	if (ioctl(exporter_fd, EXPORTER_SYNC_GET_DMABUF_FD, &dmabuf_fd) < 0) {
		printf("Failed to get DMA-BUF FD from exporter: %s\n", strerror(errno));
		ret = 1;
		goto cleanup_exporter;
	}
	printf("Received synchronized DMA-BUF file descriptor: %d\n", dmabuf_fd);

	/* Step 3: Test userspace memory mapping with synchronization */
	mapped_addr = mmap(NULL, BUFFER_SIZE, PROT_READ, MAP_SHARED, dmabuf_fd, 0);
	if (mapped_addr == MAP_FAILED) {
		printf("Userspace mmap failed: %s\n", strerror(errno));
		printf("Note: mmap may not be supported in all sync examples\n");
		mapped_addr = NULL;  /* Reset for cleanup logic */
	} else {
		printf("Successfully mapped synchronized buffer to userspace\n");
		printf("Userspace read from synchronized buffer: \"%s\"\n", (char *)mapped_addr);
		printf("Buffer length: %zu bytes\n", strlen((char *)mapped_addr));
		
		/* Demonstrate synchronized access */
		printf("First few bytes (hex): ");
		for (int i = 0; i < 16 && i < BUFFER_SIZE; i++) {
			printf("%02x ", ((unsigned char *)mapped_addr)[i]);
		}
		printf("\n");
	}

	/* Step 4: Open the synchronized importer device */
	importer_fd = open("/dev/importer-sync", O_RDWR);
	if (importer_fd < 0) {
		printf("Failed to open /dev/importer-sync: %s\n", strerror(errno));
		printf("Make sure importer-sync.ko module is loaded\n");
		ret = 1;
		goto cleanup_mmap;
	}
	printf("Successfully opened synchronized importer device (fd: %d)\n", importer_fd);

	/* Step 5: Pass synchronized DMA-BUF to importer for processing */
	if (ioctl(importer_fd, IMPORTER_SYNC_SET_DMABUF_FD, &dmabuf_fd) < 0) {
		printf("Failed to set DMA-BUF FD in importer: %s\n", strerror(errno));
		ret = 1;
		goto cleanup_importer;
	}
	printf("Successfully passed synchronized buffer to importer for processing\n");

	printf("Synchronized buffer sharing pipeline completed successfully!\n");
	printf("Check kernel logs (dmesg) for detailed synchronization information\n");

	/* Step 6: Clean up all resources */
cleanup_importer:
	if (importer_fd >= 0) {
		close(importer_fd);
		printf("Closed synchronized importer device\n");
	}

cleanup_mmap:
	if (mapped_addr && mapped_addr != MAP_FAILED) {
		munmap(mapped_addr, BUFFER_SIZE);
		printf("Unmapped synchronized userspace memory\n");
	}

	if (dmabuf_fd >= 0) {
		close(dmabuf_fd);
		printf("Closed synchronized DMA-BUF file descriptor\n");
	}

cleanup_exporter:
	close(exporter_fd);
	printf("Closed synchronized exporter device\n");

	return ret;
}
