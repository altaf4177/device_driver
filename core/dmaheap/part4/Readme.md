# Asynchronous DMA Buffer Processing with DMA Heap

This project demonstrates an end-to-end asynchronous DMA buffer processing pipeline where a user application and a kernel driver share a DMA heap buffer. The application writes frame data into the buffer at regular intervals and signals the driver to process the frame. The driver maps the buffer, prints its contents and the DMA address, simulates a DMA transfer, and then notifies the application (using asynchronous notifications via SIGIO) that the processing is complete. Upon receiving the notification, the application writes the next frame into the same buffer.

---

## Overview

**Key Components:**

- **DMA Heap:**  
  The application allocates a DMA-capable buffer from a DMA heap. This buffer is shared between user space and kernel space via the `dma_buf` framework.

- **User Application:**  
  - Allocates and maps a DMA buffer from the DMA heap.
  - Writes frame strings ("frame1", "frame2", …) into the buffer.
  - Signals the driver to process the buffer using an ioctl.
  - Registers for asynchronous notifications (SIGIO) so it is alerted when the driver has completed processing.
  - Upon notification, writes the next frame.

- **Kernel Driver:**  
  - Uses a dummy platform device (configured with a DMA mask) to provide valid DMA mapping support.
  - Implements an ioctl (`MY_DMA_IOCTL_PROCESS_ASYNC`) that:
    - Retrieves the DMA buffer from the provided file descriptor.
    - Synchronizes CPU access using `dma_buf_begin_cpu_access()` and `dma_buf_end_cpu_access()`.
    - Attaches and maps the buffer to retrieve the DMA address.
    - Prints the frame string (buffer content) and the DMA address.
    - Calls a helper function (`simulate_dma_transfer()`) to simulate a DMA transfer (with a delay and commented pseudo-code for real hardware programming).
    - Signals the application via asynchronous notification (SIGIO) when processing is complete.

---

## Design Details

### DMA Heap and dma_buf APIs

- **DMA Heap Allocation:**
  - The user application opens `/dev/dma_heap/system` and issues an ioctl with the command `DMA_HEAP_IOCTL_ALLOC` using the structure:
    ```c
    struct dma_heap_allocation_data {
        __u64 len;           // Allocation size in bytes
        __u32 fd;            // Returned file descriptor
        __u32 fd_flags;      // e.g., O_RDWR | O_CLOEXEC
        __u64 heap_flags;    // Typically 0 (default)
    };
    ```
  
- **dma_buf API Functions:**
  - `dma_buf_get(int fd)`: Converts a file descriptor into a `struct dma_buf *`.
  - `dma_buf_begin_cpu_access()/dma_buf_end_cpu_access()`: Synchronize CPU access to the buffer (for cache coherency).
  - `dma_buf_attach()`: Attaches the dma_buf to a device.
  - `dma_buf_map_attachment()`: Maps the attached buffer, returning an `sg_table` to retrieve DMA addresses.
  - `dma_buf_vmap()/dma_buf_vunmap()`: Map/unmap the buffer into kernel virtual address space for direct CPU access.

### Asynchronous Notification

- The driver registers asynchronous notification support via the `fasync` file operation.
- When processing is complete, the driver calls `kill_fasync()` to send a `SIGIO` signal to the user application.
- The application sets up a signal handler (using `sigaction`) to catch `SIGIO` and proceeds to write the next frame.

### Simulated DMA Transfer

- The function `simulate_dma_transfer()` prints the DMA address and size and simulates a delay (using `msleep()`) to mimic programming a DMA transfer.
- Comments within the function indicate where actual hardware register writes would occur in a real-world scenario.

---

## API Summary

- **Custom Ioctl Command:**
  - `MY_DMA_IOCTL_PROCESS_ASYNC`:  
    Defined as:
    ```c
    #define MY_DMA_IOCTL_PROCESS_ASYNC _IOW('M', 7, int)
    ```
    Used by the application to signal the driver for processing.

- **Driver Functions:**
  - **my_dma_ioctl():**  
    Handles the ioctl request, maps the buffer, prints frame content and DMA address, calls `simulate_dma_transfer()`, and signals the application.
  - **simulate_dma_transfer():**  
    Simulates DMA transfer programming (with a delay) and prints transfer details.
  - **fasync callbacks (`my_dma_fasync()`):**  
    Manage asynchronous notifications.

- **User Application:**
  - Writes frame strings ("frame1", "frame2", …) into the mapped DMA buffer.
  - Uses `ioctl()` with `MY_DMA_IOCTL_PROCESS_ASYNC` to trigger driver processing.
  - Registers for asynchronous notifications and waits for SIGIO before writing the next frame.

---

## Building and Running

### Kernel Driver

1. **Build the Module:**  
   Use your kernel build system to compile the driver source (e.g., `drv_async.c`) into a kernel module (e.g., `drv_async.ko`).

2. **Load the Module:**  
   ```bash
   sudo insmod drv_async.ko

