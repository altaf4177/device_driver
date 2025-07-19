/*
 * Copyright (c) 2024 techveda(www.techveda.org)
 * Author: Raghu Bharadwaj
 *
 * This software is licensed under the MIT License.
 * See the accompanying LICENSE file for the full text.
 *
 * ============================================================================
 * This example demonstrates PCI Base Address Register (BAR) analysis:
 * 1. Standard BAR probing technique for size determination
 * 2. Memory vs I/O space differentiation and decoding
 * 3. Device classification (bridges vs endpoints)
 * 4. BAR type analysis (32-bit, 64-bit, prefetchable)
 * 5. Human-readable size formatting and display
 * ============================================================================
 */

#include <stdio.h>    /* For printf() and other I/O functions */
#include <pci/pci.h>  /* Main libpci header - contains PCI definitions */

/*
 * PCI Base Address Register (BAR) Concepts
 * 
 * BARs are configuration registers that define the memory and I/O address
 * spaces used by PCI devices. Each device can have up to 6 BARs (BAR0-BAR5)
 * that map to different device resources:
 * 
 * BAR TYPES:
 * - Memory BARs: Map device registers/memory to system memory space
 * - I/O BARs: Map device registers to I/O port space (legacy)
 * 
 * BAR STRUCTURE (32-bit):
 * - Bit 0: Space type (0=memory, 1=I/O)
 * - Bits 2:1: Memory type (00=32-bit, 10=64-bit, 01=reserved)
 * - Bit 3: Prefetchable flag (memory BARs only)
 * - Bits 31:4: Base address (memory) or Bits 31:2 (I/O)
 * 
 * SIZE PROBING TECHNIQUE:
 * 1. Save original BAR value
 * 2. Write all 1s (0xFFFFFFFF) to BAR
 * 3. Read back to get address mask
 * 4. Restore original value
 * 5. Calculate size: size = ~mask + 1
 */

/* Function prototype - handles non-bridge devices */
void handle_device(struct pci_dev *dev);

/*
 * Function to analyze BARs for endpoint devices
 * 
 * This function demonstrates the standard PCI BAR probing technique
 * used to determine BAR size and type. The technique works by:
 * 1. Reading and saving the original BAR value
 * 2. Writing all 1s to the BAR register
 * 3. Reading back the result to get the address mask
 * 4. Restoring the original BAR value
 * 5. Calculating size using: size = ~mask + 1
 * 
 * This method works because PCI devices implement only the significant
 * address bits in BARs, leaving the rest as read-only zeros.
 */
void handle_device(struct pci_dev *dev) {
    unsigned int i;
    uint32_t bar, bar_mask;

    /*
     * Iterate through all 6 possible BARs
     * 
     * PCI devices can have up to 6 BARs located at configuration
     * space offsets 0x10, 0x14, 0x18, 0x1C, 0x20, 0x24.
     * Each BAR is 32 bits wide (4 bytes).
     */
    for (i = 0; i < 6; i++) {
        /* Read BAR register using calculated offset */
        bar = pci_read_long(dev, PCI_BASE_ADDRESS_0 + 4 * i);

        /* Skip unused BARs (value 0 indicates not implemented) */
        if (bar == 0) continue;

        /*
         * Decode BAR type using the space type bit
         * 
         * Bit 0 of the BAR determines the address space type:
         * - 0: Memory space (MMIO - Memory-Mapped I/O)
         * - 1: I/O space (Port I/O - legacy addressing)
         */
        if (bar & PCI_BASE_ADDRESS_SPACE) { /* Bit 0 = 1: I/O space */
            
            /*
             * I/O Space BAR Processing
             * 
             * I/O BARs use the lower 16 bits for addressing (64KB max).
             * The address mask excludes the space type bit and reserved bits.
             */
            printf("BAR%d: I/O space at 0x%08lx\n", i, 
                   (unsigned long)(bar & PCI_BASE_ADDRESS_IO_MASK));

            /*
             * Standard BAR size probing technique
             * 
             * This is the standard method for determining BAR size:
             * 1. Write all 1s to temporarily overwrite the BAR
             * 2. Read back to see which bits are implemented
             * 3. Restore the original value to avoid breaking the device
             * 4. Calculate size from the address mask
             */
            pci_write_long(dev, PCI_BASE_ADDRESS_0 + 4 * i, 0xFFFFFFFF);
            bar_mask = pci_read_long(dev, PCI_BASE_ADDRESS_0 + 4 * i) & PCI_BASE_ADDRESS_IO_MASK;
            pci_write_long(dev, PCI_BASE_ADDRESS_0 + 4 * i, bar); /* Restore original */

            /*
             * Calculate BAR size using two's complement
             * 
             * The size calculation works because:
             * - mask contains 1s for implemented address bits
             * - ~mask inverts to get the size-1 value
             * - Adding 1 gives the actual size
             */
            uint32_t size = (~bar_mask + 1) & PCI_BASE_ADDRESS_IO_MASK;
            
            /*
             * Display size in human-readable format
             * 
             * Convert raw byte count to appropriate units (MB, KB, bytes)
             * for easier reading and understanding.
             */
            if (size >= 1024 * 1024) {
                printf("BAR%d I/O size: 0x%08x (%u MB)\n", i, size, size / (1024 * 1024));
            } else if (size >= 1024) {
                printf("BAR%d I/O size: 0x%08x (%u KB)\n", i, size, size / 1024);
            } else {
                printf("BAR%d I/O size: 0x%08x (%u bytes)\n", i, size, size);
            }
            
        } else { /* Bit 0 = 0: Memory space */
            
            /*
             * Memory Space BAR Processing
             * 
             * Memory BARs map device resources into the system's memory
             * address space, allowing access via normal memory operations.
             * This is the preferred method for modern devices.
             */
            printf("BAR%d: Memory space at 0x%08lx, ", i, 
                   (unsigned long)(bar & PCI_BASE_ADDRESS_MEM_MASK));

            /*
             * Decode memory addressing type using bits 2:1
             * 
             * PCI supports different memory addressing modes:
             * - 32-bit: Standard 32-bit addressing (4GB address space)
             * - 64-bit: Extended addressing for >4GB systems
             * - Below 1MB: Legacy mode for old software compatibility
             */
            switch (bar & PCI_BASE_ADDRESS_MEM_TYPE_MASK) {
                case PCI_BASE_ADDRESS_MEM_TYPE_32:
                    printf("32-bit address");
                    break;
                case PCI_BASE_ADDRESS_MEM_TYPE_1M:
                    printf("Below 1MB");
                    break;
                case PCI_BASE_ADDRESS_MEM_TYPE_64:
                    printf("64-bit address");
                    break;
                default:
                    printf("Unknown type");
                    break;
            }

            /*
             * Check prefetchable flag (bit 3)
             * 
             * Prefetchable memory regions can be safely cached and prefetched
             * by the CPU and system bridges. This is typically used for:
             * - Frame buffers and video memory
             * - Large data buffers
             * - Read-only device memory
             * 
             * Non-prefetchable regions contain control registers that may
             * have side effects when read, so they cannot be cached.
             */
            if (bar & PCI_BASE_ADDRESS_MEM_PREFETCH) {
                printf(", prefetchable\n");
            } else {
                printf(", non-prefetchable\n");
            }

            /*
             * Apply the same size probing technique for memory BARs
             * 
             * The process is identical to I/O BARs, but we use the
             * memory address mask instead of the I/O address mask.
             */
            pci_write_long(dev, PCI_BASE_ADDRESS_0 + 4 * i, 0xFFFFFFFF);
            bar_mask = pci_read_long(dev, PCI_BASE_ADDRESS_0 + 4 * i) & PCI_BASE_ADDRESS_MEM_MASK;
            pci_write_long(dev, PCI_BASE_ADDRESS_0 + 4 * i, bar);

            uint32_t size = (~bar_mask + 1);
            
            /* Display size in human-readable format */
            if (size >= 1024 * 1024) {
                printf("BAR%d size: 0x%08x (%u MB)\n", i, size, size / (1024 * 1024));
            } else if (size >= 1024) {
                printf("BAR%d size: 0x%08x (%u KB)\n", i, size, size / 1024);
            } else {
                printf("BAR%d size: 0x%08x (%u bytes)\n", i, size, size);
            }
        }
    }
}

int main(void) {
    struct pci_access *pacc;
    struct pci_dev *dev;

    /*
     * Standard libpci initialization sequence
     * 
     * Same three-step initialization pattern used in all libpci programs.
     */
    pacc = pci_alloc();
    pci_init(pacc);
    pci_scan_bus(pacc);

    /*
     * Iterate through all discovered devices
     * 
     * For each device, we'll analyze its BARs to understand
     * how it maps into the system's address spaces.
     */
    for (dev = pacc->devices; dev; dev = dev->next) {
        /*
         * Request comprehensive device information
         * 
         * We need:
         * - PCI_FILL_IDENT: Vendor/device IDs for identification
         * - PCI_FILL_BASES: BAR values for address analysis
         * - PCI_FILL_CLASS: Device class for bridge detection
         */
        pci_fill_info(dev, PCI_FILL_IDENT | PCI_FILL_BASES | PCI_FILL_CLASS);

        /*
         * Display device identification
         * 
         * Show the standard PCI address and device name for context.
         */
        printf("PCI Device: %04x:%02x:%02x.%d\n",
               dev->domain, dev->bus, dev->dev, dev->func);
        printf("Device: %s\n", pci_lookup_name(pacc, (char[1024]){}, sizeof(pacc), 
                                             PCI_LOOKUP_DEVICE, dev->vendor_id, dev->device_id));

        /*
         * Differentiate bridges from endpoint devices
         * 
         * PCI bridges (class 0x06xx) have different BAR usage:
         * - BAR0-1: Bridge control registers
         * - No standard device BARs
         * 
         * Endpoint devices (all other classes) use BARs for:
         * - Device registers and control
         * - Memory buffers
         * - I/O port ranges
         */
        if ((dev->device_class & 0xFF00) == 0x0600) {
            printf("Device is a bridge\n");
        } else {
            handle_device(dev);
        }

        printf("\n\n");
    }

    /*
     * Cleanup libpci resources
     */
    pci_cleanup(pacc);
    return 0;
}

