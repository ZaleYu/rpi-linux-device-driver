# Raspberry Pi ADS1115 Simplified Hwmon Driver

This project is a beginner-friendly Linux I2C client driver that exposes one ADS1115 analog input through the Linux hardware monitoring subsystem.

The driver exposes ADS1115 AIN0 as one voltage input.

After registration, Linux creates a hwmon device similar to:

```text
/sys/class/hwmon/hwmonX/
```

The main files are:

```text
/sys/class/hwmon/hwmonX/name
/sys/class/hwmon/hwmonX/in0_label
/sys/class/hwmon/hwmonX/in0_input
```

Expected values:

```text
name:
    rpi_ads1115_hwmon

in0_label:
    ads1115_ain0

in0_input:
    voltage in millivolts
```

Example:

```bash
cat /sys/class/hwmon/hwmonX/name
cat /sys/class/hwmon/hwmonX/in0_label
cat /sys/class/hwmon/hwmonX/in0_input
```

---

## 1. Project Purpose

The purpose of this project is to help beginners understand:

- What the Linux hwmon subsystem is
- When hwmon is appropriate for voltage monitoring
- How Device Tree creates an I2C client at address `0x48`
- How an I2C driver matches a Device Tree `compatible` string
- How the ADS1115 configuration register works
- How one AIN0 single-shot conversion is performed
- Why the driver waits approximately 10 ms
- Why swapped SMBus word helpers are used
- How the raw ADC value is converted into millivolts
- Why hwmon voltage input uses millivolts
- How `HWMON_CHANNEL_INFO()` creates channel attributes
- How `is_visible()`, `read()`, and `read_string()` work
- How `in0_input` and `in0_label` are generated
- How `devm_hwmon_device_register_with_info()` registers the hwmon device
- Why a mutex protects the conversion sequence
- How device-managed APIs simplify cleanup
- How to build and install the kernel module and Device Tree overlay

This is a simplified educational driver.

---

## 2. Supported Features

This driver supports:

- ADS1115 at I2C address `0x48`
- AIN0 single-ended input
- One voltage-monitoring channel
- Single-shot conversion mode
- Fixed PGA range of ±4.096 V
- Fixed data rate of 128 samples per second
- Read-only `in0_input`
- Read-only `in0_label`
- Voltage output in millivolts

The driver does not expose the raw ADC count directly.

Instead, it converts the raw count into millivolts before returning the value through hwmon.

---

## 3. Features Not Implemented

This simplified version does not support:

- AIN1
- AIN2
- AIN3
- Differential inputs
- Programmable gain
- Programmable sample rate
- Continuous conversion mode
- ALERT/RDY interrupt
- Averaging
- Filtering
- Alarm limits
- Minimum and maximum history
- Writable thresholds
- Runtime channel configuration

These are suitable topics for later versions.

---

## 4. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- ADS1115 ADC module
- Analog voltage source or analog sensor
- Jumper wires
- Kernel headers matching the running kernel
- Device Tree Compiler (`dtc`)
- `i2c-tools`

Example analog sources include:

- Joystick `VRx`
- Potentiometer
- Analog temperature sensor
- Analog light sensor
- Other 0 V to 3.3 V sensor outputs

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

### Analog Input

```text
Analog source output -> ADS1115 AIN0
Analog source ground -> Raspberry Pi / ADS1115 ground
```

Important:

```text
All devices must share the same ground.
Do not apply a voltage above the ADS1115 supply voltage to AIN0.
```

---

## 6. Why ADS1115 Is Needed

Raspberry Pi does not provide general-purpose analog input channels.

An analog sensor produces a voltage, but Linux needs a digital value.

The ADS1115 performs the conversion:

```text
Analog voltage
    |
    v
ADS1115 ADC
    |
    v
Signed 16-bit ADC result
    |
    v
Linux driver
    |
    v
Voltage in millivolts
    |
    v
hwmon in0_input
```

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
ads1115_hwmon: ads1115-hwmon@48 {
    compatible = "zale,rpi-ads1115-hwmon";
    reg = <0x48>;
    status = "okay";
};
```

On I2C bus 1, Linux normally represents the client as:

```text
1-0048
```

---

## 8. Project Files

Recommended project structure:

```text
rpi_ads1115_hwmon/
├── rpi_ads1115_hwmon.c
├── rpi-ads1115-hwmon-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_ads1115_hwmon_flow.png
```

| File | Description |
|---|---|
| `rpi_ads1115_hwmon.c` | ADS1115 I2C and hwmon driver |
| `rpi-ads1115-hwmon-overlay.dts` | Device Tree overlay |
| `Makefile` | Builds the module and overlay |
| `README.md` | This document |
| `docs/rpi_ads1115_hwmon_flow.png` | Architecture and read-flow diagram |

---

## 9. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_ads1115_hwmon.ko
rpi-ads1115-hwmon.dtbo
```

### Kernel module

```text
rpi_ads1115_hwmon.ko
```

Contains:

- I2C client driver
- ADS1115 register access
- Raw-to-millivolt conversion
- hwmon channel definition
- hwmon callback implementation

### Device Tree overlay

```text
rpi-ads1115-hwmon.dtbo
```

Describes:

- Raspberry Pi I2C bus
- ADS1115 address `0x48`
- Driver-compatible string

---

## 10. Driver Architecture

The complete voltage-read path is:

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
User reads in0_input
    |
    v
hwmon core
    |
    v
rpi_ads1115_hwmon_read()
    |
    v
rpi_ads1115_hwmon_read_mv()
    |
    v
Start ADS1115 single-shot conversion
    |
    v
Wait 10 ms
    |
    v
Read raw ADC value
    |
    v
Convert raw value to millivolts
    |
    v
Return through /sys/class/hwmon/hwmonX/in0_input
```

The complete project flow is shown below:

![Raspberry Pi ADS1115 Hwmon Flow](docs/rpi_ads1115_hwmon_flow.png)

---

## 11. Why Use the Hwmon Subsystem?

The hwmon subsystem provides standard interfaces for hardware-monitoring data such as:

- Voltage
- Temperature
- Current
- Power
- Fan speed
- PWM
- Alarm status

This project exposes ADS1115 AIN0 as a monitored voltage input.

Instead of creating custom files such as:

```text
voltage
adc_mv
sensor_value
```

the driver uses the standard hwmon name:

```text
in0_input
```

This makes the interface consistent with other Linux hardware-monitoring drivers.

---

## 12. Hwmon Versus IIO

Both hwmon and IIO can represent sensor-related data, but they serve different purposes.

### Hwmon

Best for:

- System monitoring
- Slowly changing values
- Voltages
- Temperatures
- Fan speed
- Power rails
- Standard monitoring tools

Typical interface:

```text
/sys/class/hwmon/hwmonX/
```

### IIO

Best for:

- ADCs and DACs
- Motion sensors
- High-rate sampling
- Triggered acquisition
- Buffered data
- Raw and scale information

Typical interface:

```text
/sys/bus/iio/devices/iio:deviceX/
```

This hwmon example converts AIN0 into a ready-to-use millivolt value.

The earlier IIO example exposes raw and scale separately.

---

## 13. Device Tree Overlay

The overlay targets the Raspberry Pi I2C bus:

```dts
fragment@0 {
    target = <&i2c_arm>;

    __overlay__ {
        status = "okay";

        #address-cells = <1>;
        #size-cells = <0>;

        ads1115_hwmon: ads1115-hwmon@48 {
            compatible = "zale,rpi-ads1115-hwmon";
            reg = <0x48>;
            status = "okay";
        };
    };
};
```

No extra configuration properties are required because this simplified driver uses fixed settings.

---

## 14. Device Tree Matching

The overlay contains:

```dts
compatible = "zale,rpi-ads1115-hwmon";
```

The driver match table contains:

```c
static const struct of_device_id rpi_ads1115_hwmon_of_match[] = {
    {
        .compatible = "zale,rpi-ads1115-hwmon",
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
rpi_ads1115_hwmon_probe()
```

The strings must match exactly.

---

## 15. Why This Is an I2C Client Driver

The ADS1115 is physically connected to the Raspberry Pi I2C bus.

The driver registers:

```c
static struct i2c_driver rpi_ads1115_hwmon_driver = {
    .driver = {
        .name = "rpi_ads1115_hwmon",
        .of_match_table = rpi_ads1115_hwmon_of_match,
    },
    .probe = rpi_ads1115_hwmon_probe,
    .remove = rpi_ads1115_hwmon_remove,
    .id_table = rpi_ads1115_hwmon_id,
};
```

The module uses:

```c
module_i2c_driver(rpi_ads1115_hwmon_driver);
```

When the I2C core finds the matching client, it calls the probe function.

---

## 16. ADS1115 Registers

The driver uses:

| Register | Address | Purpose |
|---|---:|---|
| Conversion register | `0x00` | Contains the ADC result |
| Configuration register | `0x01` | Starts conversion and selects settings |

Definitions:

```c
#define ADS1115_REG_CONVERSION  0x00
#define ADS1115_REG_CONFIG      0x01
```

---

## 17. Fixed ADS1115 Configuration

The driver uses:

```c
#define ADS1115_CONFIG_AIN0_SINGLE  0xC383
```

This value means:

| Field | Setting |
|---|---|
| OS | Start one conversion |
| MUX | AIN0 single-ended |
| PGA | ±4.096 V |
| MODE | Single-shot |
| Data rate | 128 SPS |
| Comparator | Disabled |

Binary form:

```text
1100 0011 1000 0011
```

Hexadecimal:

```text
0xC383
```

---

## 18. Single-Shot Conversion Flow

Reading `in0_input` causes one complete conversion:

```text
Write 0xC383 to configuration register
    |
    v
Start single-shot conversion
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
Convert to millivolts
```

The low-level function is:

```c
rpi_ads1115_hwmon_read_raw_ain0()
```

---

## 19. Why the Driver Waits 10 ms

The ADS1115 is configured for:

```text
128 samples per second
```

One conversion takes:

```text
1 / 128 second
= 7.8125 ms
```

The driver waits:

```c
msleep(10);
```

This is a simple educational implementation.

A more advanced driver could poll the conversion-ready status or use the ALERT/RDY pin.

---

## 20. Swapped SMBus Word Helpers

ADS1115 register data is transferred most-significant byte first.

The driver uses:

```c
i2c_smbus_write_word_swapped()
i2c_smbus_read_word_swapped()
```

These helpers handle the byte-order difference for 16-bit ADS1115 registers.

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

---

## 21. Raw ADC Range

The ADS1115 conversion register is signed 16-bit.

For this single-ended configuration, the useful range is normally:

```text
0 to 32767
```

The driver stores the result as:

```c
s16 raw;
```

If the result is negative, the simplified driver clamps it to:

```text
0
```

---

## 22. Raw-to-Millivolt Conversion

The driver uses:

```c
#define ADS1115_FULL_SCALE_MV  4096
#define ADS1115_ADC_COUNTS     32768
```

Conversion formula:

```text
voltage_mV = raw × 4096 / 32768
```

Equivalent scale:

```text
0.125 mV per ADC count
```

or:

```text
125 µV per ADC count
```

---

## 23. Conversion Example

If:

```text
raw = 13200
```

then:

```text
voltage_mV = 13200 × 4096 / 32768
           = 1650 mV
```

Therefore:

```text
voltage = 1.65 V
```

The driver returns:

```text
1650
```

through:

```text
in0_input
```

Because hwmon voltage input uses millivolts.

---

## 24. Integer Arithmetic

The conversion function is:

```c
static long rpi_ads1115_raw_to_mv(int raw)
{
    return raw * 4096 / 32768;
}
```

This uses integer arithmetic.

Therefore, fractional millivolts are discarded.

Example:

```text
Calculated value = 1650.75 mV
Returned value   = 1650 mV
```

This is normally acceptable for a simple hwmon interface.

---

## 25. Why a Mutex Is Used

One conversion contains dependent steps:

```text
write configuration
wait
read conversion result
```

The driver protects this sequence with:

```c
mutex_lock(&ads->lock);
...
mutex_unlock(&ads->lock);
```

Even though this version exposes only AIN0, the mutex:

- Prevents overlapping reads
- Protects future multi-channel expansion
- Keeps the register transaction consistent

---

## 26. Private Driver Data

The private structure is:

```c
struct rpi_ads1115_hwmon {
    struct device *dev;
    struct i2c_client *client;
    struct mutex lock;
};
```

| Member | Purpose |
|---|---|
| `dev` | Device used for logging |
| `client` | ADS1115 I2C client |
| `lock` | Protects conversion operations |

The driver allocates it with:

```c
devm_kzalloc()
```

---

## 27. Hwmon Operations

The driver defines:

```c
static const struct hwmon_ops rpi_ads1115_hwmon_ops = {
    .is_visible = rpi_ads1115_hwmon_is_visible,
    .read = rpi_ads1115_hwmon_read,
    .read_string = rpi_ads1115_hwmon_read_string,
};
```

The callbacks have different responsibilities:

| Callback | Purpose |
|---|---|
| `is_visible()` | Determines whether an attribute exists and its permissions |
| `read()` | Returns numeric sensor values |
| `read_string()` | Returns string attributes such as labels |

---

## 28. `is_visible()` Callback

The callback allows only:

```text
hwmon_in_input
hwmon_in_label
```

for:

```text
sensor type = hwmon_in
channel = 0
```

It returns:

```text
0444
```

Meaning:

```text
readable by owner, group, and others
not writable
```

Unsupported attributes return:

```text
0
```

and are not created.

---

## 29. Numeric Read Callback

The numeric callback handles:

```text
hwmon_in_input
```

When user space reads:

```text
in0_input
```

the driver:

1. Starts one AIN0 conversion.
2. Reads the raw result.
3. Converts it to millivolts.
4. Stores the millivolt value in `*val`.
5. Returns success.

Unsupported requests return:

```text
-EOPNOTSUPP
```

---

## 30. String Read Callback

The string callback handles:

```text
hwmon_in_label
```

It returns:

```text
ads1115_ain0
```

Therefore:

```bash
cat /sys/class/hwmon/hwmonX/in0_label
```

prints:

```text
ads1115_ain0
```

---

## 31. Hwmon Channel Definition

The driver declares:

```c
HWMON_CHANNEL_INFO(
    in,
    HWMON_I_INPUT | HWMON_I_LABEL
)
```

Meaning:

```text
Sensor type: voltage input
Channel 0 supports:
    input value
    label
```

This causes hwmon core to create:

```text
in0_input
in0_label
```

---

## 32. Hwmon Chip Information

The driver combines operations and channel information:

```c
static const struct hwmon_chip_info rpi_ads1115_hwmon_chip_info = {
    .ops = &rpi_ads1115_hwmon_ops,
    .info = rpi_ads1115_hwmon_info,
};
```

This object tells hwmon core:

- Which callbacks to call
- Which channels exist
- Which attributes each channel supports

---

## 33. Hwmon Device Registration

The driver registers with:

```c
devm_hwmon_device_register_with_info(
    dev,
    "rpi_ads1115_hwmon",
    ads,
    &rpi_ads1115_hwmon_chip_info,
    NULL
);
```

Arguments:

| Argument | Meaning |
|---|---|
| `dev` | Parent I2C device |
| Name | Value shown in the `name` file |
| `ads` | Private driver data |
| Chip info | Callbacks and channel description |
| Extra groups | None in this example |

After success, Linux creates:

```text
/sys/class/hwmon/hwmonX/
```

---

## 34. The `name` File

The registration name is:

```text
rpi_ads1115_hwmon
```

Therefore:

```bash
cat /sys/class/hwmon/hwmonX/name
```

returns:

```text
rpi_ads1115_hwmon
```

This is the safest way to identify the correct dynamically assigned `hwmonX` directory.

---

## 35. Probe Flow

The complete probe sequence is:

```text
rpi_ads1115_hwmon_probe()
    |
    |-- check SMBus word-data support
    |-- devm_kzalloc()
    |-- initialize private data
    |-- mutex_init()
    |-- i2c_set_clientdata()
    |
    |-- devm_hwmon_device_register_with_info()
    |      |
    |      +-- create name
    |      +-- create in0_input
    |      '-- create in0_label
    |
    '-- probe complete
```

---

## 36. Device-Managed Cleanup

The driver uses:

```c
devm_kzalloc()
devm_hwmon_device_register_with_info()
```

When the I2C device is removed, the kernel automatically:

- Unregisters the hwmon device
- Removes the hwmon sysfs files
- Releases private data

The remove callback only prints a log message.

---

## 37. Makefile Design

The Makefile builds:

```text
rpi_ads1115_hwmon.ko
rpi-ads1115-hwmon.dtbo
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
obj-m := rpi_ads1115_hwmon.o
```

The external module build command is:

```make
$(MAKE) -C $(KDIR) M=$(PWD) modules
```

The default kernel build directory is:

```make
KDIR ?= /lib/modules/$(shell uname -r)/build
```

---

## 39. Device Tree Overlay Build

The Makefile defines:

```make
OVERLAY_SRC  := rpi-ads1115-hwmon-overlay.dts
OVERLAY_DTBO := rpi-ads1115-hwmon.dtbo
```

The overlay is compiled with:

```bash
dtc -@ -I dts -O dtb \
    -o rpi-ads1115-hwmon.dtbo \
    rpi-ads1115-hwmon-overlay.dts
```

---

## 40. Build Requirements

Check the running kernel:

```bash
uname -r
```

Check the kernel build directory:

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

If missing:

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
rpi_ads1115_hwmon.ko
rpi-ads1115-hwmon.dtbo
```

---

## 43. Install the Device Tree Overlay

Copy the overlay:

```bash
sudo cp rpi-ads1115-hwmon.dtbo /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-ads1115-hwmon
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
sudo insmod rpi_ads1115_hwmon.ko
```

Check:

```bash
lsmod | grep rpi_ads1115_hwmon
```

Check logs:

```bash
dmesg | tail -n 40
```

Expected messages include:

```text
Raspberry Pi ADS1115 hwmon driver probe start
hwmon registered: name, in0_input, in0_label
Raspberry Pi ADS1115 hwmon driver probe done
```

---

## 46. Find the Correct Hwmon Device

The `hwmonX` number is assigned dynamically.

List all hwmon devices:

```bash
ls -l /sys/class/hwmon/
```

Print every device name:

```bash
for d in /sys/class/hwmon/hwmon*; do
    echo "$d: $(cat "$d/name" 2>/dev/null)"
done
```

Look for:

```text
rpi_ads1115_hwmon
```

Example:

```text
/sys/class/hwmon/hwmon3: rpi_ads1115_hwmon
```

Then use:

```text
/sys/class/hwmon/hwmon3/
```

for testing.

---

## 47. Read the Device Name

```bash
cat /sys/class/hwmon/hwmonX/name
```

Expected:

```text
rpi_ads1115_hwmon
```

---

## 48. Read the Channel Label

```bash
cat /sys/class/hwmon/hwmonX/in0_label
```

Expected:

```text
ads1115_ain0
```

---

## 49. Read the Voltage

```bash
cat /sys/class/hwmon/hwmonX/in0_input
```

Example:

```text
1650
```

This means:

```text
1650 mV
```

or:

```text
1.650 V
```

Each read starts one new ADS1115 single-shot conversion.

---

## 50. Convert Millivolts to Volts

Example:

```bash
MV=$(cat /sys/class/hwmon/hwmonX/in0_input)

awk -v mv="$MV" \
    'BEGIN {
        printf "Voltage: %d mV = %.3f V\n", mv, mv / 1000;
    }'
```

---

## 51. Monitor the Voltage

Run:

```bash
watch -n 0.2 \
    cat /sys/class/hwmon/hwmonX/in0_input
```

Each refresh performs a new conversion.

Move a joystick axis or adjust a potentiometer connected to AIN0.

The displayed voltage should change.

---

## 52. Test with the `sensors` Command

Install:

```bash
sudo apt install lm-sensors
```

Run:

```bash
sensors
```

The exact presentation depends on the installed lm-sensors version and configuration.

At minimum, the sysfs files remain the authoritative interface for this learning driver.

---

## 53. Unload the Driver

Run:

```bash
sudo rmmod rpi_ads1115_hwmon
```

Check:

```bash
lsmod | grep rpi_ads1115_hwmon
```

Check logs:

```bash
dmesg | tail
```

Expected:

```text
Raspberry Pi ADS1115 hwmon driver removed
```

The hwmon directory is removed automatically.

---

## 54. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-ads1115-hwmon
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

## 55. Clean Build Output

Run:

```bash
make clean
```

This removes:

- `rpi_ads1115_hwmon.ko`
- Kernel module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-ads1115-hwmon.dtbo`

---

## 56. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the module and Device Tree overlay |
| `make all` | Build both outputs |
| `make modules` | Build only `rpi_ads1115_hwmon.ko` |
| `make dtbo` | Build only `rpi-ads1115-hwmon.dtbo` |
| `make clean` | Remove generated files |

---

## 57. Important APIs

### `module_i2c_driver()`

Registers the I2C driver:

```c
module_i2c_driver(rpi_ads1115_hwmon_driver);
```

### `i2c_check_functionality()`

Checks whether SMBus word-data operations are supported.

### `i2c_smbus_write_word_swapped()`

Writes the ADS1115 configuration register with appropriate byte swapping.

### `i2c_smbus_read_word_swapped()`

Reads the ADS1115 conversion register with appropriate byte swapping.

### `devm_kzalloc()`

Allocates device-managed private memory.

### `devm_hwmon_device_register_with_info()`

Registers the hwmon device and generates standard sysfs attributes.

### `HWMON_CHANNEL_INFO()`

Describes which sensor channels and attributes exist.

### `hwmon_in_input`

Represents the numeric voltage input.

### `hwmon_in_label`

Represents the channel label.

### `dev_get_drvdata()`

Retrieves the private driver data passed during hwmon registration.

---

## 58. Common Problems

### 58.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

### 58.2 `dtc` is missing

Install:

```bash
sudo apt install device-tree-compiler
```

### 58.3 `/dev/i2c-1` does not exist

Enable I2C through:

```bash
sudo raspi-config
```

### 58.4 ADS1115 address `0x48` is not detected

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

### 58.5 Probe does not run

Possible causes:

- Overlay not installed
- `dtoverlay=rpi-ads1115-hwmon` missing
- No reboot after overlay installation
- Wrong `compatible` string
- Another driver owns address `0x48`

Required string:

```text
zale,rpi-ads1115-hwmon
```

### 58.6 No matching `hwmonX` directory appears

Check:

```bash
dmesg | tail -n 50
```

Then list names:

```bash
for d in /sys/class/hwmon/hwmon*; do
    echo "$d: $(cat "$d/name" 2>/dev/null)"
done
```

### 58.7 `in0_input` always returns zero

Possible causes:

- AIN0 is not connected
- Sensor output is zero
- Grounds are not shared
- I2C read failed
- The raw result became negative and was clamped to zero

### 58.8 Voltage is incorrect

Possible causes:

- Wrong analog input pin
- Supply voltage instability
- Analog input exceeds safe range
- Incorrect PGA assumption
- Another driver reconfigures the ADS1115
- Wiring error

### 58.9 Output is lower than expected

The driver uses integer arithmetic.

Fractional millivolts are truncated.

Small differences can also come from ADC accuracy, sensor tolerance, and supply voltage.

### 58.10 Only `in0_input` and `in0_label` exist

This is expected.

The driver intentionally supports only one channel and two attributes.

### 58.11 Reading feels slow

Every `in0_input` read performs a new conversion and waits 10 ms.

This is expected.

### 58.12 No raw ADC value is available

This hwmon driver returns millivolts, not raw counts.

Use the IIO version when raw and scale interfaces are required.

---

## 59. Recommended Study Flow

1. Understand why Raspberry Pi needs an external ADC.
2. Verify ADS1115 wiring and address `0x48`.
3. Read the Device Tree overlay.
4. Compare the `compatible` strings.
5. Study the fixed ADS1115 configuration `0xC383`.
6. Follow one single-shot conversion.
7. Understand swapped SMBus word access.
8. Study the raw-to-millivolt formula.
9. Understand the purpose of hwmon.
10. Study `hwmon_ops`.
11. Follow `is_visible()`.
12. Follow the numeric `read()` callback.
13. Follow `read_string()`.
14. Understand `HWMON_CHANNEL_INFO()`.
15. Build and install the overlay.
16. Load the module.
17. Find the correct `hwmonX` using the `name` file.
18. Read `in0_label` and `in0_input`.
19. Unload and clean the project.

---

## 60. Possible Next Improvements

After understanding this driver, useful extensions include:

- Add AIN1, AIN2, and AIN3
- Add per-channel labels
- Add configurable PGA
- Add configurable sample rate
- Add minimum and maximum voltage history
- Add alarm thresholds
- Add averaging
- Add conversion caching
- Add continuous conversion mode
- Poll conversion-ready status
- Use ALERT/RDY interrupt
- Add Device Tree channel configuration
- Compare hwmon and IIO implementations
- Build a hwmon consumer on top of an IIO provider
- Reuse the upstream ADS1115 IIO driver instead of directly owning the chip

---

## 61. Key Takeaways

- The ADS1115 provides analog voltage measurement for Raspberry Pi.
- The device is an I2C client at address `0x48`.
- Device Tree creates the client and binds it to the driver.
- The driver exposes one hwmon voltage channel.
- `in0_input` returns millivolts.
- `in0_label` returns `ads1115_ain0`.
- `name` returns `rpi_ads1115_hwmon`.
- Reading `in0_input` starts one ADS1115 single-shot conversion.
- The driver waits 10 ms at 128 SPS.
- Swapped SMBus helpers handle ADS1115 byte order.
- The fixed PGA range is ±4.096 V.
- One ADC count equals 0.125 mV.
- A mutex protects the conversion sequence.
- `HWMON_CHANNEL_INFO()` describes the channel attributes.
- `devm_hwmon_device_register_with_info()` creates the standard hwmon interface.
- Device-managed resources simplify removal.
- This simplified version supports only AIN0.
