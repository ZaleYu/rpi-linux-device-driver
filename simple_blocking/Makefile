# This Makefile is used to build simple_blocking_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_blocking_drv.o means:
#
#      Compile simple_blocking_drv.c into simple_blocking_drv.o
#      Then link it into simple_blocking_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_blocking_drv.o

# KDIR points to the build directory of the currently running kernel.
#
# uname -r returns the current kernel version.
#
# For example, on your Raspberry Pi 5, it may return something like:
#
#      6.18.34+rpt-rpi-2712
#
# Therefore, KDIR becomes:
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
# After insmod succeeds, the driver should create:
#
#      /dev/simple_blocking
load:
	sudo insmod simple_blocking_drv.ko

# The unload target is used to remove the kernel module.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_blocking_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_blocking_drv
unload:
	sudo rmmod simple_blocking_drv

# The test-info target does not directly run the blocking test.
#
# Instead, it prints the recommended test method.
#
# Blocking read is easiest to understand with two terminals:
#
#      Terminal 1:
#          Start a read operation.
#          The read operation blocks because no data is available yet.
#
#      Terminal 2:
#          Write data to the driver.
#          The driver wakes up the blocked reader.
#
# This demonstrates the basic blocking read flow:
#
#      read()
#          ↓
#      no data available
#          ↓
#      sleep on wait queue
#          ↓
#      write() provides data
#          ↓
#      wake_up_interruptible()
#          ↓
#      read() continues and returns data
test-info:
	@echo "===== Terminal 1: start blocking read ====="
	@echo "sudo dd if=/dev/simple_blocking bs=256 count=1 status=none"
	@echo ""
	@echo "===== Terminal 2: write data to wake reader ====="
	@echo "echo 'hello blocking read' | sudo tee /dev/simple_blocking"
	@echo ""
	@echo "Note:"
	@echo "Use dd instead of cat for first test."
	@echo "cat may continue reading again and block again after printing one message."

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
.PHONY: all module load unload test-info log clean
