# This Makefile is used to build simple_misc_rw_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_misc_rw_drv.o means:
#
#      Compile simple_misc_rw_drv.c into simple_misc_rw_drv.o
#      Then link it into simple_misc_rw_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_misc_rw_drv.o

# KDIR points to the build directory of the currently running kernel.
#
# uname -r returns the current kernel version.
#
# For example, on your Raspberry Pi 5, it may be:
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

# all is the default target.
#
# When you simply run:
#
#      make
#
# make will execute this target.
all: module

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

# The load target is used to insert the kernel module.
#
# After insmod succeeds, the misc driver should create:
#
#      /dev/simple_misc_rw
#
# Unlike a traditional char driver example, a misc device does not require
# the driver to manually allocate a major number with alloc_chrdev_region().
#
# The misc framework handles that part for us.
load:
	sudo insmod simple_misc_rw_drv.ko

# The unload target is used to remove the kernel module.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_misc_rw_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_misc_rw_drv
unload:
	sudo rmmod simple_misc_rw_drv

# The test target is used to run a basic read/write test.
#
# Test flow:
#
# 1. Write one message to /dev/simple_misc_rw.
# 2. Read the message back from /dev/simple_misc_rw.
# 3. Write another message.
# 4. Read the new message back again.
#
# In this driver, miscdevice.mode is set to 0666.
#
# This usually means normal users can read from and write to
# /dev/simple_misc_rw without sudo.
#
# If your system still has permission restrictions, you can add sudo
# to the cat or tee commands manually.
test:
	@echo "===== write data to misc device ====="
	echo "hello misc device" > /dev/simple_misc_rw
	@echo "===== read data from misc device ====="
	cat /dev/simple_misc_rw
	@echo "===== write another data ====="
	echo "second message" > /dev/simple_misc_rw
	@echo "===== read again ====="
	cat /dev/simple_misc_rw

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
# The kernel build system will remove files such as:
#
#      .o
#      .ko
#      .mod
#      .mod.c
#      Module.symvers
#      modules.order
#
# and other temporary build files.
clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean

# .PHONY tells make that these targets are not real files.
#
# For example, even if there is a file named all, module, or load
# in this directory, make will still treat them as command targets.
.PHONY: all module load unload test log clean
