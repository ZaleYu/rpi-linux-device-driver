# This Makefile is used to build simple_timer_wq_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_timer_wq_drv.o means:
#
#      Compile simple_timer_wq_drv.c into simple_timer_wq_drv.o
#      Then link it into simple_timer_wq_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_timer_wq_drv.o

# KDIR points to the build directory of the currently running kernel.
#
# uname -r returns the current kernel version.
#
# On Raspberry Pi OS, this is usually:
#
#      /lib/modules/$(uname -r)/build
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
# this target will build the kernel module.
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

# The load target inserts the module with the default parameters.
#
# Default values:
#
#      timer_period_ms = 1000
#      work_sleep_ms   = 500
#
# This means:
#
#      The timer fires every 1 second.
#      Each workqueue job simulates 0.5 seconds of work.
load:
	sudo insmod simple_timer_wq_drv.ko

# The load-slow-work target is used to test the case where the work
# takes longer than the timer period.
#
# Parameters:
#
#      timer_period_ms = 500
#      work_sleep_ms   = 2000
#
# This means:
#
#      The timer fires every 0.5 seconds.
#      But each workqueue job takes 2 seconds to finish.
#
# In this case, you should see many log messages like:
#
#      work busy, skip queue_work
#
# This helps you understand why the driver needs a work_busy flag.
load-slow-work:
	sudo insmod simple_timer_wq_drv.ko timer_period_ms=500 work_sleep_ms=2000

# The unload target removes the module from the kernel.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_timer_wq_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_timer_wq_drv
unload:
	sudo rmmod simple_timer_wq_drv

# The info target shows module information.
#
# The text written by MODULE_PARM_DESC() in the driver source code
# will be shown by modinfo.
#
# This is useful for checking what module parameters are supported.
info:
	modinfo simple_timer_wq_drv.ko

# The test target runs a basic test.
#
# Test flow:
#
# 1. Insert the module.
# 2. Wait for 5 seconds.
# 3. Remove the module.
# 4. Show recent kernel logs from dmesg.
#
# The final statistics printed during module unload can be checked
# in the dmesg output.
test:
	@echo "===== load module ====="
	sudo insmod simple_timer_wq_drv.ko
	@echo "===== wait 5 seconds ====="
	sleep 5
	@echo "===== unload module ====="
	sudo rmmod simple_timer_wq_drv
	@echo "===== recent kernel log ====="
	dmesg | tail -n 80

# The test-slow-work target tests the case where the work execution time
# is longer than the timer period.
#
# In this test:
#
#      timer_period_ms = 500
#      work_sleep_ms   = 2000
#
# The timer fires faster than the workqueue function can finish.
#
# Therefore, some timer events cannot queue new work.
# You should see skip_count increase in the kernel log.
test-slow-work:
	@echo "===== load module: timer 500ms, work 2000ms ====="
	sudo insmod simple_timer_wq_drv.ko timer_period_ms=500 work_sleep_ms=2000
	@echo "===== wait 6 seconds ====="
	sleep 6
	@echo "===== unload module ====="
	sudo rmmod simple_timer_wq_drv
	@echo "===== recent kernel log ====="
	dmesg | tail -n 120

# The log target is used to watch kernel log messages in real time.
#
# Usage:
#
#      make log
#
# Then open another terminal and run:
#
#      make load
#
# or:
#
#      make load-slow-work
#
# dmesg -w keeps waiting for new kernel log messages.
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
.PHONY: all module load load-slow-work unload info test test-slow-work log clean
