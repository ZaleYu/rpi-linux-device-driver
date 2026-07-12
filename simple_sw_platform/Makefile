# This Makefile is used to build simple_sw_platform_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_sw_platform_drv.o means:
#
#      Compile simple_sw_platform_drv.c into simple_sw_platform_drv.o
#      Then link it into simple_sw_platform_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_sw_platform_drv.o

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

# SYSFS_DIR is the sysfs path of this software platform device
# after the module is loaded.
#
# In the C code, the driver creates a software platform device by using:
#
#      platform_device_register_simple("simple_sw_platform", 0, NULL, 0)
#
# Therefore, the platform device name becomes:
#
#      simple_sw_platform.0
#
# and the sysfs path becomes:
#
#      /sys/bus/platform/devices/simple_sw_platform.0
SYSFS_DIR := /sys/bus/platform/devices/simple_sw_platform.0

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

# The load target inserts the driver module.
#
# After loading, the following flow happens:
#
#      1. Register the platform_driver.
#      2. Register the software platform_device.
#      3. The platform bus matches the device and driver.
#      4. The driver's probe() function is called.
#      5. The driver creates sysfs attributes.
#
# This example is useful for learning the platform driver model
# even without real hardware or Device Tree.
load:
	sudo insmod simple_sw_platform_drv.ko

# The unload target removes the driver module.
#
# During unload, the following flow happens:
#
#      1. Unregister the platform_device.
#      2. The driver's remove() function is called.
#      3. Unregister the platform_driver.
#
# This cleanup order is important because the device should be removed
# before the driver is fully unregistered.
unload:
	sudo rmmod simple_sw_platform_drv

# The info target shows module information.
#
# This uses modinfo to display information stored in the module,
# such as license, author, description, and module parameters
# if the driver defines any.
info:
	modinfo simple_sw_platform_drv.ko

# The show target displays the sysfs directory and current driver state.
#
# It reads several sysfs attributes:
#
#      info
#      value
#      enabled
#      counter
#
# In sysfs:
#
#      cat <attribute>
#
# usually calls the driver's show() callback.
show:
	@echo "===== sysfs directory ====="
	ls -l $(SYSFS_DIR)
	@echo ""
	@echo "===== info ====="
	cat $(SYSFS_DIR)/info
	@echo ""
	@echo "===== value ====="
	cat $(SYSFS_DIR)/value
	@echo ""
	@echo "===== enabled ====="
	cat $(SYSFS_DIR)/enabled
	@echo ""
	@echo "===== counter ====="
	cat $(SYSFS_DIR)/counter

# The set-value target writes 123 to the value sysfs attribute.
#
# In sysfs:
#
#      echo <value> > <attribute>
#
# usually calls the driver's store() callback.
set-value:
	echo 123 | sudo tee $(SYSFS_DIR)/value

# The enable target writes 1 to the enabled sysfs attribute.
#
# This is used to enable the software platform device state.
enable:
	echo 1 | sudo tee $(SYSFS_DIR)/enabled

# The disable target writes 0 to the enabled sysfs attribute.
#
# This is used to disable the software platform device state.
disable:
	echo 0 | sudo tee $(SYSFS_DIR)/enabled

# The reset target writes 1 to the reset sysfs attribute.
#
# This triggers the driver to reset its internal software state.
reset:
	echo 1 | sudo tee $(SYSFS_DIR)/reset

# The test target runs a complete basic test flow.
#
# Test flow:
#
# 1. Show the initial status.
# 2. Set value to 123.
# 3. Enable the device.
# 4. Show the updated status.
# 5. Show the counter.
# 6. Trigger reset.
# 7. Show the status after reset.
#
# This helps verify that the platform driver's sysfs attributes
# are working correctly.
test:
	@echo "===== initial status ====="
	cat $(SYSFS_DIR)/info
	@echo ""
	@echo "===== set value to 123 ====="
	echo 123 | sudo tee $(SYSFS_DIR)/value
	@echo ""
	@echo "===== enable device ====="
	echo 1 | sudo tee $(SYSFS_DIR)/enabled
	@echo ""
	@echo "===== show status after update ====="
	cat $(SYSFS_DIR)/info
	@echo ""
	@echo "===== show counter ====="
	cat $(SYSFS_DIR)/counter
	@echo ""
	@echo "===== reset ====="
	echo 1 | sudo tee $(SYSFS_DIR)/reset
	@echo ""
	@echo "===== show status after reset ====="
	cat $(SYSFS_DIR)/info

# The test-info target prints manual test commands.
#
# It does not directly access the driver.
#
# It only shows the commands you can copy and run step by step.
#
# This is useful for beginners because it shows the expected workflow:
#
#      build
#      load
#      check sysfs path
#      read attributes
#      write attributes
#      unload
test-info:
	@echo "===== build ====="
	@echo "make"
	@echo ""
	@echo "===== load ====="
	@echo "sudo insmod simple_sw_platform_drv.ko"
	@echo ""
	@echo "===== sysfs path ====="
	@echo "$(SYSFS_DIR)"
	@echo ""
	@echo "===== manual test ====="
	@echo "cat $(SYSFS_DIR)/info"
	@echo "cat $(SYSFS_DIR)/value"
	@echo "echo 123 | sudo tee $(SYSFS_DIR)/value"
	@echo "cat $(SYSFS_DIR)/enabled"
	@echo "echo 1 | sudo tee $(SYSFS_DIR)/enabled"
	@echo "cat $(SYSFS_DIR)/counter"
	@echo "echo 1 | sudo tee $(SYSFS_DIR)/reset"
	@echo ""
	@echo "===== unload ====="
	@echo "sudo rmmod simple_sw_platform_drv"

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
.PHONY: all module load unload info show set-value enable disable reset test test-info log clean
