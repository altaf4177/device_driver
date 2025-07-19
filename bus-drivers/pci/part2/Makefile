# Simple Makefile for PCI Driver Examples

KERNEL_SRC ?= /lib/modules/$(shell uname -r)/build

obj-m += pci_basic.o
obj-m += pci_mmio.o
obj-m += pci_irq.o
obj-m += pci_dma.o
obj-m += pci_ethernet.o
obj-m += pci_msi.o
obj-m += pci_msix.o

all:
	$(MAKE) -C $(KERNEL_SRC) M=$(PWD) modules

clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(PWD) clean

install: all
	@for module in $(patsubst %.o,%,$(obj-m)); do \
		sudo insmod $$module.ko; \
	done

uninstall:
	@for module in $(patsubst %.o,%,$(obj-m)); do \
		sudo rmmod $$module 2>/dev/null || true; \
	done

.PHONY: all clean install uninstall