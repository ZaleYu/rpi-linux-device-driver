# Makefile for Raspberry Pi RGB LED driver
#
# This Makefile builds two outputs:
#
# 1. Linux kernel module:
#
#      rpi_rgb_led.ko
#
# 2. Device Tree overlay:
#
#      rpi-rgb-led.dtbo
#
# ------------------------------------------------------------
#
# Why do we need both files?
#
# rpi_rgb_led.ko:
#
#      This is the Linux kernel driver module.
#      It contains the driver code written in rpi_rgb_led.c.
#
# rpi-rgb-led.dtbo:
#
#      This is the compiled Device Tree overlay.
#      It describes the Raspberry Pi GPIO pins used by the RGB LED.
#
# The driver needs the Device Tree overlay because the overlay tells
# the kernel:
#
#      Which GPIO pins are connected to the RGB LED
#      Which compatible string should be used to bind the driver
#
# ------------------------------------------------------------
#
# Usage:
#
#      make
#
# This builds both:
#
#      rpi_rgb_led.ko
#      rpi-rgb-led.dtbo
#
# Clean:
#
#      make clean
#
# This removes kernel module build output files and the generated dtbo file.

ifneq ($(KERNELRELEASE),)

# This part is used by the Linux kernel build system.
#
# When the kernel build system enters this directory, KERNELRELEASE
# is defined.
#
# obj-m tells the kernel build system which object file should be built
# as a loadable kernel module.
#
# rpi_rgb_led.o means:
#
#      Compile rpi_rgb_led.c into rpi_rgb_led.o
#      Then link it into rpi_rgb_led.ko
#
# The final .ko file is the kernel module that can be loaded by:
#
#      sudo insmod rpi_rgb_led.ko
obj-m := rpi_rgb_led.o

else

# This part is used when you type "make" directly in this directory.
#
# At this stage, KERNELRELEASE is not defined yet.
#
# Therefore, this Makefile manually calls the Linux kernel build system
# by using:
#
#      make -C $(KDIR) M=$(PWD) modules

# KDIR points to the build directory of the currently running kernel.
#
# uname -r returns the current kernel version.
#
# For example, on Raspberry Pi OS, it may be:
#
#      /lib/modules/6.18.34+rpt-rpi-2712/build
#
# This directory contains the kernel build files needed to build
# external kernel modules.
#
# The ?= operator means:
#
#      Use this value only if KDIR has not already been set.
#
# This allows advanced users to override KDIR from the command line:
#
#      make KDIR=/path/to/kernel/build
KDIR ?= /lib/modules/$(shell uname -r)/build

# PWD is the current directory where this Makefile is located.
#
# The kernel build system needs to know where the external module
# source code is located.
PWD  := $(shell pwd)

# DTC is the Device Tree Compiler.
#
# It is used to compile:
#
#      .dts  ->  .dtbo
#
# The ?= operator allows users to override it if needed:
#
#      make DTC=/path/to/dtc
DTC ?= dtc

# OVERLAY_SRC is the Device Tree overlay source file.
#
# This file is written in DTS syntax.
#
# It describes the RGB LED hardware connection.
OVERLAY_SRC  := rpi-rgb-led-overlay.dts

# OVERLAY_DTBO is the compiled Device Tree overlay output file.
#
# This is the file that Raspberry Pi firmware/kernel can load
# as a Device Tree overlay.
OVERLAY_DTBO := rpi-rgb-led.dtbo

# .PHONY tells make that these targets are not real files.
#
# For example, even if there is a file named all, modules, dtbo, or clean,
# make will still treat them as command targets.
.PHONY: all modules dtbo clean

# all is the default target.
#
# When you simply run:
#
#      make
#
# make will build both:
#
#      1. Kernel module
#      2. Device Tree overlay
all: modules dtbo

# The modules target builds the Linux kernel module.
#
# $(MAKE) -C $(KDIR)
#
#      Run make inside the kernel build directory.
#
# M=$(PWD)
#
#      Tell the kernel build system:
#      The external module source code is in the current directory.
#
# modules
#
#      Tell the kernel build system:
#      Build only external modules, not the whole kernel.
modules:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

# The dtbo target builds the Device Tree overlay.
#
# It depends on:
#
#      $(OVERLAY_DTBO)
#
# Therefore, make will check whether rpi-rgb-led.dtbo needs to be rebuilt.
dtbo: $(OVERLAY_DTBO)

# This rule describes how to build the .dtbo file from the .dts file.
#
# Target:
#
#      $(OVERLAY_DTBO)
#      rpi-rgb-led.dtbo
#
# Dependency:
#
#      $(OVERLAY_SRC)
#      rpi-rgb-led-overlay.dts
#
# Command:
#
#      dtc -@ -I dts -O dtb -o output input
#
# DTC option explanation:
#
# -@
#      Generate symbol information.
#      This is important for Device Tree overlays.
#
# -I dts
#      Input format is DTS source.
#
# -O dtb
#      Output format is DTB binary.
#
# -o $@
#      Output file.
#      $@ means the target file name, here rpi-rgb-led.dtbo.
#
# $<
#      The first dependency file name, here rpi-rgb-led-overlay.dts.
$(OVERLAY_DTBO): $(OVERLAY_SRC)
	$(DTC) -@ -I dts -O dtb -o $@ $<

# The clean target removes build output files.
#
# The first command asks the kernel build system to clean
# kernel module related files, such as:
#
#      .o
#      .ko
#      .mod
#      .mod.c
#      Module.symvers
#      modules.order
#
# The second command removes the generated Device Tree overlay:
#
#      rpi-rgb-led.dtbo
clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -f $(OVERLAY_DTBO)

endif
