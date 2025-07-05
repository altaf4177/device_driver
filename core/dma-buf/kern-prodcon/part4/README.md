# Part 05: File Descriptor Sharing Pipeline

## Overview

This example demonstrates a complete file descriptor sharing pipeline between kernel modules through userspace. It shows how DMA-BUF file descriptors can be passed between different kernel modules via a userspace intermediary.

**What you'll learn:**
- Complete FD sharing workflow
- Exporter and importer coordination
- Userspace as FD intermediary
- Multiple misc device interfaces
- End-to-end buffer validation

**Files:**
- `exporter-fd.c` - Exports buffer and provides FD via misc device
- `importer-fd.c` - Receives FD and validates buffer contents
- `userfd.c` - Userspace application mediating FD transfer
- `hw/` - Hardware abstraction examples (optional)
- `Makefile` - Build configuration

**Prerequisites:** Completion of Parts 01-04

## Context and Scope

The primary purpose of this example is to demonstrate a complete DMA-BUF sharing pipeline:
- **Exporter Role**: Creates a buffer, exports it as `dmabuf_share_exported`, and exposes its file descriptor through a misc device interface.
- **Importer Role**: Accepts a file descriptor from userspace, converts it to a DMA-BUF object, and verifies its contents using kernel CPU access.
- **Userspace Role**: Mediates the transfer of the file descriptor between the exporter and importer, completing the pipeline.

The scope includes:
- **Single Buffer**: A fixed-size (one page) buffer shared via DMA-BUF.
- **CPU Focus**: Emphasizes kernel and userspace CPU access, with no direct DMA operations implemented.
- **Full Pipeline**: Integrates kernel modules and userspace to showcase FD sharing.
- **Extensibility**: Uses `kmalloc` allocation, with potential for DMA support via `GFP_DMA` or scatter-gather enhancements.

This setup mirrors workflows where a kernel driver shares a buffer with another driver or userspace application, validated through a coordinated pipeline.

## Foundational Notes on the DMA-BUF API

The DMA-BUF framework unifies buffer sharing with `struct dma_buf` and its operations (`struct dma_buf_ops`). Key concepts for this pipeline include:

### Core Components
- **`struct dma_buf`**:
  - Represents a shared buffer with metadata (size, private data) and a reference count.
  - Managed with `dma_buf_export`, `dma_buf_get`, and `dma_buf_put`.
- **`struct dma_buf_ops`**:
  - Defines callbacks: `vmap`/`vunmap` for kernel CPU access, `release` for cleanup, and placeholders for DMA (`map_dma_buf`).
  - This set uses `vmap` exclusively for CPU access.

### Key Functions
- **`dma_buf_export`**:
  - Creates the DMA-BUF object in the exporter.
- **`dma_buf_fd`**:
  - Converts a DMA-BUF to a file descriptor for userspace sharing.
- **`dma_buf_get`**:
  - Converts a file descriptor back to a DMA-BUF object in the importer.
- **`dma_buf_vmap` and `dma_buf_vunmap`**:
  - Maps/unmaps the buffer for kernel CPU access using `struct iosys_map`.

### Modern API (6.8.x)
- **`struct iosys_map`**: Provides virtual mapping abstraction, replacing deprecated `kmap` APIs.
- **Namespace**: Uses `MODULE_IMPORT_NS(DMA_BUF)` for out-of-tree compatibility.

### Resource Management
- **Reference Counting**: The exporter holds an initial reference, userspace holds a reference via the FD, and the importer adds a temporary reference during validation.
- **Debugfs Pinning**: With `CONFIG_DMA_SHARED_BUFFER_DEBUG`, debugfs may retain a reference, requiring `rmmod -f`.

## Workflow Details

The pipeline demonstrates FD sharing across kernel and userspace components:

1. **Exporter Initialization**:
   - The `exporter-share` module allocates a page-sized buffer with `kmalloc`, writes "hello world!" into it, and exports it as a DMA-BUF named `dmabuf_share_exported`.
   - Registers a misc device (`/dev/exporter-share`) to provide the FD via an `ioctl` command (`EXPORTER_SHARE_GET_DMABUF_FD`).

2. **Importer Initialization**:
   - The `importer-share` module registers a misc device (`/dev/importer-share`) to receive an FD via an `ioctl` command (`IMPORTER_SHARE_SET_DMABUF_FD`).

3. **Userspace FD Retrieval**:
   - The `test-share` application opens `/dev/exporter-share` in read-only mode.
   - Calls `ioctl` with `EXPORTER_SHARE_GET_DMABUF_FD` to retrieve the DMA-BUF file descriptor.

4. **Userspace FD Sharing**:
   - `test-share` opens `/dev/importer-share` in read-only mode.
   - Passes the retrieved FD to the importer via `ioctl` with `IMPORTER_SHARE_SET_DMABUF_FD`.

5. **Importer Validation**:
   - The importer receives the FD, converts it to a `struct dma_buf` using `dma_buf_get`.
   - Maps the buffer with `dma_buf_vmap`, reads its contents ("hello world!"), and logs it for verification.
   - Releases the temporary reference with `dma_buf_put`.

6. **Cleanup**:
   - `test-share` closes all file descriptors.
   - The kernel modules can be unloaded, with the exporter dropping its reference (`dma_buf_put`), potentially triggering `release` if no other references remain.

This workflow validates the FD sharing mechanism, ensuring the buffer’s contents are accessible across the pipeline.

## Example-Specific Details

### Exporter (`exporter-share.c`)
- **Functionality**: Allocates a buffer, exports it as `dmabuf_share_exported`, and provides its FD via `/dev/exporter-share`.
- **Key Implementation**:
  - `exporter_alloc_page`: Creates and exports the buffer.
  - `exporter_ioctl`: Delivers the FD to userspace.

### Importer (`importer-share.c`)
- **Functionality**: Receives an FD via `/dev/importer-share`, converts it to a DMA-BUF, and tests CPU access.
- **Key Implementation**:
  - `importer_ioctl`: Imports the FD and calls `importer_test`.
  - `importer_test`: Validates buffer contents with `vmap`.

### Userspace App (`test-share.c`)
- **Functionality**: Retrieves the FD from the exporter and passes it to the importer.
- **Key Implementation**:
  - Uses `ioctl` calls to mediate FD transfer between devices.

## Important Notes

1. **Symbol Naming**: Uses `dmabuf_share_exported` to avoid conflicts with other sets.
2. **CPU Focus**: Prioritizes CPU access; DMA support is unimplemented but extensible with `GFP_DMA` or scatter-gather.
3. **Misc Devices**: `/dev/exporter-share` and `/dev/importer-share` enable FD sharing.
4. **Reference Counting**: Debugfs may pin the exporter module, requiring `rmmod -f`.
5. **Kernel Version**: Tailored for 6.8.x with modern APIs (`iosys_map`, `vmap`).

## Build and Test

### Building
```bash
# Navigate to the directory
cd set1/05-file-descriptor-sharing

# Build all modules
make

# Verify the build
ls *.ko
```

### Testing

1. **Load the exporter module:**
```bash
sudo insmod exporter-fd.ko
```

2. **Load the importer module:**
```bash
sudo insmod importer-fd.ko
```

3. **Run the userspace app:**
```bash
./userfd
```

4. **Check kernel messages:**
```bash
dmesg | tail -20
```

5. **Unload modules:**
```bash
sudo rmmod importer-fd
sudo rmmod exporter-fd
```

### Expected Output

Kernel messages:
```
[  123.456] Exporter initialized, exporting fd
[  123.457] Importer received fd, validating buffer
[  123.458] Buffer content: hello world!
```

Userspace test output:
```
Successfully retrieved FD from /dev/exporter-share
Successfully passed FD to /dev/importer-share
Buffer validation successful!
```

## Key Learning Points

1. **Complete Pipeline**: Illustrates end-to-end workflow from export to validation
2. **Userspace Intermediary**: Demonstrates userspace role in FD mediation
3. **Misc Device Interfaces**: Critical for modular kernel-user communication
4. **Buffer Validation**: Ensures integrity throughout the sharing pipeline
5. **Reference Management**: Proper cleanup ensures no leaks

## Next Steps

After completing this example, proceed to:
- **Part 06**: Array-based management for multiple buffers
- Learn about managing multiple DMA-BUFs within a single framework

## Troubleshooting

- **Import/Export failures**: Ensure correct order of module loading
- **Permission Issues**: Run userspace app as sudo if needed
- **Reference Counting Issues**: Might need `rmmod -f` if debugfs is enabled

## Potential Extensions

- Add DMA support via `map_dma_buf` with scatter-gather tables
- Enable userspace `mmap` for direct buffer access
- Support multiple buffers or dynamic sizing

## License

GPL v2, as specified by `MODULE_LICENSE("GPL v2")`.

## Author

Raghu Bharadwaj (raghu@techveda.org), updated for kernel 6.8.x.
