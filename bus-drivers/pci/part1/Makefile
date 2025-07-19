# Simple Makefile for PCI userspace examples

CC = gcc
CFLAGS = -Wall -std=c99 -O2
LDFLAGS = -lpci

# Source files
SOURCES = pci_devices.c pci_config.c pci_bar.c pci_irq.c pci_mmio.c pci_port.c
TARGETS = $(SOURCES:.c=)

all: $(TARGETS)

# Generic rule for building targets
%: %.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f $(TARGETS) *.o

install: all
	install -m 755 $(TARGETS) /usr/local/bin/

help:
	@echo "Usage:"
	@echo "  make        - Build all examples"
	@echo "  make clean  - Remove binaries"
	@echo "  make install- Install to /usr/local/bin"
	@echo ""
	@echo "Prerequisites: sudo apt install libpci-dev"

.PHONY: all clean install help