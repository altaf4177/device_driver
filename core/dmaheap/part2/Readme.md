# DMA Heap Array Buffer Sharing

This project demonstrates how an application can allocate an array of DMA buffers using the DMA heap interface and share them with a kernel driver. The driver uses a dummy platform device (configured for DMA) to attach, map, and retrieve the DMA addresses of the shared buffers.

## Overview

The project consists of two main components:

1. **Userspace Application (`test_array.c`):**
   - Allocates multiple DMA buffers (e.g., 4 buffers of 4KB each) using the DMA heap interface.
   - Fills each buffer with sample data.
   - Packages the file descriptors of the allocated buffers into an array structure.
   - Passes this array to the kernel driver via an ioctl.

2. **Kernel Driver (`drv_array.c`):**
   - Creates a dummy platform device to provide a valid DMA-capable device with a proper DMA mask.
   - Registers a misc device that exposes an ioctl (`MY_DMA_IOCTL_MAP_ARRAY`) to receive an array of DMA buffer file descriptors.
   - For each buffer received, the driver:
     - Retrieves the DMA buffer using `dma_buf_get()`.
     - Attaches the buffer to the dummy device using `dma_buf_attach()`.
     - Maps the buffer for DMA access via `dma_buf_map_attachment()`.
     - Extracts and prints the DMA address (from the first scatterlist entry).
   - Cleans up by unmapping, detaching, and releasing each DMA buffer.

## Design and API Details

### DMA Heap Allocation (Userspace)

- **API:** `DMA_HEAP_IOCTL_ALLOC`
  - **Purpose:** Allocates a DMA buffer from the DMA heap.
  - **Input Structure (`struct dma_heap_allocation_data`):**
    ```c
    struct dma_heap_allocation_data {
        __u64 len;           // Size of the allocation in bytes
        __u32 fd;            // Returned file descriptor for the allocated buffer
        __u32 fd_flags;      // Flags (e.g., O_RDWR | O_CLOEXEC)
        __u64 heap_flags;    // Heap-specific flags (usually 0)
    };
    ```
  - **Usage:** The userspace application issues an ioctl to allocate a buffer and obtains its file descriptor.

### DMA Buffer Array Sharing

- **API:** `MY_DMA_IOCTL_MAP_ARRAY`
  - **Purpose:** Passes an array of DMA buffer file descriptors from userspace to the driver.
  - **Definition:**  
    ```c
    #define MAX_BUFFERS 4
    #define MY_DMA_IOCTL_MAP_ARRAY _IOW('M', 3, struct dma_buffer_array)
    ```
  - **Input Structure (`struct dma_buffer_array`):**
    ```c
    struct dma_buffer_array {
        __u32 count;           // Number of buffers in the array
        int fds[MAX_BUFFERS];  // Array of DMA buffer file descriptors
    };
    ```
  - **Usage:** The application collects the allocated DMA buffer FDs into this structure and sends it to the driver via an ioctl.

### DMA Mapping in the Driver

- **Key Functions:**
  - `dma_buf_get(int fd)`: Convert a file descriptor into a `struct dma_buf *`.
  - `dma_buf_attach(struct dma_buf *buf, struct device *dev)`: Attach the DMA buffer to a device.
  - `dma_buf_map_attachment(struct dma_buf_attachment *attach, enum dma_data_direction direction)`: Map the attached buffer for DMA access, returning an `sg_table`.
  - `sg_dma_address(struct scatterlist *sg)`: Get the DMA address from a scatterlist entry.
  - **Cleanup:** Use `dma_buf_unmap_attachment()`, `dma_buf_detach()`, and `dma_buf_put()` to free resources.

- **Dummy Platform Device:**
  - A dummy platform device is registered (via `platform_device_register_simple()`) and configured with a DMA mask (using `dma_set_mask_and_coherent()`).
  - The device pointer from this dummy device is used during DMA buffer attachment and mapping, ensuring proper DMA support.

## Building and Running

### Building the Kernel Driver

1. **Compile the Driver:**
   - Use your kernel build system to compile `drv_array.c` into a kernel module (e.g., `drv_array.ko`).

2. **Load the Driver:**
   ```bash
   sudo insmod drv_array.ko

