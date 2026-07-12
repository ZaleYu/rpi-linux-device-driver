# Raspberry Pi ADS1115 Simplified IIO Driver

This project is a beginner-friendly Linux I2C client driver for exposing one ADS1115 analog input through the Industrial I/O subsystem.

The driver exposes ADS1115 AIN0 as one IIO voltage channel.

After the driver is registered successfully, Linux creates files similar to:

```text
/sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
/sys/bus/iio/devices/iio:deviceX/in_voltage0_scale
```

The exact value of `X` is assigned dynamically by the kernel.

Example:

```bash
cat /sys/bus/iio/devices/iio:device0/in_voltage0_raw
cat /sys/bus/iio/devices/iio:device0/in_voltage0_scale
```

This is a simplified educational driver.

It intentionally supports only:

```text
ADS1115 AIN0
Single-ended input
Single-shot conversion
PGA range: ±4.096 V
Data rate: 128 SPS
IIO direct mode
```

---

## 1. Project Purpose

The purpose of this project is to help beginners understand:

- What the Linux Industrial I/O subsystem is
- Why an ADC driver should use IIO instead of creating custom sysfs files
- How Device Tree creates an I2C client at address `0x48`
- How an I2C driver matches a Device Tree `compatible` string
- How `devm_iio_device_alloc()` allocates an IIO device and private data
- How `iio_priv()` retrieves the driver's private structure
- How `struct iio_chan_spec` describes an ADC channel
- How `IIO_CHAN_INFO_RAW` creates `in_voltage0_raw`
- How `IIO_CHAN_INFO_SCALE` creates `in_voltage0_scale`
- How the IIO core calls the driver's `read_raw()` callback
- How one ADS1115 single-shot conversion works
- Why the driver waits approximately 10 ms
- Why swapped SMBus word helpers are used
- How a mutex protects ADC register access
- How the raw ADC value is converted into millivolts
- What `IIO_VAL_INT` means
- What `IIO_VAL_FRACTIONAL_LOG2` means
- What `INDIO_DIRECT_MODE` means
- How device-managed IIO registration simplifies cleanup

---

## 2. Supported Features

This driver supports:

- ADS1115 at I2C address `0x48`
- AIN0 single-ended input
- One IIO voltage channel
- Single-shot conversion mode
- Fixed PGA range of ±4.096 V
- Fixed data rate of 128 samples per second
- Direct sysfs reads
- Raw ADC value
- Scale information

The user-space interfaces are:

```text
in_voltage0_raw
in_voltage0_scale
```

---

## 3. Features Not Implemented

This simplified version does not support:

- AIN1
- AIN2
- AIN3
- Differential input mode
- Programmable gain selection
- Programmable data rate
- Continuous-conversion mode
- ADS1115 ALERT/RDY interrupt
- Triggered capture
- IIO buffers
- High-speed sample streaming
- Runtime channel configuration
- Calibration offset
- Averaging or digital filtering

These are suitable topics for later driver versions.

---

## 4. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- ADS1115 ADC module
- An analog voltage source or analog sensor
- Jumper wires
- Kernel headers matching the running kernel
- Device Tree Compiler (`dtc`)
- `i2c-tools`

Example analog sources include:

- Joystick `VRx`
- KY-013 analog temperature sensor output
- Analog light sensor output
- Potentiometer output

The analog source voltage must remain within the safe range of the ADS1115 and Raspberry Pi power design.

---

## 5. Hardware Connection

### ADS1115 to Raspberry Pi

| ADS1115 pin | Raspberry Pi connection | Physical pin |
|---|---|---:|
| `VDD` | 3.3 V | Pin 1 or Pin 17 |
| `GND` | Ground | Any GND pin |
| `SDA` | GPIO2 / SDA1 | Pin 3 |
| `SCL` | GPIO3 / SCL1 | Pin 5 |
| `ADDR` | Ground | Selects address `0x48` |
| `ALERT/RDY` | Not connected | Not used |

### Analog Source

```text
Analog source output -> ADS1115 AIN0
Analog source ground -> Raspberry Pi / ADS1115 ground
```

All connected devices must share a common ground.

Important:

```text
Do not apply a voltage higher than the ADS1115 supply voltage to AIN0.
```

---

## 6. Why ADS1115 Is Needed

Raspberry Pi does not provide normal general-purpose analog input channels.

An analog sensor produces a voltage, but the CPU needs a digital number.

The ADS1115 performs this conversion:

```text
Analog voltage
    |
    v
ADS1115 ADC
    |
    v
Signed 16-bit conversion value
    |
    v
Linux IIO driver
    |
    v
in_voltage0_raw
```

The IIO subsystem also provides scale information so user space can convert the raw number into a physical voltage.

---

## 7. ADS1115 I2C Address

This project connects:

```text
ADDR -> GND
```

Therefore:

```text
ADS1115 I2C address = 0x48
```

The Device Tree node uses:

```dts
ads1115_iio: ads1115-iio@48 {
    compatible = "zale,rpi-ads1115-iio";
    reg = <0x48>;
};
```

On I2C bus 1, Linux normally represents this I2C client as:

```text
1-0048
```

---

## 8. Project Files

Recommended project structure:

```text
rpi_ads1115_iio/
├── rpi_ads1115_iio.c
├── rpi-ads1115-iio-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_ads1115_iio_flow.png
```

| File | Description |
|---|---|
| `rpi_ads1115_iio.c` | Simplified ADS1115 IIO driver |
| `rpi-ads1115-iio-overlay.dts` | Device Tree overlay for the ADS1115 I2C client |
| `Makefile` | Builds the kernel module and overlay |
| `README.md` | This document |
| `docs/rpi_ads1115_iio_flow.png` | Driver architecture and raw-read flow |

---

## 9. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_ads1115_iio.ko
rpi-ads1115-iio.dtbo
```

### Kernel module

```text
rpi_ads1115_iio.ko
```

Contains:

- I2C client driver
- ADS1115 register access
- IIO channel description
- IIO `read_raw()` implementation
- Raw and scale support

### Device Tree overlay

```text
rpi-ads1115-iio.dtbo
```

Describes:

- I2C bus activation
- ADS1115 address `0x48`
- Driver-compatible string

---

## 10. Driver Architecture

The complete raw-data path is:

```text
Analog Sensor
    |
    v
ADS1115 AIN0
    |
    v
I2C Client at 0x48
    |
    v
rpi_ads1115_iio_read_raw()
    |
    v
rpi_ads1115_iio_read_ain0()
    |
    | write configuration register
    | wait for conversion
    | read conversion register
    v
Raw ADC value
    |
    v
Linux IIO Core
    |
    v
in_voltage0_raw
```

The scale path is:

```text
User reads in_voltage0_scale
    |
    v
IIO core calls read_raw()
    |
    v
Driver returns 4096 / 2^15 mV per count
    |
    v
User space receives scale
```

The complete project flow is shown below:

![Raspberry Pi ADS1115 IIO Flow](docs/rpi_ads1115_iio_flow.png)

---

## 11. Why Use the IIO Subsystem?

IIO is the standard Linux subsystem for devices such as:

- ADCs
- DACs
- Accelerometers
- Gyroscopes
- Magnetometers
- Light sensors
- Pressure sensors
- Analog measurement devices

Using IIO provides standard naming and behavior.

Instead of inventing custom files such as:

```text
adc_value
voltage
sensor_raw
```

the driver exposes:

```text
in_voltage0_raw
in_voltage0_scale
```

This makes the interface more consistent with other Linux sensor and ADC drivers.

---

## 12. Device Tree Overlay

The overlay targets the Raspberry Pi I2C bus:

```dts
fragment@0 {
    target = <&i2c_arm>;

    __overlay__ {
        status = "okay";

        #address-cells = <1>;
        #size-cells = <0>;

        ads1115_iio: ads1115-iio@48 {
            compatible = "zale,rpi-ads1115-iio";
            reg = <0x48>;
            status = "okay";
        };
    };
};
```

The overlay enables the bus and creates one I2C client.

No extra channel properties are required because this simplified driver uses fixed settings.

---

## 13. Device Tree Matching

The overlay contains:

```dts
compatible = "zale,rpi-ads1115-iio";
```

The driver contains:

```c
static const struct of_device_id rpi_ads1115_iio_of_match[] = {
    {
        .compatible = "zale,rpi-ads1115-iio",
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
rpi_ads1115_iio_probe()
```

The strings must match exactly.

---

## 14. Why This Is an I2C Client Driver

The ADS1115 is physically attached to the Raspberry Pi I2C bus.

The driver registers:

```c
static struct i2c_driver rpi_ads1115_iio_driver = {
    .driver = {
        .name = "rpi_ads1115_iio",
        .of_match_table = rpi_ads1115_iio_of_match,
    },
    .probe = rpi_ads1115_iio_probe,
    .remove = rpi_ads1115_iio_remove,
    .id_table = rpi_ads1115_iio_id,
};
```

The module uses:

```c
module_i2c_driver(rpi_ads1115_iio_driver);
```

When the I2C core finds the matching Device Tree node, it calls the probe function.

---

## 15. ADS1115 Registers

The driver uses two registers:

| Register | Address | Purpose |
|---|---:|---|
| Conversion register | `0x00` | Contains the latest ADC result |
| Configuration register | `0x01` | Selects AIN0 and starts conversion |

Definitions:

```c
#define ADS1115_REG_CONVERSION  0x00
#define ADS1115_REG_CONFIG      0x01
```

---

## 16. Fixed ADS1115 Configuration

The driver uses:

```c
#define ADS1115_CONFIG_AIN0_SINGLE  0xC383
```

The configuration means:

| Field | Setting |
|---|---|
| OS | Start one conversion |
| MUX | AIN0 single-ended |
| PGA | ±4.096 V |
| MODE | Single-shot |
| Data rate | 128 SPS |
| Comparator | Disabled |

This version uses one fixed configuration value to keep the example easy to follow.

---

## 17. Single-Shot Conversion Flow

Reading AIN0 performs:

```text
Write 0xC383 to config register
    |
    v
Start one conversion
    |
    v
Wait 10 ms
    |
    v
Read conversion register
    |
    v
Interpret result as signed 16-bit
    |
    v
Clamp negative value to zero
    |
    v
Return raw value
```

The function is:

```c
rpi_ads1115_iio_read_ain0()
```

---

## 18. Why the Driver Waits 10 ms

The ADS1115 is configured for:

```text
128 samples per second
```

One conversion requires approximately:

```text
1 / 128 second = 7.8125 ms
```

The driver uses:

```c
msleep(10);
```

This simple delay gives the conversion enough time to complete.

A more advanced driver could check the conversion-ready bit instead of using a fixed delay.

---

## 19. Swapped SMBus Word Helpers

ADS1115 register values are transferred most-significant byte first.

The driver uses:

```c
i2c_smbus_write_word_swapped()
i2c_smbus_read_word_swapped()
```

These helpers handle the byte-order difference for 16-bit register values.

Write example:

```c
i2c_smbus_write_word_swapped(
    client,
    ADS1115_REG_CONFIG,
    ADS1115_CONFIG_AIN0_SINGLE
);
```

Read example:

```c
i2c_smbus_read_word_swapped(
    client,
    ADS1115_REG_CONVERSION
);
```

This version therefore does not call `swab16()` directly.

---

## 20. Raw ADC Value

The ADS1115 conversion register is signed 16-bit.

In single-ended mode, the normal useful range is:

```text
0 to 32767
```

The driver converts the read result to:

```c
s16 raw;
```

If the value is negative, this simplified example clamps it to:

```text
0
```

A negative value is not normally expected for a valid single-ended input.

---

## 21. ADS1115 Scale

The fixed PGA range is:

```text
±4.096 V
```

For positive single-ended input:

```text
4096 mV / 32768 counts
```

Therefore:

```text
scale = 0.125 mV per count
```

Equivalent:

```text
125 µV per count
```

---

## 22. Voltage Calculation

User space can calculate voltage with:

```text
voltage_mV = raw × scale
```

For this driver:

```text
voltage_mV = raw × 4096 / 32768
```

Equivalent:

```text
voltage_mV = raw × 0.125
```

Example:

```text
raw = 13200
```

Then:

```text
voltage_mV = 13200 × 0.125
           = 1650 mV
```

So:

```text
voltage = 1.65 V
```

---

## 23. IIO Device Allocation

The driver calls:

```c
indio_dev = devm_iio_device_alloc(dev, sizeof(*ads));
```

This allocates:

```text
struct iio_dev
+
private driver data
```

Conceptual memory layout:

```text
+----------------------------+
| struct iio_dev             |
+----------------------------+
| struct rpi_ads1115_iio     |
+----------------------------+
```

The private data is retrieved with:

```c
ads = iio_priv(indio_dev);
```

---

## 24. Private Driver Data

The private structure is:

```c
struct rpi_ads1115_iio {
    struct device *dev;
    struct i2c_client *client;
    struct mutex lock;
};
```

| Member | Purpose |
|---|---|
| `dev` | Device used for logging |
| `client` | ADS1115 I2C client |
| `lock` | Protects conversion-register operations |

---

## 25. Why a Mutex Is Used

A raw read contains several dependent steps:

```text
write configuration
wait
read conversion result
```

These steps should not overlap with another read.

The driver uses:

```c
mutex_lock(&ads->lock);
...
mutex_unlock(&ads->lock);
```

Even though this driver exposes only AIN0, the mutex is still good design.

It also makes future multi-channel expansion safer.

---

## 26. IIO Channel Specification

The driver defines one channel:

```c
static const struct iio_chan_spec rpi_ads1115_iio_channels[] = {
    {
        .type = IIO_VOLTAGE,
        .indexed = 1,
        .channel = 0,
        .info_mask_separate =
            BIT(IIO_CHAN_INFO_RAW) |
            BIT(IIO_CHAN_INFO_SCALE),
    },
};
```

Meaning:

| Field | Meaning |
|---|---|
| `IIO_VOLTAGE` | This is a voltage channel |
| `indexed = 1` | Include channel number in attribute name |
| `channel = 0` | Channel index is zero |
| RAW | Expose raw conversion value |
| SCALE | Expose conversion scale |

---

## 27. How Sysfs Names Are Generated

Because the channel is:

```text
type = IIO_VOLTAGE
indexed = 1
channel = 0
```

IIO creates names beginning with:

```text
in_voltage0
```

The information masks add:

```text
_raw
_scale
```

Final attributes:

```text
in_voltage0_raw
in_voltage0_scale
```

The driver does not manually create these filenames.

The IIO core generates them from the channel description.

---

## 28. IIO `read_raw()` Callback

The driver registers:

```c
static const struct iio_info rpi_ads1115_iio_info = {
    .read_raw = rpi_ads1115_iio_read_raw,
};
```

When user space reads an IIO attribute, the IIO core calls:

```c
rpi_ads1115_iio_read_raw()
```

The `mask` parameter identifies the requested information.

Possible masks in this driver:

```text
IIO_CHAN_INFO_RAW
IIO_CHAN_INFO_SCALE
```

---

## 29. Raw Read Path

When user space reads:

```text
in_voltage0_raw
```

the IIO core calls:

```c
read_raw(..., IIO_CHAN_INFO_RAW)
```

The driver:

1. Locks the mutex.
2. Starts an ADS1115 conversion.
3. Waits 10 ms.
4. Reads the conversion result.
5. Unlocks the mutex.
6. Stores the result in `*val`.
7. Returns `IIO_VAL_INT`.

Code concept:

```c
*val = raw;
return IIO_VAL_INT;
```

---

## 30. What `IIO_VAL_INT` Means

For a raw value, the driver returns:

```c
IIO_VAL_INT
```

This tells the IIO core:

```text
The result is one integer stored in *val.
```

Example:

```text
*val = 13200
```

The sysfs output becomes:

```text
13200
```

---

## 31. Scale Read Path

When user space reads:

```text
in_voltage0_scale
```

the driver sets:

```c
*val = 4096;
*val2 = 15;
return IIO_VAL_FRACTIONAL_LOG2;
```

This represents:

```text
4096 / 2^15
```

in millivolts per count.

---

## 32. What `IIO_VAL_FRACTIONAL_LOG2` Means

`IIO_VAL_FRACTIONAL_LOG2` tells the IIO core:

```text
value = val / 2^val2
```

For this driver:

```text
value = 4096 / 2^15
      = 4096 / 32768
      = 0.125
```

Therefore:

```text
scale = 0.125 mV/count
```

The exact text formatting shown by sysfs is handled by the IIO core.

---

## 33. `INDIO_DIRECT_MODE`

The driver sets:

```c
indio_dev->modes = INDIO_DIRECT_MODE;
```

This means the driver supports direct, on-demand reads.

User space reads one attribute:

```text
in_voltage0_raw
```

and the driver performs one conversion.

This version does not support buffered or triggered acquisition.

---

## 34. IIO Device Registration

The driver fills:

```c
indio_dev->name = "rpi_ads1115_iio";
indio_dev->info = &rpi_ads1115_iio_info;
indio_dev->modes = INDIO_DIRECT_MODE;
indio_dev->channels = rpi_ads1115_iio_channels;
indio_dev->num_channels =
    ARRAY_SIZE(rpi_ads1115_iio_channels);
```

It then registers the device with:

```c
devm_iio_device_register(dev, indio_dev);
```

After registration, Linux creates:

```text
/sys/bus/iio/devices/iio:deviceX/
```

---

## 35. Probe Flow

The complete probe flow is:

```text
rpi_ads1115_iio_probe()
    |
    |-- check SMBus word-data support
    |
    |-- devm_iio_device_alloc()
    |-- iio_priv()
    |-- initialize private data
    |-- mutex_init()
    |-- i2c_set_clientdata()
    |
    |-- configure iio_dev
    |      |
    |      +-- name
    |      +-- info
    |      +-- direct mode
    |      +-- channel table
    |      '-- number of channels
    |
    '-- devm_iio_device_register()
```

---

## 36. Device-Managed Cleanup

The driver uses:

```c
devm_iio_device_alloc()
devm_iio_device_register()
```

When the I2C device is removed, the kernel automatically:

- Unregisters the IIO device
- Removes IIO sysfs files
- Releases the allocated IIO device
- Releases private data

The remove callback only prints a log message.

---

## 37. Makefile Design

The Makefile builds:

```text
rpi_ads1115_iio.ko
rpi-ads1115-iio.dtbo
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

## 38. Kernel Module Build

The module is declared with:

```make
obj-m := rpi_ads1115_iio.o
```

The external module command is:

```make
$(MAKE) -C $(KDIR) M=$(PWD) modules
```

The default kernel build path is:

```make
KDIR ?= /lib/modules/$(shell uname -r)/build
```

---

## 39. Device Tree Overlay Build

The Makefile defines:

```make
OVERLAY_SRC  := rpi-ads1115-iio-overlay.dts
OVERLAY_DTBO := rpi-ads1115-iio.dtbo
```

The overlay is compiled with:

```bash
dtc -@ -I dts -O dtb \
    -o rpi-ads1115-iio.dtbo \
    rpi-ads1115-iio-overlay.dts
```

---

## 40. Build Requirements

Check the running kernel:

```bash
uname -r
```

Check kernel headers:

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

## 41. Enable I2C

Check:

```bash
ls /dev/i2c-1
```

If it is missing:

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

The overlay also sets the I2C bus status to:

```dts
status = "okay";
```

---

## 42. Build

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
rpi_ads1115_iio.ko
rpi-ads1115-iio.dtbo
```

---

## 43. Install the Device Tree Overlay

Copy the overlay:

```bash
sudo cp rpi-ads1115-iio.dtbo /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-ads1115-iio
```

Reboot:

```bash
sudo reboot
```

---

## 44. Verify the I2C Device

Run:

```bash
sudo i2cdetect -y 1
```

Expected address:

```text
48
```

If a kernel driver already owns the address, the table may show:

```text
UU
```

at `0x48`.

---

## 45. Load the Driver

Run:

```bash
sudo insmod rpi_ads1115_iio.ko
```

Check:

```bash
lsmod | grep rpi_ads1115_iio
```

Check logs:

```bash
dmesg | tail -n 40
```

Expected messages:

```text
Raspberry Pi ADS1115 IIO driver probe start
registering IIO device
```

---

## 46. Find the IIO Device

List IIO devices:

```bash
ls -l /sys/bus/iio/devices/
```

Possible output:

```text
iio:device0
iio:device1
```

Read each device name:

```bash
cat /sys/bus/iio/devices/iio:device0/name
```

Look for:

```text
rpi_ads1115_iio
```

A convenient search command is:

```bash
for d in /sys/bus/iio/devices/iio:device*; do
    echo "$d: $(cat "$d/name" 2>/dev/null)"
done
```

---

## 47. Read the Raw Value

After identifying the correct device:

```bash
cat /sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
```

Example:

```text
13200
```

Each read starts one new ADS1115 conversion.

---

## 48. Read the Scale

Run:

```bash
cat /sys/bus/iio/devices/iio:deviceX/in_voltage0_scale
```

This represents:

```text
0.125 mV per count
```

The IIO core decides the exact text formatting.

---

## 49. Calculate Voltage in Shell

Example:

```bash
RAW=$(cat /sys/bus/iio/devices/iio:deviceX/in_voltage0_raw)

awk -v raw="$RAW" \
    'BEGIN {
        mv = raw * 4096 / 32768;
        printf "raw=%d voltage=%.3f mV voltage=%.6f V\n",
               raw, mv, mv / 1000;
    }'
```

For:

```text
raw = 13200
```

the result is approximately:

```text
1650 mV
1.65 V
```

---

## 50. Monitor the Analog Input

Run:

```bash
watch -n 0.2 \
    cat /sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
```

Each refresh performs another single-shot conversion.

You can connect a joystick axis or potentiometer and observe the value change.

---

## 51. Unload the Driver

Run:

```bash
sudo rmmod rpi_ads1115_iio
```

Check:

```bash
lsmod | grep rpi_ads1115_iio
```

Check logs:

```bash
dmesg | tail
```

Expected:

```text
Raspberry Pi ADS1115 IIO driver removed
```

The IIO device directory is removed automatically.

---

## 52. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-ads1115-iio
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

## 53. Clean Build Output

Run:

```bash
make clean
```

This removes:

- `rpi_ads1115_iio.ko`
- Kernel module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-ads1115-iio.dtbo`

---

## 54. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the module and Device Tree overlay |
| `make all` | Build both outputs |
| `make modules` | Build only `rpi_ads1115_iio.ko` |
| `make dtbo` | Build only `rpi-ads1115-iio.dtbo` |
| `make clean` | Remove generated build files |

---

## 55. Important APIs

### `module_i2c_driver()`

Registers the I2C driver:

```c
module_i2c_driver(rpi_ads1115_iio_driver);
```

### `devm_iio_device_alloc()`

Allocates the IIO device and private data:

```c
devm_iio_device_alloc(dev, sizeof(*ads));
```

### `iio_priv()`

Returns the private data area:

```c
ads = iio_priv(indio_dev);
```

### `devm_iio_device_register()`

Registers the IIO device:

```c
devm_iio_device_register(dev, indio_dev);
```

### `i2c_check_functionality()`

Checks SMBus word-data support.

### `i2c_smbus_write_word_swapped()`

Writes a 16-bit ADS1115 register with byte swapping.

### `i2c_smbus_read_word_swapped()`

Reads a 16-bit ADS1115 register with byte swapping.

### `input_chan_spec`

Describes the voltage channel and supported information.

### `IIO_CHAN_INFO_RAW`

Requests the raw ADC conversion value.

### `IIO_CHAN_INFO_SCALE`

Requests the scale used for physical-value conversion.

### `IIO_VAL_INT`

Indicates that the returned result is one integer.

### `IIO_VAL_FRACTIONAL_LOG2`

Represents:

```text
val / 2^val2
```

### `INDIO_DIRECT_MODE`

Indicates direct, on-demand reads without an IIO buffer.

---

## 56. Common Problems

### 56.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

### 56.2 `dtc` is missing

Install:

```bash
sudo apt install device-tree-compiler
```

### 56.3 `/dev/i2c-1` does not exist

Enable I2C through:

```bash
sudo raspi-config
```

### 56.4 ADS1115 address `0x48` is not detected

Check:

- VDD is connected to 3.3 V
- Ground is shared
- SDA and SCL are correct
- ADDR is connected to ground
- I2C is enabled

Run:

```bash
sudo i2cdetect -y 1
```

### 56.5 Probe does not run

Possible causes:

- Overlay was not installed
- `dtoverlay=rpi-ads1115-iio` is missing
- The board was not rebooted
- The compatible string does not match
- Another driver already owns address `0x48`

Required string:

```text
zale,rpi-ads1115-iio
```

### 56.6 No `iio:deviceX` appears

Check:

```bash
dmesg | tail -n 50
ls /sys/bus/iio/devices/
```

Probe may have failed before IIO registration.

### 56.7 The raw value is always zero

Possible causes:

- AIN0 is not connected
- Analog source ground is not shared
- Source voltage is zero
- I2C communication failed
- Input value became negative and was clamped to zero

### 56.8 Raw value is incorrect

Possible causes:

- Wrong AIN pin
- Incorrect wiring
- Supply voltage instability
- Analog input exceeds the allowed range
- Another driver is configuring the ADS1115
- Byte-order handling is wrong

### 56.9 Scale output looks unusual

The IIO core formats `IIO_VAL_FRACTIONAL_LOG2`.

The driver conceptually returns:

```text
4096 / 2^15 mV/count
```

which equals:

```text
0.125 mV/count
```

### 56.10 Value changes slowly

Each raw read waits about 10 ms for a single-shot conversion.

This is expected.

### 56.11 Only `in_voltage0_*` exists

This is expected.

The driver intentionally supports only AIN0.

### 56.12 No `/dev/iio:deviceX` data stream exists

This driver uses direct mode only.

It does not implement buffered IIO capture.

---

## 57. Recommended Study Flow

1. Understand why an external ADC is needed.
2. Verify ADS1115 wiring and address `0x48`.
3. Read the Device Tree overlay.
4. Compare the `compatible` strings.
5. Study the fixed ADS1115 configuration value.
6. Follow one single-shot conversion.
7. Understand swapped SMBus word access.
8. Study the scale calculation.
9. Understand `struct iio_chan_spec`.
10. Trace how RAW and SCALE create sysfs attributes.
11. Understand `read_raw()` and its mask parameter.
12. Understand `IIO_VAL_INT`.
13. Understand `IIO_VAL_FRACTIONAL_LOG2`.
14. Build and install the overlay.
15. Load the module.
16. Find the correct IIO device.
17. Read raw and scale.
18. Convert raw into millivolts.
19. Unload and clean the project.

---

## 58. Possible Next Improvements

After understanding this driver, useful extensions include:

- Add AIN1, AIN2, and AIN3
- Add differential channels
- Make PGA configurable
- Make sample rate configurable
- Add continuous-conversion mode
- Poll the conversion-ready bit
- Use ALERT/RDY interrupt
- Add IIO triggered buffers
- Add high-speed sample capture
- Add oversampling and averaging
- Add calibration offset
- Add scale configuration
- Add Device Tree channel properties
- Add IIO event support
- Connect a hwmon consumer
- Compare this simplified driver with the upstream ADS1015/ADS1115 IIO driver

---

## 59. Key Takeaways

- ADS1115 provides analog input for Raspberry Pi.
- The device is an I2C client at address `0x48`.
- Device Tree creates the client and binds it to the driver.
- The driver registers one IIO voltage channel.
- The channel produces `in_voltage0_raw` and `in_voltage0_scale`.
- Reading raw starts one ADS1115 single-shot conversion.
- The driver waits 10 ms at 128 SPS.
- Swapped SMBus helpers handle ADS1115 byte order.
- The PGA range is fixed at ±4.096 V.
- The scale is 0.125 mV per count.
- `IIO_VAL_INT` returns the raw integer.
- `IIO_VAL_FRACTIONAL_LOG2` returns the scale as `4096 / 2^15`.
- `INDIO_DIRECT_MODE` means on-demand reads without buffering.
- A mutex protects the conversion sequence.
- Device-managed IIO APIs simplify cleanup.
- This simplified version supports only AIN0.
