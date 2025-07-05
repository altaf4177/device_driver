# kbuild part of makefile
ifneq ($(KERNELRELEASE),)
obj-m := exporter-mmap.o
EXTRA_CFLAGS += -DDEBUG
else

KDIR ?= /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)

# Default target builds both kernel module and userspace test
all: modules userspace

# Build kernel module
modules:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

# Build userspace test application
userspace: mmap_test

mmap_test: mmap_test.c
	gcc -o mmap_test mmap_test.c

# Legacy target for compatibility
build: modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -f mmap_test

.PHONY: all modules userspace build clean

endif
