ifneq ($(KERNELRELEASE),)
obj-m := rpi_ky013_hwmon.o
else
KDIR ?= /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)
DTC ?= dtc
OVERLAY_SRC := rpi-ky013-ads1115-overlay.dts
OVERLAY_DTBO := rpi-ky013-ads1115.dtbo

.PHONY: all modules dtbo clean
all: modules dtbo
modules:
	$(MAKE) -C $(KDIR) M=$(PWD) modules
dtbo: $(OVERLAY_DTBO)
$(OVERLAY_DTBO): $(OVERLAY_SRC)
	$(DTC) -@ -I dts -O dtb -o $@ $<
clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
	rm -f $(OVERLAY_DTBO)
endif
