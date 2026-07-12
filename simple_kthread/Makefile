# This Makefile is used to build simple_kthread_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_kthread_drv.o means:
#
#      Compile simple_kthread_drv.c into simple_kthread_drv.o
#      Then link it into simple_kthread_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_kthread_drv.o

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

# The load target inserts the module with default parameters.
#
# Default values:
#
#      interval_ms = 1000
#      max_loops   = 0
#
# max_loops = 0 means:
#
#      The kernel thread keeps running until the module is removed
#      by rmmod.
load:
	sudo insmod simple_kthread_drv.ko

# The load-fast target demonstrates a shorter wake-up interval.
#
# In this mode, the kernel thread wakes up every 500 ms.
#
# This is useful when you want to observe thread loop messages
# more quickly in dmesg.
load-fast:
	sudo insmod simple_kthread_drv.ko interval_ms=500

# The load-limited target demonstrates a kernel thread that exits
# by itself after a fixed number of loops.
#
# max_loops = 5 means:
#
#      The thread runs 5 loops and then returns from the thread function.
#
# This helps you understand that a kernel thread can either:
#
#      1. Keep running until kthread_stop()
#      2. Or finish by returning from its thread function
load-limited:
	sudo insmod simple_kthread_drv.ko interval_ms=500 max_loops=5

# The unload target removes the module from the kernel.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_kthread_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_kthread_drv
unload:
	sudo rmmod simple_kthread_drv

# The info target shows module information.
#
# The text written by MODULE_PARM_DESC() in the driver source code
# will be shown by modinfo.
#
# This is useful for checking supported module parameters such as:
#
#      interval_ms
#      max_loops
info:
	modinfo simple_kthread_drv.ko

# The ps target is used to observe the kernel thread.
#
# After loading the module, you can run:
#
#      make ps
#
# You should see a kernel thread named:
#
#      simple_kthread
#
# The "|| true" keeps make from treating "not found" as a fatal error.
ps:
	ps -ef | grep simple_kthread | grep -v grep || true

# The test target runs a basic kernel thread test.
#
# Test flow:
#
# 1. Insert the module.
# 2. Wait for 5 seconds.
# 3. Use ps to check whether simple_kthread exists.
# 4. Remove the module.
# 5. Show recent kernel logs from dmesg.
#
# The dmesg output helps you observe:
#
#      thread start
#      thread loop
#      thread stop
#      module unload
test:
	@echo "===== load module ====="
	sudo insmod simple_kthread_drv.ko
	@echo "===== wait 5 seconds ====="
	sleep 5
	@echo "===== show kernel thread by ps ====="
	ps -ef | grep simple_kthread | grep -v grep || true
	@echo "===== unload module ====="
	sudo rmmod simple_kthread_drv
	@echo "===== recent kernel log ====="
	dmesg | tail -n 100

# The test-limited target tests max_loops behavior.
#
# In this test:
#
#      interval_ms = 500
#      max_loops   = 5
#
# Expected behavior:
#
#      The kernel thread should run 5 loops and then exit by itself.
#
# After waiting 4 seconds, ps may no longer show simple_kthread.
test-limited:
	@echo "===== load module: interval=500ms, max_loops=5 ====="
	sudo insmod simple_kthread_drv.ko interval_ms=500 max_loops=5
	@echo "===== wait 4 seconds ====="
	sleep 4
	@echo "===== show kernel thread by ps ====="
	ps -ef | grep simple_kthread | grep -v grep || true
	@echo "===== unload module ====="
	sudo rmmod simple_kthread_drv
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
#      make load-limited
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
.PHONY: all module load load-fast load-limited unload info ps test test-limited log clean
