# This Makefile is used to build simple_workqueue_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_workqueue_drv.o means:
#
#      Compile simple_workqueue_drv.c into simple_workqueue_drv.o
#      Then link it into simple_workqueue_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_workqueue_drv.o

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
#      /dev/simple_workqueue
#
# depending on whether the driver code creates this device node
# successfully.
load:
	sudo insmod simple_workqueue_drv.ko

# The unload target is used to remove the kernel module.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_workqueue_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_workqueue_drv
unload:
	sudo rmmod simple_workqueue_drv

# The test target is used to run a basic test.
#
# Test flow:
#
# 1. Read the current driver status.
# 2. Write one job to /dev/simple_workqueue.
# 3. Read the status immediately.
#    At this point, you may see job_busy = 1.
# 4. Wait for 2 seconds so the workqueue function can finish.
# 5. Read the status again.
#    You should see job_done_count increase.
test:
	@echo "===== show initial status ====="
	cat /dev/simple_workqueue
	@echo "===== submit job ====="
	echo "hello workqueue" | sudo tee /dev/simple_workqueue
	@echo "===== show status immediately ====="
	cat /dev/simple_workqueue
	@echo "===== sleep 2 seconds, wait for work function ====="
	sleep 2
	@echo "===== show status after work done ====="
	cat /dev/simple_workqueue

# The test-busy target is used to observe the busy behavior.
#
# In this driver, the workqueue function sleeps for 1 second.
#
# Therefore, if we submit two jobs very quickly, the second job may be
# rejected with -EBUSY because the first job is still running.
#
# From user space, -EBUSY may appear as:
#
#      Device or resource busy
test-busy:
	@echo "===== submit first job ====="
	echo "job one" | sudo tee /dev/simple_workqueue
	@echo "===== submit second job immediately, may get Device or resource busy ====="
	echo "job two" | sudo tee /dev/simple_workqueue || true
	@echo "===== sleep 2 seconds ====="
	sleep 2
	@echo "===== show status ====="
	cat /dev/simple_workqueue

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

# The clean target is used to remove build output files.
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
.PHONY: all module load unload test test-busy log clean
