obj-m := readnode.o

# Default to current running kernel version
KDIR ?= /lib/modules/$(shell uname -r)/build

# Check for the target platform (can be 'x86', 'qemuarm', 'beaglebone')
TARGET ?= qemuarm
ARCH := x86_64

ifeq ($(TARGET),qemuarm)
    ARCH := arm
    CROSS_COMPILE := arm-linux-
    KDIR := /home/raghub/raghu/buildroot/output/build/linux-6.1.44
endif

ifeq ($(TARGET),beaglebone)
    ARCH := arm
    CROSS_COMPILE := arm-linux-
    KDIR := /home/raghub/raghu/builroot/beagle/build/linux-6.1.74
endif


# Default target
all:
	make ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) -C $(KDIR) M=$(PWD) modules

clean:
	make ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) -C $(KDIR) M=$(PWD) clean

help:
	make ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) -C $(KDIR) M=$(PWD) help
