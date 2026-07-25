# Makefile for Raspberry Pi 5 RGB LED PWM driver
#
# Files:
#
#   rpi_rgb_led_pwm.c
#   rpi-rgb-led-pwm-overlay.dts
#
# Build output:
#
#   rpi_rgb_led_pwm.ko
#   rpi-rgb-led-pwm.dtbo
#
# Usage:
#
#   make
#
# Build only kernel module:
#
#   make modules
#
# Build only Device Tree overlay:
#
#   make dtbo
#
# Clean:
#
#   make clean

ifneq ($(KERNELRELEASE),)

# This part is used by the Linux kernel build system.
obj-m := rpi_rgb_led_pwm.o

else

# This part is used when you type "make" in this directory.

KDIR ?= /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

DTC ?= dtc

OVERLAY_SRC  := rpi-rgb-led-pwm-overlay.dts
OVERLAY_DTBO := rpi-rgb-led-pwm.dtbo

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
