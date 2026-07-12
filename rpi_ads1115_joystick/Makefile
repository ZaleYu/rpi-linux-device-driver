# Makefile for Raspberry Pi ADS1115 Joystick driver
#
# Files:
#
#   rpi_ads1115_joystick.c
#   rpi-ads1115-joystick-overlay.dts
#
# Build output:
#
#   rpi_ads1115_joystick.ko
#   rpi-ads1115-joystick.dtbo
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
obj-m := rpi_ads1115_joystick.o

else

# This part is used when you type "make" in this directory.

KDIR ?= /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

DTC ?= dtc

OVERLAY_SRC  := rpi-ads1115-joystick-overlay.dts
OVERLAY_DTBO := rpi-ads1115-joystick.dtbo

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