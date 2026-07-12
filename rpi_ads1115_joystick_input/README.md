# Raspberry Pi ADS1115 Joystick Input Driver

This project is a beginner-friendly Linux I2C client driver for a joystick connected to an ADS1115 analog-to-digital converter on a Raspberry Pi.

The driver reads:

```text
Joystick X axis  -> ADS1115 AIN0
Joystick Y axis  -> ADS1115 AIN1
Joystick switch  -> Raspberry Pi GPIO24
```

It reports the joystick through the Linux input subsystem as:

```text
EV_ABS ABS_X
EV_ABS ABS_Y
EV_KEY BTN_THUMB
```

After the driver is registered successfully, Linux creates an input event device:

```text
/dev/input/eventX
```

The recommended user-space test tool is:

```bash
sudo evtest
```

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand:

- How to write an I2C client driver
- How Device Tree creates an I2C device
- How an I2C device address is described with `reg`
- How an I2C driver matches a Device Tree `compatible` string
- How the ADS1115 configuration register works
- How to select ADS1115 AIN0 and AIN1
- How ADS1115 single-shot conversion works
- Why the driver waits after starting a conversion
- Why ADS1115 register byte order must be handled carefully
- How `i2c_smbus_write_word_data()` and `i2c_smbus_read_word_data()` are used
- Why `swab16()` is needed in this example
- Why a mutex protects the ADS1115 conversion sequence
- How `delayed_work` implements periodic polling
- How Device Tree controls the polling interval
- How GPIO24 is used for the joystick push switch
- How active-low switch polarity is handled
- How the Linux input subsystem reports joystick axes and buttons
- How `ABS_X`, `ABS_Y`, and `BTN_THUMB` appear in user space
- Why `input_sync()` completes an input report
- Why delayed work must be cancelled during driver removal

---

## 2. Driver Architecture

The complete data path is:

```text
Joystick VRx
    |
    v
ADS1115 AIN0
    |
    v
I2C conversion result
    |
    v
ABS_X

Joystick VRy
    |
    v
ADS1115 AIN1
    |
    v
I2C conversion result
    |
    v
ABS_Y

Joystick SW
    |
    v
GPIO24
    |
    v
BTN_THUMB
```

The software architecture is:

```text
Device Tree Overlay
        |
        v
I2C Device at Address 0x48
        |
        v
rpi_ads1115_joy_probe()
        |
        v
Periodic delayed_work
        |
        +-- Read ADS1115 AIN0
        +-- Read ADS1115 AIN1
        +-- Read GPIO24 switch
        |
        v
Linux Input Subsystem
        |
        v
/dev/input/eventX
        |
        v
evtest
```

The complete project flow is shown below:

![Raspberry Pi ADS1115 Joystick Input Flow](docs/rpi_ads1115_joystick_input_flow.png)

---

## 3. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- ADS1115 ADC module
- Analog joystick module
- Jumper wires
- Kernel headers matching the running kernel
- Device Tree Compiler (`dtc`)
- `evtest`

---

## 4. Hardware Connection

### ADS1115 to Raspberry Pi

| ADS1115 pin | Raspberry Pi connection | Physical pin |
|---|---|---:|
| `VDD` | 3.3 V | Pin 1 or Pin 17 |
| `GND` | Ground | Any GND pin |
| `SDA` | GPIO2 / SDA1 | Pin 3 |
| `SCL` | GPIO3 / SCL1 | Pin 5 |
| `ADDR` | GND | Selects address `0x48` |
| `ALERT/RDY` | Not connected | Not used |

### Joystick to ADS1115 and Raspberry Pi

| Joystick pin | Connection |
|---|---|
| `VCC` / `+5V` | Raspberry Pi 3.3 V |
| `GND` | Raspberry Pi GND |
| `VRx` | ADS1115 AIN0 |
| `VRy` | ADS1115 AIN1 |
| `SW` | Raspberry Pi GPIO24 / Pin 18 |

Important:

```text
Power both the ADS1115 and joystick from 3.3 V.
Do not apply 5 V to Raspberry Pi GPIO24.
```

---

## 5. Why ADS1115 Is Needed

The Raspberry Pi does not provide built-in general-purpose analog input pins.

The joystick outputs two analog voltages:

```text
VRx -> X-axis voltage
VRy -> Y-axis voltage
```

The ADS1115 converts these voltages into digital values that Linux can read through I2C.

Conceptually:

```text
Analog voltage
    |
    v
ADS1115 ADC
    |
    v
16-bit conversion value
    |
    v
Linux driver
```

---

## 6. ADS1115 I2C Address

The ADS1115 address depends on the `ADDR` pin.

This project connects:

```text
ADDR -> GND
```

Therefore, the I2C address is:

```text
0x48
```

The Device Tree overlay describes this with:

```dts
joystick-adc@48 {
    compatible = "zale,rpi-ads1115-joystick-input";
    reg = <0x48>;
};
```

The node name includes `@48`, and the `reg` property contains the same address.

---

## 7. Project Files

Recommended project structure:

```text
rpi_ads1115_joystick_input/
├── rpi_ads1115_joystick_input.c
├── rpi-ads1115-joystick-input-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_ads1115_joystick_input_flow.png
```

| File | Description |
|---|---|
| `rpi_ads1115_joystick_input.c` | I2C client driver and input subsystem implementation |
| `rpi-ads1115-joystick-input-overlay.dts` | Device Tree overlay for ADS1115 and joystick switch |
| `Makefile` | Builds the kernel module and overlay |
| `README.md` | This document |
| `docs/rpi_ads1115_joystick_input_flow.png` | Architecture and data-flow diagram |

---

## 8. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_ads1115_joystick_input.ko
rpi-ads1115-joystick-input.dtbo
```

### Kernel module

```text
rpi_ads1115_joystick_input.ko
```

This contains:

- I2C client driver
- ADS1115 register access
- Delayed-work polling
- GPIO switch reading
- Input device registration
- Input event reporting

### Device Tree overlay

```text
rpi-ads1115-joystick-input.dtbo
```

This describes:

- I2C bus enablement
- ADS1115 address `0x48`
- Driver `compatible` string
- GPIO24 switch input
- GPIO24 pull-up
- 50 ms polling interval

---

## 9. Why This Is an I2C Client Driver

The ADS1115 is connected to the Raspberry Pi I2C bus.

The Device Tree creates an I2C client under:

```dts
&i2c_arm
```

The driver registers:

```c
static struct i2c_driver rpi_ads1115_joy_driver = {
    .driver = {
        .name = "rpi_ads1115_joystick_input",
        .of_match_table = rpi_ads1115_joy_of_match,
    },
    .probe = rpi_ads1115_joy_probe,
    .remove = rpi_ads1115_joy_remove,
    .id_table = rpi_ads1115_joy_id,
};
```

When the I2C core finds a matching client device, it calls:

```c
rpi_ads1115_joy_probe()
```

---

## 10. Device Tree Overlay Structure

The overlay contains two fragments.

### Fragment 0: GPIO24 pin configuration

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
| `brcm,pull = <2>` | Enable pull-up |

### Fragment 1: ADS1115 I2C client

```dts
fragment@1 {
    target = <&i2c_arm>;

    __overlay__ {
        status = "okay";

        joystick_adc: joystick-adc@48 {
            compatible = "zale,rpi-ads1115-joystick-input";
            reg = <0x48>;
            status = "okay";

            pinctrl-names = "default";
            pinctrl-0 = <&joystick_sw_pins>;

            sw-gpios = <&gpio 24 1>;
            poll-interval-ms = <50>;
        };
    };
};
```

---

## 11. Device Tree Matching

The overlay contains:

```dts
compatible = "zale,rpi-ads1115-joystick-input";
```

The driver match table contains:

```c
static const struct of_device_id rpi_ads1115_joy_of_match[] = {
    {
        .compatible = "zale,rpi-ads1115-joystick-input",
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
rpi_ads1115_joy_probe()
```

The strings must match exactly.

---

## 12. GPIO Switch Property

The driver calls:

```c
devm_gpiod_get(dev, "sw", GPIOD_IN);
```

The GPIO descriptor API automatically searches for:

```text
sw-gpios
```

Naming rule:

```text
connection name "sw"
        |
        v
Device Tree property sw-gpios
```

The overlay uses:

```dts
sw-gpios = <&gpio 24 1>;
```

The final value `1` means active low.

Logical behavior:

| Physical GPIO level | Logical value | Switch state |
|---|---:|---|
| High | `0` | Released |
| Low | `1` | Pressed |

---

## 13. Polling Interval

The overlay contains:

```dts
poll-interval-ms = <50>;
```

This means the driver attempts one complete joystick report approximately every 50 ms.

That is about:

```text
20 reports per second
```

The driver uses these limits:

```text
minimum = 20 ms
default = 50 ms
maximum = 1000 ms
```

If the Device Tree value is outside the range, it is clamped.

---

## 14. Private Driver Data

The driver uses:

```c
struct rpi_ads1115_joy_input {
    struct device *dev;
    struct i2c_client *client;
    struct input_dev *input;
    struct gpio_desc *sw_gpiod;
    struct mutex lock;
    struct delayed_work poll_work;
    unsigned long poll_delay;
    bool stopping;
};
```

| Member | Purpose |
|---|---|
| `dev` | Device used for logging and managed resources |
| `client` | ADS1115 I2C client |
| `input` | Linux input device |
| `sw_gpiod` | Joystick push-switch GPIO |
| `lock` | Protects ADS1115 conversion operations |
| `poll_work` | Periodic joystick polling work |
| `poll_delay` | Poll interval in jiffies |
| `stopping` | Prevents rescheduling during removal |

---

## 15. ADS1115 Registers Used

The driver uses two ADS1115 registers:

| Register | Address | Purpose |
|---|---:|---|
| Conversion register | `0x00` | Contains the latest ADC result |
| Configuration register | `0x01` | Selects channel and starts conversion |

Definitions:

```c
#define ADS1115_REG_CONVERSION  0x00
#define ADS1115_REG_CONFIG      0x01
```

---

## 16. ADS1115 Configuration

The driver builds a 16-bit configuration value containing:

```text
OS       -> start a single conversion
MUX      -> select AIN0, AIN1, AIN2, or AIN3
PGA      -> ±4.096 V full-scale range
MODE     -> single-shot mode
DR       -> 128 samples per second
COMP_QUE -> comparator disabled
```

The relevant configuration is:

```c
ADS1115_CFG_OS_SINGLE
ADS1115_CFG_PGA_4_096V
ADS1115_CFG_MODE_SINGLE
ADS1115_CFG_DR_128SPS
ADS1115_CFG_COMP_DISABLE
```

---

## 17. Channel Selection

The driver supports all four single-ended ADS1115 channels:

```text
channel 0 -> AIN0
channel 1 -> AIN1
channel 2 -> AIN2
channel 3 -> AIN3
```

This project uses:

```text
AIN0 -> joystick X
AIN1 -> joystick Y
```

The MUX values are:

```c
ADS1115_CFG_MUX_AIN0
ADS1115_CFG_MUX_AIN1
ADS1115_CFG_MUX_AIN2
ADS1115_CFG_MUX_AIN3
```

---

## 18. Single-Shot Conversion Flow

To read one channel, the driver performs:

```text
Build configuration
    |
    v
Write ADS1115 config register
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
Convert byte order
    |
    v
Return signed 16-bit value
```

The function is:

```c
rpi_ads1115_read_channel()
```

---

## 19. Why the Driver Waits 10 ms

The ADS1115 is configured for:

```text
128 samples per second
```

One conversion takes approximately:

```text
1 / 128 second ≈ 7.8 ms
```

The driver waits:

```c
msleep(10);
```

This gives the conversion enough time to complete.

This is a simple educational implementation.

A more advanced driver could check the ADS1115 ready bit or use the ALERT/RDY pin.

---

## 20. SMBus Word Operations

The driver checks:

```c
i2c_check_functionality(
    client->adapter,
    I2C_FUNC_SMBUS_WORD_DATA
);
```

This is required because it uses:

```c
i2c_smbus_write_word_data()
i2c_smbus_read_word_data()
```

If the adapter does not support SMBus word-data operations, probe returns:

```text
-EOPNOTSUPP
```

---

## 21. ADS1115 Byte Order

ADS1115 16-bit register values are transferred in big-endian order:

```text
most significant byte first
least significant byte second
```

SMBus word-data helpers use SMBus byte ordering.

Therefore, this example uses:

```c
swab16()
```

when writing the configuration:

```c
swab16(config)
```

and when reading the conversion result:

```c
(s16)swab16((u16)raw)
```

Without byte swapping, the register bits and ADC result would be interpreted incorrectly.

---

## 22. Why a Mutex Is Used

The ADS1115 has one shared configuration register and one conversion register.

A channel read contains several dependent steps:

```text
select channel
start conversion
wait
read result
```

These steps must remain together.

The driver protects them with:

```c
mutex_lock(&joy->lock);
...
mutex_unlock(&joy->lock);
```

Without the mutex, two overlapping reads could cause:

```text
Task A selects AIN0
Task B selects AIN1
Task A reads result
```

Task A might then receive the wrong channel result.

---

## 23. ADC Input Range

The driver reports:

```text
minimum = 0
maximum = 32767
```

Definitions:

```c
#define RPI_JOY_ABS_MIN  0
#define RPI_JOY_ABS_MAX  32767
```

The ADS1115 is a signed 16-bit ADC.

For single-ended input, the useful positive range is normally:

```text
0 to 32767
```

Because the ADC and joystick use 3.3 V while the PGA range is ±4.096 V, the practical maximum is usually lower than 32767.

---

## 24. Clamping ADC Values

The driver uses:

```c
rpi_joy_clamp_abs()
```

Values below zero become:

```text
0
```

Values above 32767 become:

```text
32767
```

This ensures all reported values remain inside the input subsystem range.

---

## 25. Input Axis Parameters

The driver configures:

```c
input_set_abs_params(
    joy->input,
    ABS_X,
    0,
    32767,
    32,
    512
);
```

and the same for `ABS_Y`.

Parameters:

| Parameter | Value | Meaning |
|---|---:|---|
| Minimum | `0` | Lowest reported value |
| Maximum | `32767` | Highest reported value |
| Fuzz | `32` | Small-noise tolerance hint |
| Flat | `512` | Center dead-zone hint |

Important:

```text
fuzz and flat do not modify the raw value inside this driver.
```

They are metadata hints for the input subsystem and user space.

---

## 26. Linux Input Device

The driver creates an input device named:

```text
Raspberry Pi ADS1115 Joystick
```

It sets:

```text
Bus type: BUS_I2C
Vendor:   0x0001
Product:  0x0002
Version:  0x0200
```

After registration, Linux creates:

```text
/dev/input/eventX
```

The value of `X` is assigned dynamically.

---

## 27. Supported Input Events

The driver reports:

### X axis

```text
EV_ABS ABS_X
```

### Y axis

```text
EV_ABS ABS_Y
```

### Push switch

```text
EV_KEY BTN_THUMB
```

The switch values are:

| Value | Meaning |
|---:|---|
| `1` | Pressed |
| `0` | Released |

---

## 28. Polling Work Function

The periodic worker is:

```c
rpi_ads1115_joy_poll_work()
```

Each run performs:

```text
Read AIN0 -> X
Read AIN1 -> Y
Read GPIO24 -> SW
Clamp X and Y
Normalize SW
Report ABS_X
Report ABS_Y
Report BTN_THUMB
Call input_sync()
Schedule next poll
```

The work runs in process context.

Therefore, it may call:

```c
msleep()
gpiod_get_value_cansleep()
mutex_lock()
I2C SMBus operations
```

---

## 29. Why `delayed_work` Is Used

The joystick does not generate an interrupt for X and Y changes in this design.

The driver must read them periodically.

`delayed_work` provides:

```text
wait for poll interval
    |
    v
run polling function in process context
    |
    v
schedule the next run
```

The first poll is scheduled immediately:

```c
schedule_delayed_work(&joy->poll_work, 0);
```

Later polls use:

```c
schedule_delayed_work(
    &joy->poll_work,
    joy->poll_delay
);
```

---

## 30. Polling Timing Detail

One polling cycle contains:

```text
AIN0 conversion wait ≈ 10 ms
AIN1 conversion wait ≈ 10 ms
GPIO read and input report
then poll_delay
```

With:

```text
poll-interval-ms = 50
```

the time between the start of two polling cycles is approximately:

```text
10 ms + 10 ms + processing time + 50 ms
```

Therefore, the actual cycle is longer than exactly 50 ms.

This implementation schedules the next poll after the current poll finishes.

---

## 31. Reporting Input Events

The driver reports:

```c
input_report_abs(joy->input, ABS_X, x);
input_report_abs(joy->input, ABS_Y, y);
input_report_key(joy->input, BTN_THUMB, sw);
input_sync(joy->input);
```

Conceptually:

```text
ABS_X event
ABS_Y event
BTN_THUMB event
SYN_REPORT
```

`input_sync()` tells user space that one complete joystick report is ready.

---

## 32. Error Handling During Polling

If an I2C or GPIO read fails, the driver logs a rate-limited warning:

```c
dev_warn_ratelimited()
```

It then skips the current report and schedules the next polling cycle.

This prevents one temporary error from permanently stopping the driver.

Rate limiting also prevents the kernel log from being flooded by repeated errors.

---

## 33. Stopping Flag

The driver contains:

```c
bool stopping;
```

Before the work reschedules itself, it checks:

```c
READ_ONCE(joy->stopping)
```

During cleanup, the driver sets:

```c
WRITE_ONCE(joy->stopping, true);
```

This prevents a race where the worker schedules itself again while the device is being removed.

---

## 34. Polling Work Cleanup

The cleanup function is:

```c
rpi_ads1115_joy_cancel_work()
```

It performs:

```c
WRITE_ONCE(joy->stopping, true);
cancel_delayed_work_sync(&joy->poll_work);
```

`cancel_delayed_work_sync()`:

- Cancels pending delayed work
- Waits if the work function is currently running

This prevents the worker from accessing an input device or private data after those resources are released.

---

## 35. Probe Flow

The complete probe flow is:

```text
rpi_ads1115_joy_probe()
    |
    |-- check SMBus word-data support
    |-- devm_kzalloc()
    |-- save device and I2C client
    |-- mutex_init()
    |-- i2c_set_clientdata()
    |
    |-- read poll-interval-ms
    |-- clamp polling interval
    |
    |-- devm_gpiod_get("sw")
    |
    |-- devm_input_allocate_device()
    |-- configure input identity
    |-- configure ABS_X
    |-- configure ABS_Y
    |-- configure BTN_THUMB
    |-- input_register_device()
    |
    |-- INIT_DELAYED_WORK()
    |-- register cleanup action
    |-- schedule first poll immediately
    '-- probe complete
```

---

## 36. Device-Managed Resources

The driver uses:

```c
devm_kzalloc()
devm_gpiod_get()
devm_input_allocate_device()
devm_add_action_or_reset()
```

These resources are tied to the device lifetime.

The kernel automatically releases them when the device is removed.

The custom action ensures polling stops before dependent resources disappear.

---

## 37. I2C Client Data

The driver calls:

```c
i2c_set_clientdata(client, joy);
```

This associates the private structure with the I2C client.

A later callback can retrieve it with:

```c
i2c_get_clientdata(client);
```

The current remove callback only logs removal, but saving client data remains a standard I2C driver pattern.

---

## 38. Remove Flow

The remove callback is:

```c
rpi_ads1115_joy_remove()
```

Most cleanup occurs through device-managed resources.

Conceptually:

```text
Device removal
    |
    |-- set stopping = true
    |-- cancel polling work
    |-- release input device
    |-- release switch GPIO
    |-- free private data
    '-- log driver removal
```

---

## 39. Makefile Design

The Makefile builds both:

```text
rpi_ads1115_joystick_input.ko
rpi-ads1115-joystick-input.dtbo
```

The default target is:

```make
all: modules dtbo
```

Therefore:

```bash
make
```

builds both files.

---

## 40. Kernel Module Build

The kernel module is declared with:

```make
obj-m := rpi_ads1115_joystick_input.o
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

## 41. Device Tree Overlay Build

The overlay variables are:

```make
OVERLAY_SRC  := rpi-ads1115-joystick-input-overlay.dts
OVERLAY_DTBO := rpi-ads1115-joystick-input.dtbo
```

The compile command is:

```bash
dtc -@ -I dts -O dtb \
    -o rpi-ads1115-joystick-input.dtbo \
    rpi-ads1115-joystick-input-overlay.dts
```

---

## 42. Build Requirements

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
sudo apt install device-tree-compiler i2c-tools evtest
```

---

## 43. Enable I2C

Check whether I2C is enabled:

```bash
ls /dev/i2c-1
```

If it is missing, enable I2C with:

```bash
sudo raspi-config
```

Then select:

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

The overlay also sets:

```dts
status = "okay";
```

for `&i2c_arm`.

---

## 44. Build

Build the module and overlay:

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

Expected output:

```text
rpi_ads1115_joystick_input.ko
rpi-ads1115-joystick-input.dtbo
```

---

## 45. Install the Device Tree Overlay

Copy the overlay:

```bash
sudo cp rpi-ads1115-joystick-input.dtbo /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-ads1115-joystick-input
```

Reboot:

```bash
sudo reboot
```

---

## 46. Verify the ADS1115 Address

After reboot, check the I2C bus:

```bash
sudo i2cdetect -y 1
```

Expected address:

```text
48
```

If the kernel has already bound a driver to the address, `i2cdetect` may show:

```text
UU
```

at address `0x48`.

`UU` means the address is already in use by a kernel driver.

---

## 47. Load the Driver

Load the module:

```bash
sudo insmod rpi_ads1115_joystick_input.ko
```

Check:

```bash
lsmod | grep rpi_ads1115_joystick_input
```

Check logs:

```bash
dmesg | tail -n 50
```

Expected messages include:

```text
Raspberry Pi ADS1115 joystick input driver probe start
poll interval = 50 ms
input device ready: ABS_X, ABS_Y, BTN_THUMB
Raspberry Pi ADS1115 joystick input driver probe done
```

---

## 48. Find the Input Device

Run:

```bash
cat /proc/bus/input/devices
```

Look for:

```text
N: Name="Raspberry Pi ADS1115 Joystick"
```

You can also run:

```bash
sudo evtest
```

Select:

```text
Raspberry Pi ADS1115 Joystick
```

The corresponding event node is:

```text
/dev/input/eventX
```

The event number is assigned dynamically.

---

## 49. Test with `evtest`

Run:

```bash
sudo evtest
```

Move the joystick horizontally.

Expected events include:

```text
EV_ABS ABS_X ...
```

Move the joystick vertically.

Expected events include:

```text
EV_ABS ABS_Y ...
```

Press the joystick switch.

Expected event:

```text
EV_KEY BTN_THUMB 1
```

Release the switch.

Expected event:

```text
EV_KEY BTN_THUMB 0
```

---

## 50. Expected Axis Behavior

Typical behavior is:

```text
Joystick left   -> lower ABS_X value
Joystick right  -> higher ABS_X value
Joystick up     -> lower or higher ABS_Y value
Joystick down   -> opposite ABS_Y direction
```

The exact orientation depends on the joystick module wiring.

If an axis is reversed, you can:

- Swap the physical joystick direction
- Swap AIN0 and AIN1
- Invert the axis value in software
- Handle inversion in user space

---

## 51. Center Value

The joystick center is usually near half of the powered voltage.

With a 3.3 V supply and a ±4.096 V ADS1115 range, the center ADC value may be around:

```text
13000
```

The exact value depends on:

- Joystick tolerance
- Supply voltage
- ADC reference accuracy
- Wiring resistance
- Module design

It may not be exactly the mathematical center of the declared input range.

---

## 52. Test a Different Polling Interval

Edit the overlay:

```dts
poll-interval-ms = <50>;
```

Examples:

```dts
poll-interval-ms = <20>;
poll-interval-ms = <100>;
poll-interval-ms = <500>;
```

Then rebuild and reinstall:

```bash
make dtbo
sudo cp rpi-ads1115-joystick-input.dtbo /boot/firmware/overlays/
sudo reboot
```

A shorter interval provides faster updates but increases I2C activity and CPU wakeups.

A longer interval reduces activity but makes the joystick feel less responsive.

---

## 53. Watch Kernel Logs

Run:

```bash
sudo dmesg -w
```

Normal joystick movement does not print every sample.

Only probe, removal, and rate-limited error messages are logged.

This avoids flooding the kernel log during continuous polling.

---

## 54. Unload the Driver

Stop `evtest` first:

```text
Ctrl+C
```

Unload:

```bash
sudo rmmod rpi_ads1115_joystick_input
```

Check:

```bash
lsmod | grep rpi_ads1115_joystick_input
```

Check logs:

```bash
dmesg | tail
```

Expected message:

```text
Raspberry Pi ADS1115 joystick input driver removed
```

---

## 55. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-ads1115-joystick-input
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

## 56. Clean Build Output

Run:

```bash
make clean
```

This removes:

- `rpi_ads1115_joystick_input.ko`
- Kernel module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-ads1115-joystick-input.dtbo`

---

## 57. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module and Device Tree overlay |
| `make all` | Build the module and overlay |
| `make modules` | Build only `rpi_ads1115_joystick_input.ko` |
| `make dtbo` | Build only `rpi-ads1115-joystick-input.dtbo` |
| `make clean` | Remove generated build files |

The Makefile does not automatically:

- Install the overlay
- Modify `config.txt`
- Reboot the Raspberry Pi
- Load or unload the module
- Run `evtest`

---

## 58. Important APIs

### `module_i2c_driver()`

Registers the I2C driver:

```c
module_i2c_driver(rpi_ads1115_joy_driver);
```

### `i2c_check_functionality()`

Checks SMBus word-data support:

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

Obtains the joystick switch GPIO:

```c
devm_gpiod_get(dev, "sw", GPIOD_IN);
```

### `devm_input_allocate_device()`

Allocates an input device:

```c
devm_input_allocate_device(dev);
```

### `input_set_abs_params()`

Configures an absolute axis:

```c
input_set_abs_params(
    input,
    ABS_X,
    min,
    max,
    fuzz,
    flat
);
```

### `input_set_capability()`

Declares button support:

```c
input_set_capability(
    input,
    EV_KEY,
    BTN_THUMB
);
```

### `input_register_device()`

Registers the input device:

```c
input_register_device(input);
```

### `INIT_DELAYED_WORK()`

Initializes polling work:

```c
INIT_DELAYED_WORK(
    &joy->poll_work,
    rpi_ads1115_joy_poll_work
);
```

### `schedule_delayed_work()`

Schedules the next polling cycle:

```c
schedule_delayed_work(
    &joy->poll_work,
    joy->poll_delay
);
```

### `input_report_abs()`

Reports X and Y values:

```c
input_report_abs(input, ABS_X, x);
input_report_abs(input, ABS_Y, y);
```

### `input_report_key()`

Reports the joystick switch:

```c
input_report_key(
    input,
    BTN_THUMB,
    sw
);
```

### `input_sync()`

Completes one input report:

```c
input_sync(input);
```

### `cancel_delayed_work_sync()`

Stops polling safely:

```c
cancel_delayed_work_sync(
    &joy->poll_work
);
```

---

## 59. Common Problems

### 59.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

The headers must match the running kernel.

### 59.2 `dtc` is not installed

Install:

```bash
sudo apt update
sudo apt install device-tree-compiler
```

### 59.3 `/dev/i2c-1` does not exist

Enable I2C with:

```bash
sudo raspi-config
```

Then reboot.

### 59.4 Address `0x48` is not detected

Check:

- ADS1115 VDD is connected to 3.3 V
- ADS1115 GND is connected
- SDA and SCL are not swapped
- ADDR is connected to GND
- I2C is enabled

Run:

```bash
sudo i2cdetect -y 1
```

### 59.5 The module loads but probe does not run

Possible causes:

- Overlay was not installed
- `dtoverlay=rpi-ads1115-joystick-input` is missing
- The board was not rebooted
- The Device Tree compatible string does not match
- Another driver already owns address `0x48`

Required compatible string:

```text
zale,rpi-ads1115-joystick-input
```

### 59.6 `failed to get sw-gpios`

The driver expects:

```text
sw-gpios
```

because it calls:

```c
devm_gpiod_get(dev, "sw", GPIOD_IN);
```

Check the property spelling and GPIO24 configuration.

### 59.7 X or Y values look incorrect

Possible causes:

- VRx and VRy are swapped
- AIN0 and AIN1 are wired incorrectly
- ADS1115 byte order is wrong
- Joystick is powered incorrectly
- Ground is not shared
- ADC input exceeds the allowed voltage

### 59.8 Axis value is reversed

This can be normal depending on joystick orientation.

Invert in software if required:

```text
new_value = maximum - old_value
```

### 59.9 Axis values are noisy near the center

Analog joystick outputs naturally contain noise.

Possible improvements:

- Increase `fuzz`
- Increase `flat`
- Add averaging
- Add a software dead zone
- Add low-pass filtering
- Improve grounding and wiring

### 59.10 Push switch is reversed

The overlay assumes active low:

```dts
sw-gpios = <&gpio 24 1>;
```

If your switch is active high, use:

```dts
sw-gpios = <&gpio 24 0>;
```

### 59.11 `evtest` does not show the device

Install:

```bash
sudo apt install evtest
```

Run:

```bash
sudo evtest
```

Look for:

```text
Raspberry Pi ADS1115 Joystick
```

### 59.12 Polling feels slow

Reduce:

```dts
poll-interval-ms = <50>;
```

to a smaller value such as:

```dts
poll-interval-ms = <20>;
```

Remember that each polling cycle already contains two 10 ms conversion waits.

### 59.13 The kernel log shows repeated I2C errors

Check wiring and bus stability.

The driver uses rate-limited warnings, but repeated failures indicate a real communication problem.

---

## 60. Recommended Study Flow

1. Understand why Raspberry Pi needs an external ADC.
2. Verify ADS1115 and joystick wiring.
3. Confirm ADS1115 address `0x48`.
4. Read the Device Tree I2C node.
5. Compare the Device Tree compatible string with the driver.
6. Study the ADS1115 configuration-register fields.
7. Follow one single-shot conversion.
8. Understand why `swab16()` is required.
9. Understand why the mutex protects the complete conversion sequence.
10. Follow the delayed-work polling loop.
11. Study `ABS_X`, `ABS_Y`, and `BTN_THUMB`.
12. Build and install the overlay.
13. Load the module.
14. Test with `evtest`.
15. Experiment with polling intervals.
16. Observe axis center, minimum, and maximum values.
17. Unload and clean the project.

---

## 61. Possible Next Improvements

After understanding this driver, useful extensions include:

- Read the ADS1115 conversion-ready bit instead of using fixed `msleep()`
- Use the ADS1115 ALERT/RDY pin
- Add software averaging
- Add axis calibration
- Add configurable axis inversion
- Add a software dead zone
- Add center-offset correction
- Add runtime-open and close callbacks so polling runs only while the input device is open
- Use the IIO subsystem for ADC access
- Build an input driver on top of IIO channels
- Support additional joystick buttons
- Add force-feedback or LED feedback
- Add sysfs calibration parameters
- Add debugfs polling statistics
- Use a dedicated workqueue
- Compare polling with interrupt-driven conversion-ready handling

---

## 62. Key Takeaways

- The ADS1115 converts joystick analog voltages into digital values.
- The ADS1115 is an I2C device at address `0x48`.
- Device Tree creates the I2C client and describes GPIO24.
- The driver binds through `zale,rpi-ads1115-joystick-input`.
- AIN0 is reported as `ABS_X`.
- AIN1 is reported as `ABS_Y`.
- GPIO24 is reported as `BTN_THUMB`.
- The driver uses single-shot ADS1115 conversions.
- Each conversion waits approximately 10 ms.
- ADS1115 register byte order requires `swab16()` in this implementation.
- A mutex protects the complete conversion sequence.
- `delayed_work` periodically reads X, Y, and the switch.
- `input_sync()` completes one joystick report.
- Linux creates `/dev/input/eventX`.
- `evtest` is the recommended test tool.
- The polling interval is configured by Device Tree.
- The actual cycle includes conversion time plus the configured delay.
- `cancel_delayed_work_sync()` stops polling safely during removal.
