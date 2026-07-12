# This Makefile is used to build simple_delayed_work_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_delayed_work_drv.o means:
#
#      Compile simple_delayed_work_drv.c into simple_delayed_work_drv.o
#      Then link it into simple_delayed_work_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_delayed_work_drv.o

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
#      delay_ms      = 1000
#      work_sleep_ms = 300
#      max_runs      = 0
#
# max_runs = 0 means:
#
#      The delayed work keeps running repeatedly until the module
#      is removed by rmmod.
load:
	sudo insmod simple_delayed_work_drv.ko

# The load-limited target demonstrates running the delayed work
# for a fixed number of times.
#
# max_runs = 3 means:
#
#      The work function runs 3 times.
#      After that, it will not reschedule itself again.
#
# This is useful for observing a delayed_work that stops by itself.
load-limited:
	sudo insmod simple_delayed_work_drv.ko delay_ms=1000 work_sleep_ms=300 max_runs=3

# The load-slow-work target demonstrates a case where the work function
# itself takes longer to finish.
#
# Important:
#
# In this example, the next delayed_work is queued only after the current
# work function has finished.
#
# Therefore, the time between two work starts is approximately:
#
#      work_sleep_ms + delay_ms
#
# Example:
#
#      delay_ms      = 1000
#      work_sleep_ms = 2000
#
# Then the interval between two work starts is approximately 3 seconds.
#
# This helps show that delayed_work is not exactly the same as a periodic
# hardware timer.
load-slow-work:
	sudo insmod simple_delayed_work_drv.ko delay_ms=1000 work_sleep_ms=2000

# The unload target removes the module from the kernel.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_delayed_work_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_delayed_work_drv
unload:
	sudo rmmod simple_delayed_work_drv

# The info target shows module information.
#
# The text written by MODULE_PARM_DESC() in the driver source code
# will be shown by modinfo.
#
# This is useful for checking supported module parameters such as:
#
#      delay_ms
#      work_sleep_ms
#      max_runs
info:
	modinfo simple_delayed_work_drv.ko

# The test target runs a basic delayed_work test.
#
# Test flow:
#
# 1. Insert the module.
# 2. Wait for 5 seconds.
# 3. Remove the module.
# 4. Show recent kernel logs from dmesg.
#
# The dmesg output helps you observe:
#
#      module load
#      delayed work execution
#      delayed work rescheduling
#      delayed work cancellation
#      module unload
test:
	@echo "===== load module ====="
	sudo insmod simple_delayed_work_drv.ko
	@echo "===== wait 5 seconds ====="
	sleep 5
	@echo "===== unload module ====="
	sudo rmmod simple_delayed_work_drv
	@echo "===== recent kernel log ====="
	dmesg | tail -n 100

# The test-limited target tests max_runs behavior.
#
# In this test:
#
#      delay_ms      = 1000
#      work_sleep_ms = 300
#      max_runs      = 3
#
# Expected behavior:
#
#      The delayed work should run only 3 times.
#
# After the third run, the work function should not queue itself again.
test-limited:
	@echo "===== load module: max_runs=3 ====="
	sudo insmod simple_delayed_work_drv.ko delay_ms=1000 work_sleep_ms=300 max_runs=3
	@echo "===== wait 6 seconds ====="
	sleep 6
	@echo "===== unload module ====="
	sudo rmmod simple_delayed_work_drv
	@echo "===== recent kernel log ====="
	dmesg | tail -n 120

# The test-slow-work target tests the case where work_sleep_ms
# is longer than delay_ms.
#
# Important:
#
# delayed_work is not the same as a fixed periodic timer.
#
# In this example, the next delayed_work is queued only after the current
# work function has completed.
#
# Therefore, the time between two work starts is approximately:
#
#      work_sleep_ms + delay_ms
#
# Example:
#
#      delay_ms      = 1000 ms
#      work_sleep_ms = 2000 ms
#
# The next work start happens about 3000 ms after the previous work start.
test-slow-work:
	@echo "===== load module: delay=1000ms, work=2000ms ====="
	sudo insmod simple_delayed_work_drv.ko delay_ms=1000 work_sleep_ms=2000
	@echo "===== wait 7 seconds ====="
	sleep 7
	@echo "===== unload module ====="
	sudo rmmod simple_delayed_work_drv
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
.PHONY: all module load load-limited load-slow-work unload info test test-limited test-slow-work log clean
