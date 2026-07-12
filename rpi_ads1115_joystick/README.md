# Raspberry Pi ADS1115 Joystick Sysfs Driver

This project is a beginner-friendly Linux I2C client driver for reading an analog joystick through an ADS1115 ADC on a Raspberry Pi.

This is **Version 1** of the joystick driver.

It exposes three read-only sysfs files:

```text
/sys/bus/i2c/devices/1-0048/x_raw
/sys/bus/i2c/devices/1-0048/y_raw
/sys/bus/i2c/devices/1-0048/sw
```

The interfaces represent:

```text
x_raw -> joystick X axis from ADS1115 AIN0
y_raw -> joystick Y axis from ADS1115 AIN1
sw    -> joystick push switch from GPIO24
```

Example:

```bash
cat /sys/bus/i2c/devices/1-0048/x_raw
cat /sys/bus/i2c/devices/1-0048/y_raw
cat /sys/bus/i2c/devices/1-0048/sw
```

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand:

- Why Raspberry Pi needs an external ADC for analog input
- How an ADS1115 communicates through I2C
- How Device Tree creates an I2C client at address `0x48`
- How an I2C driver matches a Device Tree `compatible` string
- How `devm_gpiod_get()` obtains the joystick switch GPIO
- How the GPIO connection name `"sw"` maps to `sw-gpios`
- How active-low GPIO logic works
- How sysfs read-only attributes are created
- How a sysfs read enters a driver's `show()` callback
- How one ADS1115 single-shot conversion is started
- Why the driver waits for conversion completion
- How ADS1115 register byte order is handled
- Why `swab16()` is needed with SMBus word operations
- Why a mutex protects the complete conversion sequence
- Why simultaneous `x_raw` and `y_raw` reads must not overlap
- How device-managed APIs simplify cleanup
- How to build and install both the kernel module and Device Tree overlay

This is an educational driver.

A production joystick driver would normally use the Linux input subsystem and report:

```text
ABS_X
ABS_Y
BTN_THUMB
```

---

## 2. Driver Version

This is the sysfs-based version:

```text
I2C client driver + sysfs attributes
```

It does not:

- Poll continuously
- Register an input device
- Create `/dev/input/eventX`
- Report `ABS_X`, `ABS_Y`, or `BTN_THUMB`
- Use delayed work
- Use an interrupt from the ADS1115

A conversion happens only when user space reads:

```text
x_raw
```

or:

```text
y_raw
```

The switch GPIO is read only when user space reads:

```text
sw
```

---

## 3. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- ADS1115 ADC module
- Analog joystick module
- Jumper wires
- Matching Linux kernel headers
- Device Tree Compiler (`dtc`)
- `i2c-tools`

---

## 4. Hardware Connection

### ADS1115 to Raspberry Pi

| ADS1115 pin | Raspberry Pi connection | Physical pin |
|---|---|---:|
| `VDD` | 3.3 V | Pin 1 or Pin 17 |
| `GND` | Ground | Any GND pin |
| `SDA` | GPIO2 / SDA1 | Pin 3 |
| `SCL` | GPIO3 / SCL1 | Pin 5 |
| `ADDR` | Ground | Selects address `0x48` |
| `ALERT/RDY` | Not connected | Not used |

### Joystick Connection

| Joystick pin | Connection |
|---|---|
| `VCC` / `+5V` | Raspberry Pi 3.3 V |
| `GND` | Raspberry Pi GND |
| `VRx` | ADS1115 AIN0 |
| `VRy` | ADS1115 AIN1 |
| `SW` | Raspberry Pi GPIO24 / physical pin 18 |

Important:

```text
Power the ADS1115 and joystick from 3.3 V.
Do not apply 5 V to Raspberry Pi GPIO24.
```

---

## 5. Why ADS1115 Is Needed

Raspberry Pi does not provide normal general-purpose analog input pins.

The joystick produces two analog voltages:

```text
VRx -> horizontal position
VRy -> vertical position
```

The ADS1115 converts these voltages into digital values.

```text
Joystick analog voltage
        |
        v
ADS1115 ADC
        |
        v
16-bit conversion value
        |
        v
Linux I2C driver
        |
        v
sysfs text output
```

---

## 6. ADS1115 I2C Address

The ADS1115 address depends on its `ADDR` pin.

This project uses:

```text
ADDR -> GND
```

Therefore:

```text
ADS1115 address = 0x48
```

The Device Tree node is:

```dts
joystick_adc: joystick-adc@48 {
    compatible = "zale,rpi-ads1115-joystick";
    reg = <0x48>;
};
```

On I2C bus 1, Linux normally represents this client as:

```text
1-0048
```

Meaning:

```text
1    -> I2C bus number
0048 -> I2C address 0x48
```

---

## 7. Project Files

Recommended project structure:

```text
rpi_ads1115_joystick/
├── rpi_ads1115_joystick.c
├── rpi-ads1115-joystick-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_ads1115_joystick_sysfs_flow.png
```

| File | Description |
|---|---|
| `rpi_ads1115_joystick.c` | I2C client driver and sysfs implementation |
| `rpi-ads1115-joystick-overlay.dts` | Device Tree overlay |
| `Makefile` | Builds the kernel module and overlay |
| `README.md` | This document |
| `docs/rpi_ads1115_joystick_sysfs_flow.png` | Architecture and read-flow diagram |

---

## 8. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_ads1115_joystick.ko
rpi-ads1115-joystick.dtbo
```

### Kernel module

```text
rpi_ads1115_joystick.ko
```

Contains:

- I2C client driver
- ADS1115 register access
- GPIO switch access
- Mutex protection
- Sysfs attribute callbacks

### Device Tree overlay

```text
rpi-ads1115-joystick.dtbo
```

Describes:

- I2C bus activation
- ADS1115 address `0x48`
- GPIO24 switch input
- GPIO24 pull-up
- Active-low switch polarity
- Driver-compatible string

---

## 9. Driver Architecture

The complete X-axis read path is:

```text
User Space
    |
    | cat x_raw
    v
sysfs
    |
    v
x_raw_show()
    |
    v
rpi_ads1115_read_channel(channel 0)
    |
    | write ADS1115 config
    | wait 10 ms
    | read conversion register
    v
raw ADC value
    |
    v
sysfs_emit()
    |
    v
User Space
```

The Y-axis path is the same but uses channel 1.

The switch path is:

```text
User Space
    |
    | cat sw
    v
sw_show()
    |
    v
gpiod_get_value_cansleep()
    |
    v
0 or 1
```

The complete project flow is shown below:

![Raspberry Pi ADS1115 Joystick Sysfs Flow](docs/rpi_ads1115_joystick_sysfs_flow.png)

---

## 10. Device Tree Overlay Structure

The overlay contains two fragments.

### Fragment 0: GPIO24 configuration

```dts
fragment@0 {
    target = <&gpio>;

    __overlay__ {
        joystick_sw_pins: joystick_sw_pins {
            brcm,pins = <24>;
            brcm,function = <0>;
            brcm,pull = <2>;
        };
    };
};
```

Meaning:

| Property | Meaning |
|---|---|
| `brcm,pins = <24>` | Configure GPIO24 |
| `brcm,function = <0>` | Input mode |
| `brcm,pull = <2>` | Pull-up resistor |

### Fragment 1: I2C client

```dts
fragment@1 {
    target = <&i2c_arm>;

    __overlay__ {
        status = "okay";

        joystick_adc: joystick-adc@48 {
            compatible = "zale,rpi-ads1115-joystick";
            reg = <0x48>;
            status = "okay";

            pinctrl-names = "default";
            pinctrl-0 = <&joystick_sw_pins>;

            sw-gpios = <&gpio 24 1>;
        };
    };
};
```

---

## 11. Device Tree Matching

The overlay contains:

```dts
compatible = "zale,rpi-ads1115-joystick";
```

The driver match table contains:

```c
static const struct of_device_id rpi_ads1115_joystick_of_match[] = {
    {
        .compatible = "zale,rpi-ads1115-joystick",
    },
    { }
};
```

Matching flow:

```text
Device Tree compatible
        ==
Driver of_match_table compatible
        |
        v
rpi_ads1115_joystick_probe()
```

The strings must match exactly.

---

## 12. GPIO Switch Property

The driver requests:

```c
devm_gpiod_get(dev, "sw", GPIOD_IN);
```

The GPIO descriptor API automatically searches for:

```text
sw-gpios
```

The overlay provides:

```dts
sw-gpios = <&gpio 24 1>;
```

The final value `1` means:

```text
GPIO_ACTIVE_LOW
```

Logical behavior:

| Physical GPIO level | Logical value | Switch state |
|---|---:|---|
| High | `0` | Released |
| Low | `1` | Pressed |

---

## 13. Private Driver Data

The driver uses:

```c
struct rpi_ads1115_joystick {
    struct device *dev;
    struct i2c_client *client;
    struct gpio_desc *sw_gpiod;
    struct mutex lock;
};
```

| Member | Purpose |
|---|---|
| `dev` | Device used for logs and managed resources |
| `client` | ADS1115 I2C client |
| `sw_gpiod` | Joystick switch GPIO |
| `lock` | Protects ADS1115 register operations |

---

## 14. ADS1115 Registers

The driver uses:

| Register | Address | Purpose |
|---|---:|---|
| Conversion register | `0x00` | Contains conversion result |
| Configuration register | `0x01` | Selects channel and starts conversion |

Definitions:

```c
#define ADS1115_REG_CONVERSION  0x00
#define ADS1115_REG_CONFIG      0x01
```

---

## 15. ADS1115 Configuration Register

The driver builds a 16-bit configuration value containing:

```text
OS       -> start conversion
MUX      -> select input channel
PGA      -> ±4.096 V range
MODE     -> single-shot
DR       -> 128 samples per second
COMP_QUE -> comparator disabled
```

The configuration is:

```c
ADS1115_CFG_OS_SINGLE
ADS1115_CFG_MUX_AIN0 or ADS1115_CFG_MUX_AIN1
ADS1115_CFG_PGA_4_096V
ADS1115_CFG_MODE_SINGLE
ADS1115_CFG_DR_128SPS
ADS1115_CFG_COMP_DISABLE
```

---

## 16. Channel Selection

The driver supports:

```text
channel 0 -> AIN0
channel 1 -> AIN1
channel 2 -> AIN2
channel 3 -> AIN3
```

This project uses:

```text
AIN0 -> x_raw
AIN1 -> y_raw
```

Invalid channel numbers return:

```text
-EINVAL
```

---

## 17. Single-Shot Conversion Flow

One channel read performs:

```text
Build config value
    |
    v
Lock mutex
    |
    v
Write config register
    |
    v
Start one conversion
    |
    v
Sleep 10 ms
    |
    v
Read conversion register
    |
    v
Swap byte order
    |
    v
Unlock mutex
    |
    v
Return raw value
```

The function is:

```c
rpi_ads1115_read_channel()
```

---

## 18. Why the Driver Waits 10 ms

The ADS1115 is configured for:

```text
128 samples per second
```

One conversion takes approximately:

```text
1 / 128 second = 7.8125 ms
```

The driver waits:

```c
msleep(10);
```

This simple delay gives the conversion enough time to complete.

A more advanced design could:

- Poll the OS ready bit
- Use the ALERT/RDY pin
- Use continuous conversion mode

---

## 19. ADC Scale

The selected PGA range is:

```text
±4.096 V
```

One LSB is:

```text
4.096 V / 32768 = 125 µV
```

Typical joystick values when powered from 3.3 V are approximately:

| Voltage | Approximate raw value |
|---:|---:|
| `0 V` | `0` |
| `1.65 V` | `13200` |
| `3.3 V` | `26400` |

The maximum is normally below 32767 because the joystick voltage reaches about 3.3 V while the selected full-scale range is 4.096 V.

---

## 20. SMBus Word Operations

The driver checks:

```c
i2c_check_functionality(
    client->adapter,
    I2C_FUNC_SMBUS_WORD_DATA
);
```

This is required because the driver uses:

```c
i2c_smbus_write_word_data()
i2c_smbus_read_word_data()
```

If unsupported, probe returns:

```text
-EOPNOTSUPP
```

---

## 21. ADS1115 Byte Order

ADS1115 registers use big-endian byte order:

```text
MSB first
LSB second
```

SMBus word-data helpers use SMBus word ordering.

Therefore, this driver uses:

```c
swab16()
```

When writing:

```c
swab16(config)
```

When reading:

```c
(s16)swab16((u16)raw)
```

Without byte swapping, configuration bits and ADC results would be incorrect.

---

## 22. Why a Mutex Is Required

The ADS1115 has one shared configuration register and one conversion register.

Reading one channel is a multi-step transaction:

```text
select channel
start conversion
wait
read result
```

Suppose two processes read at the same time:

```text
Process A reads x_raw
Process B reads y_raw
```

Without locking:

```text
A selects AIN0
B selects AIN1
A reads conversion register
```

Process A might receive the AIN1 result.

The driver prevents this with:

```c
mutex_lock(&joy->lock);
...
mutex_unlock(&joy->lock);
```

The entire conversion sequence remains atomic relative to another sysfs read.

---

## 23. Sysfs Attributes

The driver creates:

```c
static DEVICE_ATTR_RO(x_raw);
static DEVICE_ATTR_RO(y_raw);
static DEVICE_ATTR_RO(sw);
```

`RO` means:

```text
read only
```

The attribute group contains:

```c
static struct attribute *rpi_ads1115_joystick_attrs[] = {
    &dev_attr_x_raw.attr,
    &dev_attr_y_raw.attr,
    &dev_attr_sw.attr,
    NULL,
};
```

The group is registered with:

```c
devm_device_add_group()
```

---

## 24. Sysfs Paths

On I2C bus 1 at address `0x48`, the expected paths are:

```text
/sys/bus/i2c/devices/1-0048/x_raw
/sys/bus/i2c/devices/1-0048/y_raw
/sys/bus/i2c/devices/1-0048/sw
```

The exact bus number may differ on another platform.

To locate the device:

```bash
find /sys/bus/i2c/devices -name x_raw
```

---

## 25. X-Axis Read Flow

Running:

```bash
cat /sys/bus/i2c/devices/1-0048/x_raw
```

causes:

```text
sysfs read
    |
    v
x_raw_show()
    |
    v
rpi_ads1115_read_channel(channel 0)
    |
    v
ADS1115 AIN0 conversion
    |
    v
sysfs_emit()
    |
    v
raw number returned to user space
```

---

## 26. Y-Axis Read Flow

Running:

```bash
cat /sys/bus/i2c/devices/1-0048/y_raw
```

causes:

```text
sysfs read
    |
    v
y_raw_show()
    |
    v
rpi_ads1115_read_channel(channel 1)
    |
    v
ADS1115 AIN1 conversion
    |
    v
sysfs_emit()
```

---

## 27. Switch Read Flow

Running:

```bash
cat /sys/bus/i2c/devices/1-0048/sw
```

causes:

```text
sysfs read
    |
    v
sw_show()
    |
    v
gpiod_get_value_cansleep()
    |
    v
logical GPIO value
    |
    v
sysfs_emit()
```

Return values:

```text
0 = released
1 = pressed
```

---

## 28. Probe Flow

The complete probe sequence is:

```text
rpi_ads1115_joystick_probe()
    |
    |-- check SMBus word-data support
    |-- devm_kzalloc()
    |-- save dev and client
    |-- mutex_init()
    |-- i2c_set_clientdata()
    |
    |-- devm_gpiod_get("sw")
    |
    |-- devm_device_add_group()
    |      |
    |      +-- x_raw
    |      +-- y_raw
    |      '-- sw
    |
    '-- probe complete
```

---

## 29. Device-Managed Resources

The driver uses:

```c
devm_kzalloc()
devm_gpiod_get()
devm_device_add_group()
```

These resources belong to the device.

When the I2C device is removed, the kernel automatically:

- Removes the sysfs files
- Releases GPIO24
- Frees private memory

The remove callback only prints a log message.

---

## 30. I2C Client Data

The driver calls:

```c
i2c_set_clientdata(client, joy);
```

The sysfs callbacks recover the private data with:

```c
i2c_get_clientdata(client);
```

Flow:

```text
struct device
    |
    v
to_i2c_client()
    |
    v
i2c_get_clientdata()
    |
    v
struct rpi_ads1115_joystick
```

---

## 31. Makefile Design

The Makefile builds:

```text
rpi_ads1115_joystick.ko
rpi-ads1115-joystick.dtbo
```

The default target is:

```make
all: modules dtbo
```

Therefore:

```bash
make
```

builds both outputs.

---

## 32. Kernel Module Build

The module is declared with:

```make
obj-m := rpi_ads1115_joystick.o
```

The build command is:

```make
$(MAKE) -C $(KDIR) M=$(PWD) modules
```

The default kernel directory is:

```make
KDIR ?= /lib/modules/$(shell uname -r)/build
```

---

## 33. Device Tree Overlay Build

The Makefile defines:

```make
OVERLAY_SRC  := rpi-ads1115-joystick-overlay.dts
OVERLAY_DTBO := rpi-ads1115-joystick.dtbo
```

The overlay is compiled with:

```bash
dtc -@ -I dts -O dtb \
    -o rpi-ads1115-joystick.dtbo \
    rpi-ads1115-joystick-overlay.dts
```

---

## 34. Build Requirements

Check the running kernel:

```bash
uname -r
```

Check matching kernel headers:

```bash
ls /lib/modules/$(uname -r)/build
```

Check Device Tree Compiler:

```bash
dtc --version
```

Install required tools:

```bash
sudo apt update
sudo apt install device-tree-compiler i2c-tools
```

---

## 35. Enable I2C

Check:

```bash
ls /dev/i2c-1
```

If it does not exist:

```bash
sudo raspi-config
```

Select:

```text
Interface Options
    |
    v
I2C
    |
    v
Enable
```

Reboot if requested.

The overlay also enables:

```dts
&i2c_arm {
    status = "okay";
};
```

---

## 36. Build

Build both outputs:

```bash
make
```

Build only the module:

```bash
make modules
```

Build only the overlay:

```bash
make dtbo
```

Expected files:

```text
rpi_ads1115_joystick.ko
rpi-ads1115-joystick.dtbo
```

---

## 37. Install the Device Tree Overlay

Copy the overlay:

```bash
sudo cp rpi-ads1115-joystick.dtbo /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-ads1115-joystick
```

Reboot:

```bash
sudo reboot
```

---

## 38. Verify the I2C Device

Run:

```bash
sudo i2cdetect -y 1
```

Expected address:

```text
48
```

If the kernel driver already owns the address, the table may show:

```text
UU
```

at `0x48`.

`UU` means the address is in use by a kernel driver.

---

## 39. Load the Driver

After reboot:

```bash
sudo insmod rpi_ads1115_joystick.ko
```

Check:

```bash
lsmod | grep rpi_ads1115_joystick
```

Check logs:

```bash
dmesg | tail -n 40
```

Expected messages:

```text
Raspberry Pi ADS1115 joystick driver probe start
sysfs ready: x_raw, y_raw, sw
Raspberry Pi ADS1115 joystick driver probe done
```

---

## 40. Verify Sysfs Files

Run:

```bash
ls -l /sys/bus/i2c/devices/1-0048/
```

Expected files include:

```text
x_raw
y_raw
sw
```

You can also run:

```bash
find /sys/bus/i2c/devices -name x_raw
```

---

## 41. Read the X Axis

```bash
cat /sys/bus/i2c/devices/1-0048/x_raw
```

Move the joystick left and right and read again.

Expected behavior:

```text
one direction -> lower value
other direction -> higher value
center -> approximately middle voltage
```

---

## 42. Read the Y Axis

```bash
cat /sys/bus/i2c/devices/1-0048/y_raw
```

Move the joystick up and down and read again.

The direction may appear reversed depending on physical orientation.

---

## 43. Read the Push Switch

Released:

```bash
cat /sys/bus/i2c/devices/1-0048/sw
```

Expected:

```text
0
```

Pressed:

```bash
cat /sys/bus/i2c/devices/1-0048/sw
```

Expected:

```text
1
```

---

## 44. Monitor Values Repeatedly

Monitor X:

```bash
watch -n 0.2 cat /sys/bus/i2c/devices/1-0048/x_raw
```

Monitor Y:

```bash
watch -n 0.2 cat /sys/bus/i2c/devices/1-0048/y_raw
```

Monitor the switch:

```bash
watch -n 0.2 cat /sys/bus/i2c/devices/1-0048/sw
```

Each `watch` refresh causes a new sysfs read.

Each `x_raw` or `y_raw` read starts a new ADS1115 conversion.

---

## 45. Read All Values

```bash
while true; do
    X=$(cat /sys/bus/i2c/devices/1-0048/x_raw)
    Y=$(cat /sys/bus/i2c/devices/1-0048/y_raw)
    SW=$(cat /sys/bus/i2c/devices/1-0048/sw)

    echo "X=$X Y=$Y SW=$SW"
    sleep 0.2
done
```

Stop with:

```text
Ctrl+C
```

---

## 46. Expected Center Value

With a 3.3 V joystick supply and ±4.096 V ADC range, center may be around:

```text
13000
```

The exact value depends on:

- Joystick tolerance
- Supply voltage
- ADS1115 accuracy
- Wiring
- Module design

It will not necessarily be exactly half of 32767.

---

## 47. Unload the Driver

Unload:

```bash
sudo rmmod rpi_ads1115_joystick
```

Check:

```bash
lsmod | grep rpi_ads1115_joystick
```

Check logs:

```bash
dmesg | tail
```

Expected:

```text
Raspberry Pi ADS1115 joystick driver removed
```

The sysfs files are removed automatically.

---

## 48. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-ads1115-joystick
```

from:

```text
/boot/firmware/config.txt
```

Then reboot:

```bash
sudo reboot
```

---

## 49. Clean Build Output

Run:

```bash
make clean
```

This removes:

- `rpi_ads1115_joystick.ko`
- Kernel module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-ads1115-joystick.dtbo`

---

## 50. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the module and Device Tree overlay |
| `make all` | Build the module and overlay |
| `make modules` | Build only `rpi_ads1115_joystick.ko` |
| `make dtbo` | Build only `rpi-ads1115-joystick.dtbo` |
| `make clean` | Remove generated build files |

---

## 51. Important APIs

### `module_i2c_driver()`

Registers the I2C driver:

```c
module_i2c_driver(rpi_ads1115_joystick_driver);
```

### `i2c_check_functionality()`

Checks SMBus word support:

```c
i2c_check_functionality(
    client->adapter,
    I2C_FUNC_SMBUS_WORD_DATA
);
```

### `i2c_smbus_write_word_data()`

Writes the ADS1115 configuration register:

```c
i2c_smbus_write_word_data(
    client,
    ADS1115_REG_CONFIG,
    swab16(config)
);
```

### `i2c_smbus_read_word_data()`

Reads the ADS1115 conversion register:

```c
i2c_smbus_read_word_data(
    client,
    ADS1115_REG_CONVERSION
);
```

### `swab16()`

Swaps the two bytes of a 16-bit value:

```c
swab16(value)
```

### `devm_gpiod_get()`

Obtains GPIO24 from Device Tree:

```c
devm_gpiod_get(dev, "sw", GPIOD_IN);
```

### `DEVICE_ATTR_RO()`

Creates a read-only sysfs attribute definition:

```c
DEVICE_ATTR_RO(x_raw);
```

### `devm_device_add_group()`

Registers the attribute group:

```c
devm_device_add_group(
    dev,
    &rpi_ads1115_joystick_attr_group
);
```

### `sysfs_emit()`

Formats output safely for sysfs:

```c
sysfs_emit(buf, "%d\n", value);
```

### `mutex_lock()` and `mutex_unlock()`

Protect the complete conversion sequence:

```c
mutex_lock(&joy->lock);
...
mutex_unlock(&joy->lock);
```

---

## 52. Common Problems

### 52.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

### 52.2 `dtc` is missing

Install:

```bash
sudo apt install device-tree-compiler
```

### 52.3 `/dev/i2c-1` does not exist

Enable I2C through:

```bash
sudo raspi-config
```

### 52.4 Address `0x48` is not detected

Check:

- ADS1115 power
- Common ground
- SDA and SCL wiring
- ADDR connected to GND
- I2C enabled

Run:

```bash
sudo i2cdetect -y 1
```

### 52.5 Probe does not run

Possible causes:

- Overlay not installed
- `dtoverlay=rpi-ads1115-joystick` missing
- No reboot after overlay installation
- Wrong `compatible` string
- Another driver owns address `0x48`

Required string:

```text
zale,rpi-ads1115-joystick
```

### 52.6 `x_raw`, `y_raw`, or `sw` is missing

Check:

```bash
dmesg | tail -n 50
find /sys/bus/i2c/devices -name x_raw
```

Probe may have failed before `devm_device_add_group()`.

### 52.7 `failed to get sw-gpios`

The driver expects:

```text
sw-gpios
```

because it requests:

```c
devm_gpiod_get(dev, "sw", GPIOD_IN);
```

### 52.8 X or Y values look incorrect

Possible causes:

- VRx and VRy swapped
- AIN0 and AIN1 swapped
- No shared ground
- Wrong joystick supply voltage
- I2C errors
- Incorrect byte order
- ADC input outside allowed range

### 52.9 Axis direction is reversed

This can be normal.

The sysfs driver reports raw values only.

Invert in user space if necessary:

```text
inverted = maximum - raw
```

### 52.10 Values are noisy near the center

Analog joystick values naturally contain noise.

Possible improvements:

- Average multiple samples
- Add a dead zone
- Add low-pass filtering
- Improve wiring and grounding
- Use the input-subsystem version with `fuzz` and `flat`

### 52.11 Switch value is reversed

The overlay assumes active low:

```dts
sw-gpios = <&gpio 24 1>;
```

For active-high hardware, use:

```dts
sw-gpios = <&gpio 24 0>;
```

### 52.12 Simultaneous reads are slow

Each axis read waits about 10 ms for a conversion.

The mutex also serializes concurrent reads.

This is expected.

---

## 53. Recommended Study Flow

1. Understand why Raspberry Pi needs an external ADC.
2. Verify ADS1115 and joystick wiring.
3. Confirm the I2C address is `0x48`.
4. Read the Device Tree overlay.
5. Compare the `compatible` strings.
6. Understand `sw-gpios` and active-low logic.
7. Study the ADS1115 configuration bits.
8. Follow one `x_raw` read from sysfs to I2C.
9. Follow one `y_raw` read.
10. Understand why `swab16()` is required.
11. Understand the mutex race that could occur between X and Y reads.
12. Build and install the overlay.
13. Load the module.
14. Read all three sysfs files.
15. Test values while moving and pressing the joystick.
16. Unload and clean the project.

---

## 54. Possible Next Improvements

After understanding this driver, useful extensions include:

- Convert the driver to the Linux input subsystem
- Report `ABS_X`, `ABS_Y`, and `BTN_THUMB`
- Add delayed-work polling
- Add averaging
- Add axis calibration
- Add axis inversion
- Add center-offset correction
- Add a configurable dead zone
- Add scale values in microvolts
- Use the IIO subsystem
- Expose the ADS1115 through IIO channels
- Use the ALERT/RDY pin
- Poll the conversion-ready bit instead of fixed `msleep()`
- Add sysfs documentation
- Add debugfs statistics
- Support AIN2 and AIN3

---

## 55. Key Takeaways

- Raspberry Pi needs ADS1115 to read joystick analog voltages.
- The ADS1115 is an I2C client at address `0x48`.
- Device Tree creates the I2C device.
- The driver binds through `zale,rpi-ads1115-joystick`.
- AIN0 is exposed as `x_raw`.
- AIN1 is exposed as `y_raw`.
- GPIO24 is exposed as `sw`.
- Reading `x_raw` or `y_raw` starts one ADS1115 single-shot conversion.
- The driver waits 10 ms at 128 SPS.
- `swab16()` handles ADS1115 big-endian register data.
- A mutex prevents X and Y conversion sequences from overlapping.
- `DEVICE_ATTR_RO()` creates read-only sysfs attributes.
- `devm_device_add_group()` removes the attributes automatically.
- This version does not create `/dev/input/eventX`.
- The input-subsystem version is the recommended next learning step.
