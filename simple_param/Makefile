# This Makefile is used to build simple_param_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_param_drv.o means:
#
#      Compile simple_param_drv.c into simple_param_drv.o
#      Then link it into simple_param_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_param_drv.o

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
# Default values used by the driver:
#
#      repeat_count  = 3
#      debug_enable  = true
#      message       = "hello from default message"
#      runtime_value = 100
#      values        = 1,2,3
#
# These default values are defined in simple_param_drv.c.
load:
	sudo insmod simple_param_drv.ko

# The load-custom target inserts the module with custom parameters.
#
# This demonstrates how to pass module parameters when using insmod.
#
# Note:
#
# The message parameter uses:
#
#      hello_from_insmod
#
# instead of a string with spaces.
#
# This avoids shell quoting issues and makes beginner testing easier.
#
# The values parameter demonstrates an array module parameter:
#
#      values=10,20,30
load-custom:
	sudo insmod simple_param_drv.ko repeat_count=5 debug_enable=1 message=hello_from_insmod runtime_value=777 values=10,20,30

# The unload target removes the module from the kernel.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_param_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_param_drv
unload:
	sudo rmmod simple_param_drv

# The show-params target reads module parameters from sysfs.
#
# If the permission argument of module_param() is not 0,
# the kernel creates a sysfs file for that parameter:
#
#      /sys/module/simple_param_drv/parameters/<parameter_name>
#
# Reading these files lets user space check the current parameter values.
show-params:
	@echo "===== repeat_count ====="
	cat /sys/module/simple_param_drv/parameters/repeat_count
	@echo "===== debug_enable ====="
	cat /sys/module/simple_param_drv/parameters/debug_enable
	@echo "===== message ====="
	cat /sys/module/simple_param_drv/parameters/message
	@echo "===== runtime_value ====="
	cat /sys/module/simple_param_drv/parameters/runtime_value
	@echo "===== values ====="
	cat /sys/module/simple_param_drv/parameters/values

# The set-runtime target demonstrates how to modify writable
# module parameters at runtime.
#
# Important:
#
# Only parameters with write permission can be changed this way.
#
# For example, parameters with permission 0644 can usually be read
# and written through sysfs.
#
# In this example, these parameters can be modified at runtime:
#
#      debug_enable
#      runtime_value
#
# These parameters cannot be modified at runtime:
#
#      repeat_count
#      message
#      values
#
# because their permissions are read-only.
set-runtime:
	@echo "===== set debug_enable to 0 ====="
	echo 0 | sudo tee /sys/module/simple_param_drv/parameters/debug_enable
	@echo "===== set runtime_value to 999 ====="
	echo 999 | sudo tee /sys/module/simple_param_drv/parameters/runtime_value
	@echo "===== show parameters after runtime update ====="
	$(MAKE) show-params

# The info target uses modinfo to show module information.
#
# The text written by MODULE_PARM_DESC() in the driver source code
# will be shown here.
#
# This is useful for checking:
#
#      supported module parameters
#      parameter descriptions
#      module license
#      module author
#      module description
info:
	modinfo simple_param_drv.ko

# The test target demonstrates a complete test flow.
#
# Test flow:
#
# 1. Load the module with custom parameters.
# 2. Read the current parameters from sysfs.
# 3. Update writable runtime parameters.
# 4. Unload the module.
#
# Note:
#
# If the module is already loaded, insmod will fail.
#
# In that case, unload it first:
#
#      make unload
test:
	@echo "===== load module with custom parameters ====="
	sudo insmod simple_param_drv.ko repeat_count=5 debug_enable=1 message=hello_from_test runtime_value=777 values=10,20,30
	@echo "===== show parameters from sysfs ====="
	$(MAKE) show-params
	@echo "===== update runtime writable parameters ====="
	$(MAKE) set-runtime
	@echo "===== unload module ====="
	sudo rmmod simple_param_drv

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
.PHONY: all module load load-custom unload show-params set-runtime info test log clean
