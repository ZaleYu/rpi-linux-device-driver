# This Makefile is used to build simple_timer_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_timer_drv.o means:
#
#      Compile simple_timer_drv.c into simple_timer_drv.o
#      Then link it into simple_timer_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_timer_drv.o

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
#      /dev/simple_timer
#
# Also, the kernel timer should start ticking once every 1 second.
load:
	sudo insmod simple_timer_drv.ko

# The unload target is used to remove the kernel module.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_timer_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_timer_drv
unload:
	sudo rmmod simple_timer_drv

# The test target is used to run a basic test.
#
# Test flow:
#
# 1. Read /dev/simple_timer once.
# 2. Wait for 2 seconds.
# 3. Read /dev/simple_timer again.
# 4. Reset the counter.
# 5. Read /dev/simple_timer again.
#
# You should see tick_count increase over time while the timer is running.
test:
	@echo "===== show timer status ====="
	cat /dev/simple_timer
	@echo "===== sleep 2 seconds ====="
	sleep 2
	@echo "===== show timer status again ====="
	cat /dev/simple_timer
	@echo "===== reset tick_count ====="
	echo reset | sudo tee /dev/simple_timer
	@echo "===== show timer status after reset ====="
	cat /dev/simple_timer

# The test-stop target is used to test stopping the timer.
#
# After this command runs, tick_count should stop increasing.
test-stop:
	@echo "===== stop timer ====="
	echo stop | sudo tee /dev/simple_timer
	@echo "===== show timer status ====="
	cat /dev/simple_timer
	@echo "===== sleep 2 seconds ====="
	sleep 2
	@echo "===== show timer status again, tick_count should not change ====="
	cat /dev/simple_timer

# The test-start target is used to test restarting the timer.
#
# After this command runs, tick_count should start increasing again.
test-start:
	@echo "===== start timer ====="
	echo start | sudo tee /dev/simple_timer
	@echo "===== show timer status ====="
	cat /dev/simple_timer
	@echo "===== sleep 2 seconds ====="
	sleep 2
	@echo "===== show timer status again, tick_count should increase ====="
	cat /dev/simple_timer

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
.PHONY: all module load unload test test-stop test-start log clean
