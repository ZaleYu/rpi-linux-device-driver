# This Makefile is used to build simple_completion_wq_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_completion_wq_drv.o means:
#
#      Compile simple_completion_wq_drv.c into simple_completion_wq_drv.o
#      Then link it into simple_completion_wq_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_completion_wq_drv.o

# KDIR points to the build directory of the currently running kernel.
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
#      work_sleep_ms   = 2000
#      wait_timeout_ms = 5000
#
# Meaning:
#
#      The workqueue function simulates 2000 ms of work.
#      read() waits up to 5000 ms for the completion event.
#
# Under normal conditions, read() should wait for the workqueue
# to finish and then return the result successfully.
load:
	sudo insmod simple_completion_wq_drv.ko

# The load-slow target inserts the module with a slower work function.
#
# Parameter values:
#
#      work_sleep_ms   = 4000
#      wait_timeout_ms = 7000
#
# Meaning:
#
#      The workqueue function takes about 4 seconds to complete.
#      read() can wait up to 7 seconds.
#
# Therefore, cat may wait longer before it prints the result.
load-slow:
	sudo insmod simple_completion_wq_drv.ko work_sleep_ms=4000 wait_timeout_ms=7000

# The load-timeout target inserts the module with a timeout test setting.
#
# Parameter values:
#
#      work_sleep_ms   = 5000
#      wait_timeout_ms = 1000
#
# Meaning:
#
#      The workqueue function takes about 5 seconds.
#      read() waits only 1 second.
#
# Therefore, read() is likely to timeout before the workqueue completes.
load-timeout:
	sudo insmod simple_completion_wq_drv.ko work_sleep_ms=5000 wait_timeout_ms=1000

# The unload target removes the module from the kernel.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_completion_wq_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_completion_wq_drv
unload:
	sudo rmmod simple_completion_wq_drv

# The info target shows module information.
#
# The text written by MODULE_PARM_DESC() in the driver source code
# will be shown by modinfo.
#
# This is useful for checking supported module parameters such as:
#
#      work_sleep_ms
#      wait_timeout_ms
info:
	modinfo simple_completion_wq_drv.ko

# The test target runs a basic completion + workqueue test.
#
# Test flow:
#
# 1. Write a job message to /dev/simple_completion_wq.
# 2. Immediately read from /dev/simple_completion_wq.
# 3. cat may block while waiting for the completion event.
# 4. After the workqueue function completes the job, cat prints the result.
#
# Concept:
#
#      write()
#          submit a job and queue work
#
#      workqueue function
#          simulate background processing
#          call complete()
#
#      read()
#          wait for completion
#          return the result after completion happens
test:
	@echo "===== submit job ====="
	echo "job_from_make_test" > /dev/simple_completion_wq
	@echo "===== read result, this may block until work completes ====="
	cat /dev/simple_completion_wq

# The test-busy target tests the busy case.
#
# In the default setting, the first job takes about 2 seconds.
#
# This test submits the second job immediately after the first job.
#
# Expected behavior:
#
#      The first job is accepted.
#      The second job may be rejected with -EBUSY.
#
# From user space, this may appear as:
#
#      Device or resource busy
#
# This demonstrates a common driver design:
#
#      If one job is already running, reject a new job until
#      the current job is finished.
test-busy:
	@echo "===== submit first job ====="
	echo "first_job" > /dev/simple_completion_wq
	@echo "===== submit second job immediately, may fail with Device or resource busy ====="
	echo "second_job" > /dev/simple_completion_wq || true
	@echo "===== read result ====="
	cat /dev/simple_completion_wq

# The test-timeout target is used together with load-timeout.
#
# Usage:
#
#      make load-timeout
#      make test-timeout
#
# Expected behavior:
#
#      read() may timeout before the workqueue completes.
#
# From user space, cat may show an error such as:
#
#      Input/output error
#
# or:
#
#      Connection timed out
#
# The exact message depends on the error code returned by the driver
# and how the user-space tool prints that error.
test-timeout:
	@echo "===== submit timeout job ====="
	echo "timeout_job" > /dev/simple_completion_wq
	@echo "===== read result, expected timeout ====="
	cat /dev/simple_completion_wq || true

# The log target is used to watch kernel log messages in real time.
#
# Usage:
#
#      make log
#
# Then open another terminal and run:
#
#      make load
#      make test
#
# dmesg -w keeps waiting for new kernel log messages.
#
# This is useful when you want to observe:
#
#      module load
#      write() job submission
#      workqueue start
#      completion event
#      read() wake-up
#      module unload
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
.PHONY: all module load load-slow load-timeout unload info test test-busy test-timeout log clean
