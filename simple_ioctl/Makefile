# This Makefile is responsible for two things:
#
# 1. Build the Linux kernel module.
# 2. Build the user-space ioctl test application.
#
# Kernel module:
#
#      simple_ioctl_drv.c -> simple_ioctl_drv.ko
#
# User-space application:
#
#      test_ioctl_app.c -> test_ioctl_app

# obj-m is a variable used by the Linux kernel build system.
#
# simple_ioctl_drv.o means:
#
#      Compile simple_ioctl_drv.c into simple_ioctl_drv.o
#      Then link it into simple_ioctl_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_ioctl_drv.o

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
KDIR := /lib/modules/$(shell uname -r)/build

# PWD is the current directory where this Makefile is located.
#
# The kernel build system needs to know where the external module
# source code is located.
PWD := $(shell pwd)

# APP is the output file name of the user-space test application.
#
# After building, the executable file will be:
#
#      test_ioctl_app
APP := test_ioctl_app

# CC is the C compiler used to build the user-space application.
#
# On Raspberry Pi OS, this is usually gcc.
CC := gcc

# CFLAGS are compiler options for the user-space application.
#
# -Wall
#      Enable common compiler warnings.
#
# -Wextra
#      Enable extra compiler warnings.
#
# -g
#      Generate debug symbols.
#      This is useful if you want to debug the application with gdb later.
CFLAGS := -Wall -Wextra -g

# all is the default target.
#
# When you simply run:
#
#      make
#
# make will build both:
#
#      1. The kernel module
#      2. The user-space ioctl test application
all: module app

# The module target is used to build the kernel module.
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
#      Build only the external module, not the whole kernel.
module:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

# The app target is used to build the user-space ioctl test application.
#
# $(CC)
#
#      The C compiler, usually gcc.
#
# $(CFLAGS)
#
#      The compiler options.
#
# -o $(APP)
#
#      Specify the output executable file name.
#
# test_ioctl_app.c
#
#      The input source file of the user-space ioctl test application.
app:
	$(CC) $(CFLAGS) -o $(APP) test_ioctl_app.c

# The load target is used to insert the kernel module.
#
# After insmod succeeds, the driver should create:
#
#      /dev/simple_ioctl
load:
	sudo insmod simple_ioctl_drv.ko

# The unload target is used to remove the kernel module.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_ioctl_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_ioctl_drv
unload:
	sudo rmmod simple_ioctl_drv

# The test target is used to run the user-space ioctl test application.
#
# The test application will access:
#
#      /dev/simple_ioctl
#
# Device nodes under /dev may require root permission,
# so this target uses sudo.
test:
	sudo ./$(APP)

# The log target is used to watch kernel log messages in real time.
#
# dmesg -w keeps waiting for new kernel log messages.
#
# Usage:
#
#      make log
#
# This is useful when you want to observe printk(), pr_info(),
# pr_err(), or other kernel log messages printed by the driver.
log:
	sudo dmesg -w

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
# The second command removes the user-space test application.
clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -f $(APP)

# .PHONY tells make that these targets are not real files.
#
# For example, even if there is a file named all, module, or app
# in this directory, make will still treat them as command targets.
.PHONY: all module app load unload test log clean
