# Makefile for Raspberry Pi Button + RGB LED cycle driver
#
# Files:
#
#   rpi_btn_rgb_cycle.c
#   rpi-btn-rgb-cycle-overlay.dts
#
# Build output:
#
#   rpi_btn_rgb_cycle.ko
#   rpi-btn-rgb-cycle.dtbo
#
# Usage:
#
#   make
#
# Clean:
#
#   make clean

ifneq ($(KERNELRELEASE),)

# This part is used by Linux kernel build system.
obj-m := rpi_btn_rgb_cycle.o

else

# This part is used when you type "make" in this directory.

KDIR ?= /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

DTC ?= dtc

OVERLAY_SRC  := rpi-btn-rgb-cycle-overlay.dts
OVERLAY_DTBO := rpi-btn-rgb-cycle.dtbo

.PHONY: all modules dtbo clean

all: modules dtbo

modules:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

dtbo: $(OVERLAY_DTBO)

$(OVERLAY_DTBO): $(OVERLAY_SRC)
	$(DTC) -@ -I dts -O dtb -o $@ $<

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -f $(OVERLAY_DTBO)

endif