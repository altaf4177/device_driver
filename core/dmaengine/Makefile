# Makefile for BeagleBone Black DMA Engine Examples
# Author: Raghu Bharadwaj
# Copyright (c) 2024 Techveda. Licensed under MIT.

# Module names
obj-m += sdma_m2m.o
obj-m += pdma_rx.o
obj-m += sg_dma.o
obj-m += 04_cyclic_dma_audio.o

# Kernel source directory - using Buildroot kernel sources
# For BeagleBone Black cross-compilation
KERNEL_SRC ?= /home/raghub/raghu/buildroot/beagle/build/linux-6.1.74

# Cross-compilation settings using Buildroot toolchain
ARCH ?= arm
CROSS_COMPILE ?= /home/raghub/raghu/buildroot/beagle/host/bin/arm-linux-

# Default target
all: modules

# Build kernel modules
modules:
	$(MAKE) -C $(KERNEL_SRC) M=$(PWD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

# Clean build artifacts
clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(PWD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean
	rm -f *.ko *.o *.mod.c *.mod.o *.symvers *.order

# Install modules (copy to BeagleBone Black)
install: modules
	@echo "Copying modules to BeagleBone Black..."
	@if [ -z "$(BBB_IP)" ]; then \
		echo "Usage: make install BBB_IP=192.168.7.2"; \
		echo "Set BBB_IP to your BeagleBone Black IP address"; \
		exit 1; \
	fi
	scp *.ko debian@$(BBB_IP):/home/debian/

.PHONY: all modules clean install 
