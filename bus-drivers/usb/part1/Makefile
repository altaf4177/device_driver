# Part 1 USB Driver Examples Makefile
# Builds all three learning progression examples

obj-m += discovery.o
obj-m += sync.o
obj-m += async.o

KERNEL_DIR := /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)

all: 
	$(MAKE) -C $(KERNEL_DIR) M=$(PWD) modules
	@echo ""
	@echo "Part 1 USB examples built successfully:"
	@ls -la *.ko 2>/dev/null || echo "No .ko files found"

clean:
	$(MAKE) -C $(KERNEL_DIR) M=$(PWD) clean

# Individual module operations
load-discovery:
	sudo insmod discovery.ko

unload-discovery:
	sudo rmmod discovery

load-sync:
	sudo insmod sync.ko

unload-sync:
	sudo rmmod sync

load-async:
	sudo insmod async.ko

unload-async:
	sudo rmmod async

# Load all modules
load-all: load-discovery load-sync load-async
	@echo "All Part 1 modules loaded"

# Unload all modules
unload-all:
	-sudo rmmod async 2>/dev/null
	-sudo rmmod sync 2>/dev/null
	-sudo rmmod discovery 2>/dev/null
	@echo "All Part 1 modules unloaded"

# Show kernel messages
dmesg:
	sudo dmesg | tail -20

# Show loaded USB modules
lsmod:
	lsmod | grep -E "(discovery|sync|async)"

# Test sequence - load, show status, unload
test: all
	@echo "Testing Part 1 USB drivers..."
	@echo "==============================="
	$(MAKE) load-discovery
	@sleep 1
	$(MAKE) lsmod
	$(MAKE) unload-discovery
	@echo "Discovery driver test completed"
	@echo ""

info:
	@echo "Part 1 USB Driver Examples"
	@echo "=========================="
	@echo "Available targets:"
	@echo "  all          - Build all modules"
	@echo "  clean        - Clean build files"
	@echo "  load-discovery - Load USB discovery driver"
	@echo "  load-sync    - Load synchronous bulk driver"
	@echo "  load-async   - Load async bulk driver"
	@echo "  load-all     - Load all drivers"
	@echo "  unload-all   - Unload all drivers"
	@echo "  test         - Quick test sequence"
	@echo "  dmesg        - Show recent kernel messages"
	@echo "  lsmod        - Show loaded USB modules"
	@echo ""
	@echo "Examples:"
	@echo "  make all && make test"
	@echo "  make load-discovery && make dmesg"

.PHONY: all clean load-discovery unload-discovery load-sync unload-sync load-async unload-async load-all unload-all dmesg lsmod test info
