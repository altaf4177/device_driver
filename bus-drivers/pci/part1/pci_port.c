/*
 * Copyright (c) 2024 techveda(www.techveda.org)
 * Author: Raghu Bharadwaj
 *
 * This software is licensed under the MIT License.
 * See the accompanying LICENSE file for the full text.
 *
 * ============================================================================
 * 
 * This example demonstrates legacy I/O port access:
 * 1. I/O port privilege management and security
 * 2. BAR scanning for I/O space devices
 * 3. Direct port I/O using inb()/inw() instructions
 * 4. I/O space vs memory space differentiation
 * 5. Legacy device compatibility and modern alternatives
 * 
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/io.h>
#include <pci/pci.h>

/*
 * Legacy I/O Port Access Concepts
 * 
 * I/O port access is a legacy method for communicating with devices
 * that dates back to the original IBM PC architecture.
 * 
 * KEY CONCEPTS:
 * - Separate I/O address space (distinct from memory space)
 * - Special CPU instructions (in/out) required for access
 * - 16-bit address space (65536 ports)
 * - Direct CPU privilege control via IOPL
 * 
 * PRIVILEGE REQUIREMENTS:
 * - Requires IOPL level 3 (ring 0 equivalent)
 * - Only root can grant I/O port access
 * - iopl() system call sets I/O privilege level
 * 
 * MODERN CONTEXT:
 * - Most modern devices use MMIO instead
 * - I/O ports still used for some legacy devices
 * - x86-specific feature (not available on all architectures)
 * - Performance generally inferior to MMIO
 */

int main()
{
    struct pci_access *pacc;
    struct pci_dev *dev;
    uint32_t bar0_addr, bar0_size;
    uint16_t port_base;

    printf("Simple Port I/O Example\n");
    printf("=======================\n");

    /*
     * Standard libpci initialization
     * 
     * Initialize the PCI library to scan for devices with I/O BARs.
     */
    pacc = pci_alloc();
    pci_init(pacc);
    pci_scan_bus(pacc);

    /*
     * Search all devices and BARs for I/O space
     * 
     * Unlike MMIO devices which are common, devices with I/O BARs are
     * becoming rare in modern systems. We need to search comprehensively.
     */
    for (dev = pacc->devices; dev; dev = dev->next) {
        /*
         * Request BAR information for this device
         */
        pci_fill_info(dev, PCI_FILL_BASES);
        
        /*
         * Check all 6 possible BARs for I/O space
         * 
         * Unlike the MMIO example which only checked BAR0, we search
         * all BARs because I/O BARs can appear at any position.
         */
        int found_io_bar = 0;
        for (int bar_num = 0; bar_num < 6; bar_num++) {
            uint32_t bar_val = pci_read_long(dev, PCI_BASE_ADDRESS_0 + 4 * bar_num);
            
            /*
             * Check for I/O space using the space type bit
             * 
             * The space bit (bit 0) determines address space type:
             * - 1: I/O space (what we're looking for)
             * - 0: Memory space (MMIO)
             * 
             * PCI_BASE_ADDRESS_SPACE_IO tests for bit 0 = 1.
             */
            if (bar_val != 0 && (bar_val & PCI_BASE_ADDRESS_SPACE_IO)) {
                printf("Found device with I/O ports: %04x:%02x:%02x.%d (BAR%d)\n", 
                       dev->domain, dev->bus, dev->dev, dev->func, bar_num);
                
                /*
                 * Extract the I/O port base address
                 * 
                 * For I/O BARs, apply the I/O address mask to remove
                 * the control bits and get the port address.
                 */
                bar0_addr = bar_val & PCI_BASE_ADDRESS_IO_MASK;
                found_io_bar = 1;
                break;
            }
        }
        
        if (found_io_bar) break;
    }

    /*
     * Validate that we found a device with I/O ports
     * 
     * I/O port devices are rare in modern systems, so this search
     * might fail on many machines.
     */
    if (!dev) {
        printf("No device with I/O BAR found\n");
        pci_cleanup(pacc);
        return 1;
    }

    /*
     * Step 3: Get I/O port address and calculate size
     * 
     * Extract the base port address and determine the size of
     * the I/O port range using the standard BAR probing technique.
     */
    
    /*
     * Re-read BAR0 to get the I/O port base address
     * 
     * Apply the I/O address mask to remove control bits.
     */
    bar0_addr = pci_read_long(dev, PCI_BASE_ADDRESS_0) & PCI_BASE_ADDRESS_IO_MASK;
    
    /*
     * Calculate I/O BAR size using standard probing
     * 
     * Same technique as memory BARs, but with I/O-specific masks:
     * 1. Write all 1s to determine implemented bits
     * 2. Read back to get address mask
     * 3. Restore original value with I/O space bit set
     * 4. Calculate size (limited to 16-bit address space)
     */
    pci_write_long(dev, PCI_BASE_ADDRESS_0, 0xFFFFFFFF);
    uint32_t bar_mask = pci_read_long(dev, PCI_BASE_ADDRESS_0) & PCI_BASE_ADDRESS_IO_MASK;
    pci_write_long(dev, PCI_BASE_ADDRESS_0, bar0_addr | PCI_BASE_ADDRESS_SPACE_IO);
    bar0_size = (~bar_mask + 1) & 0xFFFF;

    /*
     * Convert to 16-bit port address
     * 
     * I/O ports use 16-bit addressing, so cast to uint16_t.
     */
    port_base = (uint16_t)bar0_addr;
    printf("I/O Port: Base=0x%04x, Size=%u bytes\n", port_base, bar0_size);

    /*
     * Step 4: Get I/O port access permissions
     * 
     * iopl() sets the I/O Privilege Level for the current process.
     * Level 3 grants access to all I/O ports (equivalent to kernel mode).
     * 
     * SECURITY NOTE: This grants broad I/O access that could potentially
     * damage the system. Production code should use more specific mechanisms.
     * 
     * ALTERNATIVE: ioperm() can grant access to specific port ranges
     * instead of all ports, but iopl() is simpler for demonstration.
     */
    if (iopl(3) != 0) {
        perror("Cannot get I/O port permissions (need root)");
        pci_cleanup(pacc);
        return 1;
    }

    /*
     * Step 5: Read from I/O ports using x86 I/O instructions
     * 
     * inb() and inw() are x86-specific functions that generate
     * IN instructions to read from I/O ports.
     */
    printf("\nReading from I/O ports:\n");
    
    /*
     * Read individual bytes from consecutive ports
     * 
     * inb() reads a single byte (8 bits) from an I/O port.
     * Each port address accesses one byte of device registers.
     * 
     * WARNING: Reading from device ports may have side effects
     * depending on the device (state changes, FIFO reads, etc.).
     */
    uint8_t byte0 = inb(port_base + 0);
    uint8_t byte1 = inb(port_base + 1);
    uint8_t byte2 = inb(port_base + 2);
    uint8_t byte3 = inb(port_base + 3);
    
    /*
     * Display the read values with port addresses
     */
    printf("Port 0x%04x: 0x%02x\n", port_base + 0, byte0);
    printf("Port 0x%04x: 0x%02x\n", port_base + 1, byte1);
    printf("Port 0x%04x: 0x%02x\n", port_base + 2, byte2);
    printf("Port 0x%04x: 0x%02x\n", port_base + 3, byte3);

    /*
     * Demonstrate 16-bit port access if space allows
     * 
     * inw() reads a 16-bit word from an I/O port.
     * This is more efficient than reading two separate bytes.
     */
    if (bar0_size >= 2) {
        uint16_t word = inw(port_base);
        printf("Port 0x%04x (16-bit): 0x%04x\n", port_base, word);
    }

    /*
     * Step 6: Cleanup
     * 
     * Clean up libpci resources. Note that we don't explicitly
     * revoke I/O permissions - they're automatically removed when
     * the process exits.
     */
    pci_cleanup(pacc);

    printf("\nPort I/O read complete!\n");
    return 0;
}
