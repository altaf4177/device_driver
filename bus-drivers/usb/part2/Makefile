# Part 2 USB Driver Examples Makefile
# Builds advanced examples for interrupt, HID, and character device interfaces

obj-m += interrupt.o
obj-m += hid.o
obj-m += chardev.o

KERNEL_DIR := /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)

all: 
	$(MAKE) -C $(KERNEL_DIR) M=$(PWD) modules
	@echo ""
	@echo "Part 2 USB examples built successfully:"
	@ls -la *.ko 2>/dev/null || echo "No .ko files found"

clean:
	$(MAKE) -C $(KERNEL_DIR) M=$(PWD) clean

# Individual module operations
load-interrupt:
	sudo insmod interrupt.ko

unload-interrupt:
	sudo rmmod interrupt

load-hid:
	sudo insmod hid.ko

unload-hid:
	sudo rmmod hid

load-chardev:
	sudo insmod chardev.ko

unload-chardev:
	sudo rmmod chardev

# Load all modules
load-all: load-interrupt load-hid load-chardev
	@echo "All Part 2 modules loaded"

# Unload all modules
unload-all:
	-sudo rmmod chardev 2>/dev/null
	-sudo rmmod hid 2>/dev/null
	-sudo rmmod interrupt 2>/dev/null
	@echo "All Part 2 modules unloaded"

# Show kernel messages
dmesg:
	sudo dmesg | tail -20

# Show loaded USB modules
lsmod:
	lsmod | grep -E "(interrupt|hid|chardev)"

# Test sequence - load, show status, unload
test: all
	@echo "Testing Part 2 USB drivers..."
	@echo "==============================="
	$(MAKE) load-interrupt
	@sleep 1
	$(MAKE) lsmod
	$(MAKE) unload-interrupt
	@echo "Interrupt driver test completed"
	@echo ""

info:
	@echo "Part 2 USB Driver Examples"
	@echo "=========================="
	@echo "Available targets:"
	@echo "  all          - Build all modules"
	@echo "  clean        - Clean build files"
	@echo "  load-interrupt - Load interrupt USB driver"
	@echo "  load-hid     - Load HID driver"
	@echo "  load-chardev - Load character device driver"
	@echo "  load-all     - Load all drivers"
	@echo "  unload-all   - Unload all drivers"
	@echo "  test         - Quick test sequence"
	@echo "  dmesg        - Show recent kernel messages"
	@echo "  lsmod        - Show loaded USB modules"
	@echo ""
	@echo "Examples:"
	@echo "  make all && make test"
	@echo "  make load-chardev && make dmesg"

.PHONY: all clean load-interrupt unload-interrupt load-hid unload-hid load-chardev unload-chardev load-all unload-all dmesg lsmod test info

