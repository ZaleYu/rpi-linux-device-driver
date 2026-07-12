# This Makefile is used to build simple_sysfs_drv.c
# as an out-of-tree Linux kernel module.
#
# "Out-of-tree module" means:
#
# This driver is not placed inside the Linux kernel source tree.
# Instead, it is kept in our own directory and built separately.

# obj-m is a variable used by the Linux kernel build system.
#
# simple_sysfs_drv.o means:
#
#      Compile simple_sysfs_drv.c into simple_sysfs_drv.o
#      Then link it into simple_sysfs_drv.ko
#
# The .ko file is the final kernel module file.
obj-m += simple_sysfs_drv.o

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
#      /dev/simple_sysfs
#
# and also create the sysfs device directory:
#
#      /sys/class/simple_sysfs_class/simple_sysfs/
#
# The sysfs files under this directory are used to observe and control
# driver variables from user space.
load:
	sudo insmod simple_sysfs_drv.ko

# The unload target is used to remove the kernel module.
#
# rmmod uses the module name, not the .ko file name.
#
# The module name usually comes from the .ko file name:
#
#      simple_sysfs_drv.ko
#
# Therefore, when using rmmod, we use:
#
#      simple_sysfs_drv
unload:
	sudo rmmod simple_sysfs_drv

# The test target is used to run a basic sysfs test.
#
# Important:
#
# The sysfs path is:
#
#      /sys/class/simple_sysfs_class/simple_sysfs/
#
# Attribute behavior:
#
#      value   : readable and writable
#      enable  : readable and writable
#      counter : read-only
#      reset   : write-only
#
# In sysfs:
#
#      cat <attribute>
#
# usually calls the driver's show() function.
#
#      echo <value> > <attribute>
#
# usually calls the driver's store() function.
test:
	@echo "===== show initial value ====="
	cat /sys/class/simple_sysfs_class/simple_sysfs/value
	@echo "===== set value to 123 ====="
	echo 123 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/value
	@echo "===== show value ====="
	cat /sys/class/simple_sysfs_class/simple_sysfs/value
	@echo "===== show initial enable ====="
	cat /sys/class/simple_sysfs_class/simple_sysfs/enable
	@echo "===== set enable to 1 ====="
	echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/enable
	@echo "===== show enable ====="
	cat /sys/class/simple_sysfs_class/simple_sysfs/enable
	@echo "===== show counter ====="
	cat /sys/class/simple_sysfs_class/simple_sysfs/counter
	@echo "===== trigger reset ====="
	echo 1 | sudo tee /sys/class/simple_sysfs_class/simple_sysfs/reset
	@echo "===== show value after reset ====="
	cat /sys/class/simple_sysfs_class/simple_sysfs/value
	@echo "===== show enable after reset ====="
	cat /sys/class/simple_sysfs_class/simple_sysfs/enable
	@echo "===== show counter after reset ====="
	cat /sys/class/simple_sysfs_class/simple_sysfs/counter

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
.PHONY: all module load unload test log clean
