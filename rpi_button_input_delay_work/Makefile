# Makefile for Raspberry Pi GPIO button input delayed_work driver
#
# Files:
#
#   rpi_button_input_delay_work.c
#   rpi-button-delay-work-overlay.dts
#
# Build output:
#
#   rpi_button_input_delay_work.ko
#   rpi-button-delay-work.dtbo
#
# Usage:
#
#   make
#
# Clean:
#
#   make clean

ifneq ($(KERNELRELEASE),)

# This part is used by the Linux kernel build system.
obj-m := rpi_button_input_delay_work.o

else

# This part is used when you type "make" in this directory.

KDIR ?= /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

DTC ?= dtc

OVERLAY_SRC  := rpi-button-delay-work-overlay.dts
OVERLAY_DTBO := rpi-button-delay-work.dtbo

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