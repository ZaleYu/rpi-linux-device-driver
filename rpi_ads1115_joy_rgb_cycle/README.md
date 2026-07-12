# Raspberry Pi ADS1115 Joystick RGB Cycle Driver

This project is a beginner-friendly Linux I2C client driver for controlling an RGB LED with an analog joystick connected through an ADS1115 ADC.

The initial LED color is:

```text
Red
```

Each valid joystick movement changes the color in this sequence:

```text
Red -> Green -> Blue -> Red -> ...
```

A valid movement means:

1. The joystick starts near its calibrated center.
2. The joystick moves beyond the configured deadzone.
3. The driver changes the RGB color once.
4. The joystick must return to the center region before another movement can change the color.

This driver demonstrates:

- I2C client driver
- Device Tree overlay
- ADS1115 single-shot conversion
- GPIO descriptor API
- `delayed_work` polling
- Joystick center calibration
- Deadzone and hysteresis
- State-machine design
- RGB LED GPIO output control
- Safe workqueue cleanup

---

## 1. Project Purpose

The purpose of this project is to help beginners understand:

- Why Raspberry Pi needs an external ADC for analog joystick input
- How the ADS1115 communicates through I2C
- How Device Tree creates an I2C client at address `0x48`
- How the driver and Device Tree match through `compatible`
- How to configure ADS1115 single-ended channels
- How to read AIN0 and AIN1
- Why ADS1115 register byte order requires `swab16()`
- Why a mutex protects the complete ADC conversion sequence
- How `delayed_work` implements periodic polling
- How the joystick center is calibrated during driver probe
- Why the joystick must remain untouched during calibration
- How the driver calculates movement from the calibrated center
- What a deadzone is
- Why a smaller release deadzone is used
- How hysteresis prevents repeated state changes near a threshold
- How a simple state machine allows one color change per joystick movement
- How GPIO descriptors control red, green, and blue outputs
- How Device Tree controls GPIO polarity
- Why the RGB LED is turned off during driver removal

---

## 2. Driver Behavior

After the driver binds successfully:

```text
Initial color = Red
```

When the joystick is pushed away from center beyond the deadzone:

```text
Red -> Green
```

The driver then waits for the joystick to return near center.

A continued hold away from center does not repeatedly change the color.

After the joystick returns to center, the next movement can trigger another change:

```text
Green -> Blue
```

Then:

```text
Blue -> Red
```

The sequence repeats.

---

## 3. Valid Movement State Machine

The driver uses two logical states:

```text
CENTERED
MOVED / ACTIVE
```

State transition:

```text
CENTERED
    |
    | dx >= deadzone or dy >= deadzone
    v
MOVED / ACTIVE
    |
    | change color once
    |
    | dx <= release_deadzone and
    | dy <= release_deadzone
    v
CENTERED
```

Important behavior:

```text
One movement away from center = one color change
```

The joystick must return to center before the next color change is allowed.

---

## 4. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- ADS1115 ADC module
- Analog joystick module
- Common-cathode RGB LED module
- Jumper wires
- Matching Linux kernel headers
- Device Tree Compiler (`dtc`)
- `i2c-tools`

For a bare RGB LED, use appropriate current-limiting resistors.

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

### Joystick to ADS1115

| Joystick pin | Connection |
|---|---|
| `VCC` / `+5V` | Raspberry Pi 3.3 V |
| `GND` | Raspberry Pi GND |
| `VRx` | ADS1115 AIN0 |
| `VRy` | ADS1115 AIN1 |

The joystick switch pin is not used in this version.

### RGB LED to Raspberry Pi

| RGB channel | Raspberry Pi GPIO | Physical pin |
|---|---:|---:|
| Red | GPIO17 | Pin 11 |
| Green | GPIO27 | Pin 13 |
| Blue | GPIO22 | Pin 15 |
| Common cathode | GND | Any GND pin |

Important:

```text
Power the ADS1115 and joystick from 3.3 V.
Do not apply 5 V to Raspberry Pi GPIO pins.
```

---

## 6. GPIO Polarity

The supplied overlay assumes a common-cathode RGB LED.

The Device Tree uses:

```dts
red-gpios = <&gpio 17 0>;
green-gpios = <&gpio 27 0>;
blue-gpios = <&gpio 22 0>;
```

The final value `0` means:

```text
GPIO_ACTIVE_HIGH
```

Logical behavior:

```text
logical 1 -> physical high -> LED channel on
logical 0 -> physical low  -> LED channel off
```

The driver always writes logical values.

If a common-anode RGB LED is used, the Device Tree flags should be changed to active low.

---

## 7. Project Files

Recommended project structure:

```text
rpi_ads1115_joy_rgb_cycle/
├── rpi_ads1115_joy_rgb_cycle.c
├── rpi-ads1115-joy-rgb-cycle-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_ads1115_joy_rgb_cycle_flow.png
```

| File | Description |
|---|---|
| `rpi_ads1115_joy_rgb_cycle.c` | I2C client driver and RGB control logic |
| `rpi-ads1115-joy-rgb-cycle-overlay.dts` | ADS1115, RGB GPIO, and driver settings |
| `Makefile` | Builds the kernel module and Device Tree overlay |
| `README.md` | This document |
| `docs/rpi_ads1115_joy_rgb_cycle_flow.png` | Architecture and control-flow diagram |

---

## 8. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_ads1115_joy_rgb_cycle.ko
rpi-ads1115-joy-rgb-cycle.dtbo
```

### Kernel module

```text
rpi_ads1115_joy_rgb_cycle.ko
```

Contains:

- I2C client driver
- ADS1115 register access
- Joystick center calibration
- Delayed-work polling
- Deadzone state machine
- RGB GPIO output control

### Device Tree overlay

```text
rpi-ads1115-joy-rgb-cycle.dtbo
```

Describes:

- I2C bus enablement
- ADS1115 address `0x48`
- Red, green, and blue GPIOs
- Polling interval
- Deadzone
- Calibration sample count
- Driver-compatible string

---

## 9. Driver Architecture

The complete data and control flow is:

```text
Joystick VRx / VRy
        |
        v
ADS1115 AIN0 / AIN1
        |
        v
I2C single-shot conversions
        |
        v
Periodic delayed_work
        |
        v
Compare X/Y with calibrated center
        |
        v
CENTERED / ACTIVE state machine
        |
        v
Valid movement detected
        |
        v
Red -> Green -> Blue -> Red
        |
        v
GPIO17 / GPIO27 / GPIO22
        |
        v
RGB LED
```

The complete project flow is shown below:

![Raspberry Pi ADS1115 Joystick RGB Cycle Flow](docs/rpi_ads1115_joy_rgb_cycle_flow.png)

---

## 10. Device Tree Overlay

The overlay creates an I2C client under:

```dts
&i2c_arm
```

The device node is:

```dts
joy_rgb_adc: joy-rgb-adc@48 {
    compatible = "zale,rpi-ads1115-joy-rgb-cycle";
    reg = <0x48>;
    status = "okay";

    red-gpios = <&gpio 17 0>;
    green-gpios = <&gpio 27 0>;
    blue-gpios = <&gpio 22 0>;

    poll-interval-ms = <50>;
    deadzone = <2500>;
    calibration-samples = <8>;
};
```

---

## 11. Device Tree Matching

The overlay contains:

```dts
compatible = "zale,rpi-ads1115-joy-rgb-cycle";
```

The driver contains:

```c
static const struct of_device_id rpi_joy_rgb_of_match[] = {
    {
        .compatible = "zale,rpi-ads1115-joy-rgb-cycle",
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
rpi_joy_rgb_probe()
```

The strings must match exactly.

---

## 12. ADS1115 I2C Address

The ADS1115 `ADDR` pin is connected to ground.

Therefore:

```text
I2C address = 0x48
```

The Device Tree uses:

```dts
reg = <0x48>;
```

On I2C bus 1, Linux normally represents the client as:

```text
1-0048
```

---

## 13. Device Tree Configuration Properties

The driver reads three optional properties:

```dts
poll-interval-ms = <50>;
deadzone = <2500>;
calibration-samples = <8>;
```

### `poll-interval-ms`

Controls the delay before the next polling cycle is scheduled.

Default:

```text
50 ms
```

Allowed range:

```text
20 ms to 1000 ms
```

### `deadzone`

Controls how far X or Y must move from center before a movement is detected.

Default:

```text
2500
```

Allowed range:

```text
100 to 20000
```

### `calibration-samples`

Controls how many X/Y samples are averaged during initial center calibration.

Default:

```text
8
```

Allowed range:

```text
1 to 32
```

---

## 14. GPIO Property Naming Rule

The driver requests:

```c
devm_gpiod_get(dev, "red", GPIOD_OUT_LOW);
devm_gpiod_get(dev, "green", GPIOD_OUT_LOW);
devm_gpiod_get(dev, "blue", GPIOD_OUT_LOW);
```

The Device Tree properties must be:

```text
red-gpios
green-gpios
blue-gpios
```

Mapping:

| Driver connection name | Device Tree property |
|---|---|
| `"red"` | `red-gpios` |
| `"green"` | `green-gpios` |
| `"blue"` | `blue-gpios` |

---

## 15. Private Driver Data

The driver uses:

```c
struct rpi_joy_rgb {
    struct device *dev;
    struct i2c_client *client;

    struct gpio_desc *red_gpiod;
    struct gpio_desc *green_gpiod;
    struct gpio_desc *blue_gpiod;

    struct mutex lock;

    struct delayed_work poll_work;
    unsigned long poll_delay;
    bool stopping;

    int x_center;
    int y_center;
    int deadzone;
    int release_deadzone;

    bool joystick_active;
    int color_index;
};
```

| Member | Purpose |
|---|---|
| `client` | ADS1115 I2C device |
| RGB descriptors | Control red, green, and blue channels |
| `lock` | Protects ADS1115 conversion operations |
| `poll_work` | Periodic joystick polling |
| `stopping` | Prevents rescheduling during removal |
| `x_center`, `y_center` | Calibrated joystick center |
| `deadzone` | Movement threshold |
| `release_deadzone` | Return-to-center threshold |
| `joystick_active` | Current state-machine state |
| `color_index` | Current RGB color |

---

## 16. RGB Color State

The driver defines:

```c
enum rpi_joy_rgb_color {
    RPI_JOY_RGB_RED = 0,
    RPI_JOY_RGB_GREEN,
    RPI_JOY_RGB_BLUE,
    RPI_JOY_RGB_MAX,
};
```

Sequence:

```text
0 -> Red
1 -> Green
2 -> Blue
```

When the index reaches `RPI_JOY_RGB_MAX`, it wraps back to red.

---

## 17. Setting the RGB Color

The function:

```c
rpi_joy_rgb_set_color()
```

uses these logical outputs:

| Color | Red GPIO | Green GPIO | Blue GPIO |
|---|---:|---:|---:|
| Red | `1` | `0` | `0` |
| Green | `0` | `1` | `0` |
| Blue | `0` | `0` | `1` |

It writes the values with:

```c
gpiod_set_value_cansleep()
```

Only one LED channel is enabled at a time.

---

## 18. ADS1115 Registers

The driver uses:

| Register | Address | Purpose |
|---|---:|---|
| Conversion register | `0x00` | Latest ADC result |
| Configuration register | `0x01` | Channel selection and conversion control |

Definitions:

```c
#define ADS1115_REG_CONVERSION  0x00
#define ADS1115_REG_CONFIG      0x01
```

---

## 19. ADS1115 Configuration

Each single-shot conversion configures:

```text
OS       -> start conversion
MUX      -> select AIN0 or AIN1
PGA      -> ±4.096 V
MODE     -> single-shot mode
DR       -> 128 samples per second
COMP_QUE -> comparator disabled
```

This project uses:

```text
AIN0 -> joystick X
AIN1 -> joystick Y
```

---

## 20. Single-Shot Conversion Flow

One channel read performs:

```text
Build configuration
    |
    v
Lock mutex
    |
    v
Write config register
    |
    v
Start conversion
    |
    v
Wait 10 ms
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
Return value
```

The function is:

```c
rpi_ads1115_read_channel()
```

---

## 21. Why the Driver Waits 10 ms

The ADS1115 is configured for:

```text
128 samples per second
```

One conversion takes approximately:

```text
1 / 128 second = 7.8 ms
```

The driver uses:

```c
msleep(10);
```

This gives the conversion enough time to finish.

---

## 22. ADS1115 Byte Order

ADS1115 register data is big-endian.

The driver uses SMBus word helpers:

```c
i2c_smbus_write_word_data()
i2c_smbus_read_word_data()
```

Therefore, it uses:

```c
swab16()
```

when writing the configuration and reading the result.

Without byte swapping, register fields and ADC values would be interpreted incorrectly.

---

## 23. Why a Mutex Is Used

The ADS1115 has one configuration register and one conversion register.

Reading one channel is a multi-step sequence:

```text
select channel
start conversion
wait
read result
```

X and Y reads must not overlap.

The driver protects the complete sequence with:

```c
mutex_lock(&joy->lock);
...
mutex_unlock(&joy->lock);
```

---

## 24. Reading X and Y

The helper:

```c
rpi_joy_rgb_read_xy()
```

performs:

```text
Read AIN0 -> X
Read AIN1 -> Y
```

Because each channel waits about 10 ms, one X/Y read pair requires about:

```text
20 ms plus I2C processing time
```

---

## 25. Center Calibration

During probe, the driver calls:

```c
rpi_joy_rgb_calibrate_center()
```

The joystick must remain untouched.

The function:

1. Reads X and Y several times.
2. Adds the values.
3. Divides by the sample count.
4. Stores the averages as `x_center` and `y_center`.

Formula:

```text
x_center = sum of X samples / number of samples
y_center = sum of Y samples / number of samples
```

The default sample count is:

```text
8
```

---

## 26. Why the Joystick Must Remain Untouched

If the joystick is moved during calibration, the measured center will be incorrect.

Example:

```text
Real center X = 13200
Joystick held right during probe = 24000
Driver stores x_center = 24000
```

Later movement detection will be wrong.

Therefore:

```text
Keep the joystick released and centered while loading the module.
```

---

## 27. Movement Calculation

Every polling cycle calculates:

```c
dx = abs(x - x_center);
dy = abs(y - y_center);
```

Meaning:

```text
dx = horizontal distance from center
dy = vertical distance from center
```

Direction does not matter.

Moving left or right can trigger the same state change.

Moving up or down can also trigger the same state change.

---

## 28. Deadzone

The driver considers the joystick moved when:

```c
dx >= deadzone || dy >= deadzone
```

With the default value:

```text
deadzone = 2500
```

small analog noise near the center is ignored.

A larger deadzone requires a stronger joystick movement.

A smaller deadzone makes the driver more sensitive.

---

## 29. Release Deadzone

The driver calculates:

```c
release_deadzone = deadzone / 2;
```

With:

```text
deadzone = 2500
```

the release threshold is:

```text
1250
```

The joystick is considered returned to center only when:

```c
dx <= release_deadzone &&
dy <= release_deadzone
```

Both axes must return close to center.

---

## 30. Why Two Thresholds Are Used

Using one threshold can cause repeated state changes near the boundary.

Example:

```text
dx = 2490
dx = 2510
dx = 2480
dx = 2520
```

The value moves back and forth around 2500.

Using two thresholds creates hysteresis:

```text
Move threshold:    2500
Release threshold: 1250
```

The joystick must move far enough to activate and return much closer to center to re-arm.

This prevents jitter from causing repeated color changes.

---

## 31. Joystick State Machine

The state variable is:

```c
bool joystick_active;
```

Meaning:

```text
false -> centered and armed
true  -> movement already triggered
```

### Centered state

```text
joystick_active = false
```

If movement exceeds the deadzone:

```text
joystick_active = true
change RGB color once
```

### Active state

```text
joystick_active = true
```

Further movement does nothing.

When both axes return within the release deadzone:

```text
joystick_active = false
```

The next movement is now allowed.

---

## 32. Polling Work

The polling function is:

```c
rpi_joy_rgb_poll_work()
```

Each cycle:

```text
Read X/Y
    |
    v
Calculate dx/dy
    |
    v
Check state machine
    |
    +-- new movement -> change color
    |
    +-- returned center -> re-arm
    |
    '-- otherwise -> no action
    |
    v
Schedule next poll
```

The work runs in process context.

Therefore, it can safely use:

```c
msleep()
mutex_lock()
I2C SMBus operations
gpiod_set_value_cansleep()
```

---

## 33. Polling Timing

The overlay uses:

```dts
poll-interval-ms = <50>;
```

However, one polling cycle also performs two conversions:

```text
AIN0 conversion ≈ 10 ms
AIN1 conversion ≈ 10 ms
```

The next poll is scheduled after the current work finishes.

Approximate cycle time:

```text
20 ms conversion time
+ processing time
+ 50 ms delay
```

Therefore, the actual interval between polling starts is longer than exactly 50 ms.

---

## 34. Probe Flow

The complete probe sequence is:

```text
rpi_joy_rgb_probe()
    |
    |-- check SMBus word-data support
    |-- devm_kzalloc()
    |-- mutex_init()
    |-- i2c_set_clientdata()
    |
    |-- read poll-interval-ms
    |-- read deadzone
    |-- read calibration-samples
    |-- clamp all values
    |
    |-- get red GPIO
    |-- get green GPIO
    |-- get blue GPIO
    |
    |-- calibrate joystick center
    |
    |-- set initial color to red
    |-- joystick_active = false
    |
    |-- INIT_DELAYED_WORK()
    |-- register cleanup action
    |-- schedule first poll
    '-- probe complete
```

---

## 35. Initial LED State

After successful calibration:

```c
joy->color_index = RPI_JOY_RGB_RED;
joy->joystick_active = false;
rpi_joy_rgb_set_color(joy, joy->color_index);
```

Result:

```text
Red on
Green off
Blue off
```

---

## 36. Stopping Flag

The driver uses:

```c
bool stopping;
```

Before scheduling another poll:

```c
if (!READ_ONCE(joy->stopping))
    schedule_delayed_work(...);
```

During cleanup:

```c
WRITE_ONCE(joy->stopping, true);
```

This prevents the work function from rescheduling itself while removal is in progress.

---

## 37. Delayed Work Cleanup

The cleanup function calls:

```c
cancel_delayed_work_sync(&joy->poll_work);
```

This:

- Cancels pending delayed work
- Waits for running work to finish

It prevents work from running after the driver data has been released.

---

## 38. Remove Flow

The remove callback obtains private data with:

```c
i2c_get_clientdata(client);
```

It turns off all LED channels:

```c
gpiod_set_value_cansleep(joy->red_gpiod, 0);
gpiod_set_value_cansleep(joy->green_gpiod, 0);
gpiod_set_value_cansleep(joy->blue_gpiod, 0);
```

Conceptually:

```text
Stop polling
    |
    v
Turn off RGB LED
    |
    v
Release device-managed resources
    |
    v
Driver removed
```

---

## 39. User-Space Interfaces

This driver does not create:

```text
/dev/input/eventX
/sys/class/leds/*
custom sysfs control files
```

The main observable outputs are:

```text
Physical RGB LED
dmesg logs
```

The driver directly connects joystick movement to RGB output inside the kernel.

---

## 40. Makefile Design

The Makefile builds:

```text
rpi_ads1115_joy_rgb_cycle.ko
rpi-ads1115-joy-rgb-cycle.dtbo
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

## 41. Kernel Module Build

The module is declared with:

```make
obj-m := rpi_ads1115_joy_rgb_cycle.o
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

## 42. Device Tree Overlay Build

The Makefile defines:

```make
OVERLAY_SRC  := rpi-ads1115-joy-rgb-cycle-overlay.dts
OVERLAY_DTBO := rpi-ads1115-joy-rgb-cycle.dtbo
```

The overlay is compiled with:

```bash
dtc -@ -I dts -O dtb \
    -o rpi-ads1115-joy-rgb-cycle.dtbo \
    rpi-ads1115-joy-rgb-cycle-overlay.dts
```

---

## 43. Build Requirements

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

## 44. Enable I2C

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

Then reboot if requested.

---

## 45. Build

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
rpi_ads1115_joy_rgb_cycle.ko
rpi-ads1115-joy-rgb-cycle.dtbo
```

---

## 46. Install the Device Tree Overlay

Copy the overlay:

```bash
sudo cp rpi-ads1115-joy-rgb-cycle.dtbo /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-ads1115-joy-rgb-cycle
```

Reboot:

```bash
sudo reboot
```

---

## 47. Verify the ADS1115 Address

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

---

## 48. Load the Driver

Keep the joystick centered and untouched.

Then run:

```bash
sudo insmod rpi_ads1115_joy_rgb_cycle.ko
```

Check:

```bash
lsmod | grep rpi_ads1115_joy_rgb_cycle
```

Check logs:

```bash
dmesg | tail -n 60
```

Expected messages include:

```text
Raspberry Pi ADS1115 joystick RGB cycle driver probe start
poll interval = 50 ms
deadzone = 2500, release_deadzone = 1250
calibration samples = 8
calibrating joystick center, keep joystick released
joystick center: x=... y=...
RGB color = red
Raspberry Pi ADS1115 joystick RGB cycle driver probe done
```

---

## 49. Test the Color Cycle

After loading:

```text
Red should be on.
```

Move the joystick away from center.

Expected:

```text
Red -> Green
```

Keep holding it away from center.

Expected:

```text
No additional color change
```

Return it to center.

Move it again.

Expected:

```text
Green -> Blue
```

Repeat:

```text
Blue -> Red
```

---

## 50. Watch Kernel Logs

Run:

```bash
sudo dmesg -w
```

Example messages:

```text
joystick moved: x=... y=... dx=... dy=...
RGB color = green
joystick returned center: x=... y=... dx=... dy=...
```

These messages help verify the state machine.

---

## 51. Test Different Deadzone Values

Edit:

```dts
deadzone = <2500>;
```

Examples:

```dts
deadzone = <1000>;
deadzone = <3000>;
deadzone = <5000>;
```

A smaller value:

```text
more sensitive
more likely to react to noise
```

A larger value:

```text
requires stronger movement
more resistant to center noise
```

Rebuild and reinstall:

```bash
make dtbo
sudo cp rpi-ads1115-joy-rgb-cycle.dtbo /boot/firmware/overlays/
sudo reboot
```

---

## 52. Test Different Calibration Sample Counts

Edit:

```dts
calibration-samples = <8>;
```

A larger value:

```text
takes longer
may produce a more stable average
```

A smaller value:

```text
loads faster
may be more affected by noise
```

Allowed range:

```text
1 to 32
```

---

## 53. Test Different Polling Intervals

Edit:

```dts
poll-interval-ms = <50>;
```

Examples:

```dts
poll-interval-ms = <20>;
poll-interval-ms = <100>;
poll-interval-ms = <500>;
```

A shorter delay provides faster response but increases I2C activity and CPU wakeups.

A longer delay reduces activity but makes the joystick less responsive.

Remember that each polling cycle already includes approximately 20 ms of ADC conversion time.

---

## 54. Unload the Driver

Run:

```bash
sudo rmmod rpi_ads1115_joy_rgb_cycle
```

The remove callback turns off all RGB channels.

Check logs:

```bash
dmesg | tail
```

Expected:

```text
Raspberry Pi ADS1115 joystick RGB cycle driver removed
```

---

## 55. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-ads1115-joy-rgb-cycle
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

- `rpi_ads1115_joy_rgb_cycle.ko`
- Kernel module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-ads1115-joy-rgb-cycle.dtbo`

---

## 57. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module and Device Tree overlay |
| `make all` | Build both outputs |
| `make modules` | Build only `rpi_ads1115_joy_rgb_cycle.ko` |
| `make dtbo` | Build only `rpi-ads1115-joy-rgb-cycle.dtbo` |
| `make clean` | Remove generated build files |

---

## 58. Important APIs

### `module_i2c_driver()`

Registers the I2C driver:

```c
module_i2c_driver(rpi_joy_rgb_driver);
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

Writes the ADS1115 configuration register.

### `i2c_smbus_read_word_data()`

Reads the ADS1115 conversion register.

### `swab16()`

Swaps 16-bit byte order for ADS1115 register access.

### `devm_gpiod_get()`

Obtains RGB GPIO descriptors from Device Tree.

### `gpiod_set_value_cansleep()`

Sets one RGB LED channel on or off.

### `INIT_DELAYED_WORK()`

Initializes periodic polling work.

### `schedule_delayed_work()`

Schedules the next polling cycle.

### `cancel_delayed_work_sync()`

Stops polling safely.

### `devm_add_action_or_reset()`

Registers the custom work cleanup action.

---

## 59. Common Problems

### 59.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

### 59.2 `dtc` is missing

Install:

```bash
sudo apt install device-tree-compiler
```

### 59.3 ADS1115 is not detected

Check:

- 3.3 V power
- Common ground
- SDA and SCL wiring
- `ADDR` connected to GND
- I2C enabled

Run:

```bash
sudo i2cdetect -y 1
```

### 59.4 Probe does not run

Possible causes:

- Overlay not installed
- `dtoverlay=rpi-ads1115-joy-rgb-cycle` missing
- No reboot
- Wrong `compatible` string
- Another driver owns `0x48`

Required compatible string:

```text
zale,rpi-ads1115-joy-rgb-cycle
```

### 59.5 Calibration center is wrong

The joystick was probably moved during module loading.

Unload and reload while keeping it centered:

```bash
sudo rmmod rpi_ads1115_joy_rgb_cycle
sudo insmod rpi_ads1115_joy_rgb_cycle.ko
```

### 59.6 One movement changes several colors

Possible causes:

- Deadzone is too small
- Center calibration is wrong
- Analog noise is large
- Joystick does not return to center reliably

Increase:

```dts
deadzone = <4000>;
```

### 59.7 Movement does not change the color

Possible causes:

- Deadzone is too large
- VRx or VRy is not connected
- AIN0 or AIN1 reading is incorrect
- Center was calibrated while moved
- Polling is not running

Check:

```bash
dmesg -w
```

### 59.8 LED colors are reversed

Check physical RGB pin order.

Some modules use a different pin arrangement.

### 59.9 LED logic is reversed

The overlay assumes common-cathode hardware.

For common-anode hardware, use active-low flags.

### 59.10 Driver response feels slow

The response time includes:

```text
two ADC conversions
plus poll delay
```

Reduce `poll-interval-ms`, but remember that the minimum configured by the driver is 20 ms.

### 59.11 No `/dev/input/eventX` appears

This is expected.

The driver does not register with the input subsystem.

### 59.12 No `/sys/class/leds/` entries appear

This is expected.

The driver controls GPIO outputs directly.

---

## 60. Recommended Study Flow

1. Understand why ADS1115 is required.
2. Verify joystick, ADS1115, and RGB wiring.
3. Confirm I2C address `0x48`.
4. Read the Device Tree properties.
5. Compare the `compatible` strings.
6. Follow one ADS1115 single-shot conversion.
7. Understand why X and Y reads use a mutex.
8. Study center calibration.
9. Study `dx` and `dy`.
10. Understand the deadzone.
11. Understand the smaller release deadzone.
12. Follow the `joystick_active` state machine.
13. Follow the RGB color-index wraparound.
14. Build and install the overlay.
15. Load the module while keeping the joystick centered.
16. Test movement and return-to-center behavior.
17. Experiment with deadzone and polling values.
18. Unload and clean the project.

---

## 61. Possible Next Improvements

After understanding this driver, useful extensions include:

- Add joystick direction-specific actions
- Use left, right, up, and down for different colors
- Add the joystick push switch
- Register the joystick with the input subsystem
- Register RGB channels with the LED subsystem
- Add axis averaging
- Add low-pass filtering
- Add runtime calibration
- Add sysfs controls for deadzone
- Add debugfs status for X, Y, center, and state
- Store calibration values in NVMEM
- Use the IIO subsystem for ADS1115 access
- Start polling only while a user interface is active
- Use the ADS1115 ALERT/RDY pin
- Check conversion-ready status instead of fixed `msleep()`

---

## 62. Key Takeaways

- ADS1115 converts joystick analog voltages to digital values.
- AIN0 is used for X and AIN1 for Y.
- The driver is an I2C client at address `0x48`.
- Device Tree configures RGB GPIOs and joystick behavior.
- The joystick center is calibrated during probe.
- The joystick must remain untouched during calibration.
- `dx` and `dy` measure distance from center.
- The movement deadzone filters center noise.
- The smaller release deadzone creates hysteresis.
- One movement away from center changes the color once.
- The joystick must return to center before another change.
- `delayed_work` performs periodic polling.
- A mutex protects ADS1115 channel conversions.
- The RGB color cycles red, green, blue, and red again.
- The driver creates no input or LED class interface.
- `cancel_delayed_work_sync()` stops polling safely.
- The remove callback turns all LED channels off.
