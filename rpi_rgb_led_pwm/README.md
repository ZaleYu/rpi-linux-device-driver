# Raspberry Pi 5 RGB LED PWM Driver

This project is a beginner-friendly Linux platform driver for controlling a three-channel RGB LED with the Raspberry Pi 5 RP1 PWM controller.

Unlike a simple GPIO on/off driver, this version supports brightness values from:

```text
0 to 255
```

for each color channel.

The driver registers three Linux LED class devices:

```text
/sys/class/leds/rpi_rgb_pwm:red/
/sys/class/leds/rpi_rgb_pwm:green/
/sys/class/leds/rpi_rgb_pwm:blue/
```

Each LED channel has a standard `brightness` file.

Examples:

```bash
echo 64  | sudo tee /sys/class/leds/rpi_rgb_pwm:red/brightness
echo 128 | sudo tee /sys/class/leds/rpi_rgb_pwm:green/brightness
echo 255 | sudo tee /sys/class/leds/rpi_rgb_pwm:blue/brightness
```

The brightness range is:

```text
0   = off
255 = maximum configured brightness
```

---

## 1. Project Purpose

The purpose of this project is to help beginners understand:

- How a Linux platform driver binds to a Device Tree node
- How the Raspberry Pi 5 RP1 PWM controller is described in Device Tree
- How GPIO pin multiplexing connects GPIO pins to PWM hardware
- How a driver obtains PWM consumer channels with `devm_pwm_get()`
- How `pwm-names` maps names to entries in the `pwms` property
- How `pwm_init_state()` reads the period and polarity from Device Tree
- How LED brightness is converted into a PWM duty cycle
- How `pwm_set_relative_duty_cycle()` performs the conversion
- How `pwm_apply_might_sleep()` applies a complete PWM state
- Why a mutex protects each PWM channel
- Why `brightness_set_blocking` is used
- Why a zero-brightness PWM can remain enabled
- How the Linux LED subsystem creates standard sysfs interfaces
- How one RGB LED is represented by three independent LED class devices
- How suspend and resume interact with PWM outputs
- How device-managed cleanup disables all PWM outputs safely
- How to build and install both the kernel module and Device Tree overlay

---

## 2. Driver Features

This driver supports:

- Raspberry Pi 5
- RP1 PWM0 controller
- Three independent PWM channels
- Red brightness from 0 to 255
- Green brightness from 0 to 255
- Blue brightness from 0 to 255
- Linux LED subsystem
- Standard LED sysfs brightness control
- Common-cathode RGB LEDs with normal polarity
- Common-anode RGB LEDs through Device Tree polarity changes
- Suspend and resume handling
- Device-managed resource cleanup

The driver intentionally does not implement:

- Linux multicolor LED subsystem
- One combined RGB color interface
- Breathing animation
- Blinking workqueues
- Timers
- Rotary encoder control
- Gamma correction
- Color calibration
- Current balancing between LED channels

---

## 3. Hardware Requirements

You need:

- Raspberry Pi 5
- Raspberry Pi OS
- A common-cathode RGB LED module
- Jumper wires
- Current-limiting resistors when required
- Kernel headers matching the running kernel
- Device Tree Compiler (`dtc`)

Important:

```text
Every LED color channel requires current limiting.
```

Some RGB LED modules already include resistors.

A bare RGB LED normally requires one external resistor for each channel:

```text
Red channel   -> one resistor
Green channel -> one resistor
Blue channel  -> one resistor
```

---

## 4. Hardware Connection

The supplied Device Tree overlay uses these Raspberry Pi 5 pins:

| RGB channel | GPIO | Physical pin | RP1 PWM controller |
|---|---:|---:|---|
| Red | GPIO12 | Pin 32 | PWM0 channel 0 |
| Green | GPIO13 | Pin 33 | PWM0 channel 1 |
| Blue | GPIO18 | Pin 12 | PWM0 channel 2 |
| Common cathode | GND | Any ground pin | Not applicable |

Wiring:

```text
RGB Red pin     -> GPIO12 / physical pin 32
RGB Green pin   -> GPIO13 / physical pin 33
RGB Blue pin    -> GPIO18 / physical pin 12
RGB Common pin  -> GND
```

This configuration assumes a common-cathode RGB LED.

---

## 5. Common-Cathode and Common-Anode RGB LEDs

### Common-cathode

The common pin connects to ground:

```text
Common pin -> GND
```

A normal-polarity PWM signal is used:

```text
Higher duty cycle -> LED is on for more time
Lower duty cycle  -> LED is on for less time
```

The supplied overlay uses PWM flag:

```text
0 = normal polarity
```

### Common-anode

The common pin connects to 3.3 V:

```text
Common pin -> 3.3 V
```

The electrical behavior is reversed.

For common-anode hardware, change the last PWM flag of every `pwms` entry from:

```text
0
```

to:

```text
1
```

Example:

```dts
pwms = <&rp1_pwm0 0 1000000 1>,
       <&rp1_pwm0 1 1000000 1>,
       <&rp1_pwm0 2 1000000 1>;
```

The flag `1` selects inversed polarity.

---

## 6. Project Files

Recommended project structure:

```text
rpi_rgb_led_pwm/
├── rpi_rgb_led_pwm.c
├── rpi-rgb-led-pwm-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_rgb_led_pwm_flow.png
```

| File | Description |
|---|---|
| `rpi_rgb_led_pwm.c` | Platform driver using PWM and LED subsystems |
| `rpi-rgb-led-pwm-overlay.dts` | Raspberry Pi 5 RP1 PWM Device Tree overlay |
| `Makefile` | Builds the kernel module and overlay |
| `README.md` | This document |
| `docs/rpi_rgb_led_pwm_flow.png` | Architecture and brightness-flow diagram |

---

## 7. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_rgb_led_pwm.ko
rpi-rgb-led-pwm.dtbo
```

### Kernel module

```text
rpi_rgb_led_pwm.ko
```

Contains:

- Platform driver registration
- PWM consumer handling
- LED class registration
- Brightness-to-duty-cycle conversion
- Suspend and resume support
- PWM cleanup logic

### Device Tree overlay

```text
rpi-rgb-led-pwm.dtbo
```

Describes:

- RP1 GPIO pin multiplexing
- RP1 PWM0 controller enablement
- Three PWM consumer channels
- PWM channel numbers
- PWM period
- PWM polarity
- PWM names
- Driver-compatible string

---

## 8. Driver Architecture

The complete user-space brightness path is:

```text
User Space
    |
    | echo 0..255
    v
/sys/class/leds/rpi_rgb_pwm:<color>/brightness
    |
    v
Linux LED Subsystem
    |
    v
rpi_rgb_led_pwm_apply_brightness()
    |
    v
pwm_set_relative_duty_cycle()
    |
    v
Brightness converted to duty cycle
    |
    v
pwm_apply_might_sleep()
    |
    v
RP1 PWM0 channel
    |
    v
GPIO12 / GPIO13 / GPIO18
    |
    v
RGB LED brightness changes
```

The driver-binding path is:

```text
Device Tree overlay
    |
    | compatible = "zale,rpi-rgb-led-pwm"
    v
Platform device
    |
    v
Platform driver match table
    |
    v
rpi_rgb_led_pwm_probe()
```

The complete project flow is shown below:

![Raspberry Pi RGB LED PWM Flow](docs/rpi_rgb_led_pwm_flow.png)

---

## 9. Why PWM Is Used

A normal GPIO output can provide only two states:

```text
0 = off
1 = on
```

PWM creates an average brightness by switching the output on and off rapidly.

Example:

```text
0% duty cycle
    -> always off

25% duty cycle
    -> on for 25% of each period

50% duty cycle
    -> on for half of each period

100% duty cycle
    -> always active
```

The LED switches too quickly for the human eye to see individual pulses.

The eye perceives an average brightness.

---

## 10. PWM Terminology

### Period

The period is the duration of one complete PWM cycle.

The supplied overlay uses:

```text
1,000,000 ns
```

This equals:

```text
1 ms
```

### Frequency

Frequency is:

```text
1 / period
```

For a 1 ms period:

```text
frequency = 1 / 0.001 second
          = 1000 Hz
```

Therefore, the PWM frequency is:

```text
1 kHz
```

### Duty cycle

Duty cycle is how long the signal remains active during one period.

For a 1,000,000 ns period:

```text
25%  -> 250,000 ns
50%  -> 500,000 ns
100% -> 1,000,000 ns
```

### Polarity

Polarity defines which electrical level is considered active.

The supplied common-cathode configuration uses:

```text
PWM_POLARITY_NORMAL
```

---

## 11. Device Tree Overlay Structure

The overlay contains three fragments:

```text
fragment@0 -> configure GPIO pin multiplexing
fragment@1 -> enable RP1 PWM0
fragment@2 -> create the custom platform device
```

The overlay declares:

```dts
compatible = "brcm,bcm2712";
```

This indicates Raspberry Pi 5 / BCM2712 hardware.

---

## 12. GPIO Pin Multiplexing

GPIO pins can perform different hardware functions.

A pin may operate as:

- GPIO input
- GPIO output
- UART
- SPI
- I2C
- PWM
- Another alternate function

The overlay configures:

```dts
pins = "gpio12", "gpio13", "gpio18";
function = "pwm0", "pwm0", "pwm0";
bias-disable;
```

This routes the RP1 PWM0 controller to the selected pins.

Without correct pin multiplexing, the PWM controller may run internally but no PWM waveform will appear on the physical pin.

---

## 13. Enabling the RP1 PWM Controller

The overlay enables:

```dts
fragment@1 {
    target = <&rp1_pwm0>;

    __overlay__ {
        status = "okay";
    };
};
```

If the controller remains disabled, `devm_pwm_get()` cannot obtain the requested PWM channels.

---

## 14. Platform Device Node

The custom platform device is:

```dts
rpi_rgb_led_pwm: rpi-rgb-led-pwm {
    compatible = "zale,rpi-rgb-led-pwm";
    status = "okay";

    pinctrl-names = "default";
    pinctrl-0 = <&rpi_rgb_led_pwm_pins>;

    pwms = <&rp1_pwm0 0 1000000 0>,
           <&rp1_pwm0 1 1000000 0>,
           <&rp1_pwm0 2 1000000 0>;

    pwm-names = "red", "green", "blue";
};
```

This node provides all PWM resources consumed by the driver.

---

## 15. PWM Specifier Format

Each entry uses:

```text
<&rp1_pwm0 channel period_ns flags>
```

Example:

```dts
<&rp1_pwm0 0 1000000 0>
```

Meaning:

| Field | Meaning |
|---|---|
| `&rp1_pwm0` | RP1 PWM0 controller |
| `0` | PWM channel 0 |
| `1000000` | Period in nanoseconds |
| `0` | Normal polarity |

The three entries are:

| PWM name | PWM channel | GPIO | Period | Polarity |
|---|---:|---:|---:|---|
| Red | 0 | GPIO12 | 1,000,000 ns | Normal |
| Green | 1 | GPIO13 | 1,000,000 ns | Normal |
| Blue | 2 | GPIO18 | 1,000,000 ns | Normal |

---

## 16. `pwm-names` Mapping

The overlay contains:

```dts
pwm-names = "red", "green", "blue";
```

The driver calls:

```c
devm_pwm_get(dev, "red");
devm_pwm_get(dev, "green");
devm_pwm_get(dev, "blue");
```

Mapping:

```text
"red"
    -> first pwms entry
    -> RP1 PWM0 channel 0

"green"
    -> second pwms entry
    -> RP1 PWM0 channel 1

"blue"
    -> third pwms entry
    -> RP1 PWM0 channel 2
```

The name order must match the `pwms` entry order.

---

## 17. Device Tree Matching

The Device Tree contains:

```dts
compatible = "zale,rpi-rgb-led-pwm";
```

The driver contains:

```c
static const struct of_device_id rpi_rgb_led_pwm_of_match[] = {
    {
        .compatible = "zale,rpi-rgb-led-pwm",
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
rpi_rgb_led_pwm_probe()
```

The strings must match exactly.

---

## 18. Static Channel Configuration

The driver defines:

```c
static const struct rpi_rgb_led_pwm_config
rpi_rgb_led_pwm_configs[] = {
    {
        .pwm_name = "red",
        .led_name = "rpi_rgb_pwm:red",
    },
    {
        .pwm_name = "green",
        .led_name = "rpi_rgb_pwm:green",
    },
    {
        .pwm_name = "blue",
        .led_name = "rpi_rgb_pwm:blue",
    },
};
```

Each entry maps:

```text
Device Tree PWM name
        |
        v
Linux LED class name
```

Example:

```text
PWM name: "red"
LED name: "rpi_rgb_pwm:red"
```

---

## 19. Runtime State for One Channel

Each color channel uses:

```c
struct rpi_rgb_led_pwm_channel {
    struct device *dev;
    struct pwm_device *pwm;
    struct pwm_state state;
    struct led_classdev cdev;
    struct mutex lock;
    const char *pwm_name;
};
```

| Member | Purpose |
|---|---|
| `dev` | Parent device used for logging |
| `pwm` | PWM consumer device |
| `state` | Cached period, duty cycle, polarity, and enable state |
| `cdev` | LED subsystem object |
| `lock` | Protects state changes |
| `pwm_name` | Red, green, or blue identifier |

---

## 20. Complete RGB Device Structure

The complete RGB device contains three channels:

```c
struct rpi_rgb_led_pwm {
    struct device *dev;
    struct rpi_rgb_led_pwm_channel channels[3];
};
```

Mapping:

```text
channels[0] -> red
channels[1] -> green
channels[2] -> blue
```

---

## 21. Probe Flow

The complete probe flow is:

```text
rpi_rgb_led_pwm_probe()
    |
    |-- devm_kzalloc()
    |-- platform_set_drvdata()
    |
    |-- for each RGB channel:
    |      |
    |      |-- mutex_init()
    |      |-- devm_pwm_get()
    |      |-- pwm_init_state()
    |      |-- verify period
    |      |-- duty_cycle = 0
    |      |-- enabled = false
    |      '-- pwm_apply_might_sleep()
    |
    |-- register PWM cleanup action
    |
    |-- for each RGB channel:
    |      |
    |      |-- configure LED class device
    |      |-- max_brightness = 255
    |      |-- set blocking brightness callback
    |      |-- enable suspend/resume handling
    |      |-- devm_led_classdev_register()
    |      '-- apply LED_OFF
    |
    '-- probe complete
```

---

## 22. Obtaining PWM Channels

The driver calls:

```c
channel->pwm = devm_pwm_get(dev, config->pwm_name);
```

This is a device-managed PWM consumer API.

It:

- Finds the named PWM entry in Device Tree
- Requests ownership of the PWM channel
- Returns a `struct pwm_device *`
- Releases the PWM automatically during device removal

If the PWM provider or overlay is not ready, `dev_err_probe()` reports the error appropriately.

---

## 23. Initializing PWM State

The driver calls:

```c
pwm_init_state(channel->pwm, &channel->state);
```

This initializes the state using the Device Tree PWM specification.

The state includes:

```text
period
polarity
duty_cycle
enabled
```

The important values obtained from the overlay are:

```text
period = 1,000,000 ns
polarity = normal
```

The driver checks:

```c
if (!channel->state.period)
```

because a zero period is invalid.

---

## 24. Safe Initial PWM State

Before registering LED interfaces, the driver sets:

```c
channel->state.duty_cycle = 0;
channel->state.enabled = false;
```

It then applies the state with:

```c
pwm_apply_might_sleep()
```

This keeps the hardware in a quiet state while probe continues.

If later initialization fails, the LED should not remain unexpectedly active.

---

## 25. Linux LED Subsystem

The driver registers one LED class device for each channel.

The LED names are:

```text
rpi_rgb_pwm:red
rpi_rgb_pwm:green
rpi_rgb_pwm:blue
```

Linux creates:

```text
/sys/class/leds/rpi_rgb_pwm:red/
/sys/class/leds/rpi_rgb_pwm:green/
/sys/class/leds/rpi_rgb_pwm:blue/
```

Typical files include:

```text
brightness
max_brightness
trigger
uevent
```

The driver does not manually create these sysfs files.

The LED subsystem creates them automatically.

---

## 26. Brightness Range

The driver sets:

```c
channel->cdev.max_brightness = 255;
```

Therefore, each channel accepts:

```text
0 to 255
```

Examples:

| Brightness | Approximate duty cycle |
|---:|---:|
| `0` | 0% |
| `64` | 25% |
| `128` | 50% |
| `192` | 75% |
| `255` | 100% |

The exact percentage includes integer rounding.

---

## 27. Brightness Callback

The driver uses:

```c
channel->cdev.brightness_set_blocking =
    rpi_rgb_led_pwm_apply_brightness;
```

The callback is executed when user space writes:

```text
/sys/class/leds/<name>/brightness
```

Example:

```bash
echo 128 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:red/brightness
```

The callback receives:

```text
brightness = 128
```

---

## 28. Why `brightness_set_blocking` Is Used

The callback calls:

```c
pwm_apply_might_sleep()
```

The API may sleep.

Therefore, the callback must run in a sleepable context.

The LED subsystem provides:

```c
brightness_set_blocking
```

for this purpose.

General rule:

```text
Operation may sleep
        |
        v
Use the blocking LED callback
```

---

## 29. Brightness-to-Duty-Cycle Conversion

The driver uses:

```c
pwm_set_relative_duty_cycle(
    &channel->state,
    brightness,
    cdev->max_brightness
);
```

Conceptually:

```text
duty_cycle =
    period × brightness / max_brightness
```

For:

```text
period = 1,000,000 ns
max_brightness = 255
```

Examples:

### Brightness 0

```text
duty = 1,000,000 × 0 / 255
     = 0 ns
```

### Brightness 128

```text
duty ≈ 1,000,000 × 128 / 255
     ≈ 501,961 ns
```

### Brightness 255

```text
duty = 1,000,000 ns
```

The helper performs the required 64-bit calculation and rounding safely.

---

## 30. Applying the PWM State

After changing the duty cycle, the driver calls:

```c
pwm_apply_might_sleep(channel->pwm, &channel->state);
```

This applies the complete state:

```text
period
duty cycle
polarity
enabled state
```

Using one complete-state operation is safer than changing PWM properties through separate calls.

---

## 31. Why a Mutex Is Used

Each channel contains a cached:

```c
struct pwm_state state;
```

The brightness callback can modify:

```text
duty_cycle
enabled
```

Suspend, resume, or cleanup may also affect the channel.

The mutex ensures that one channel's state is updated and applied as one consistent operation.

The critical section is:

```c
mutex_lock(&channel->lock);
/* update state and apply PWM */
mutex_unlock(&channel->lock);
```

A mutex is appropriate because:

- The code runs in process context
- `pwm_apply_might_sleep()` may sleep
- A spinlock must not be held across sleeping operations

---

## 32. Zero Brightness Behavior

At normal runtime, the driver keeps the PWM enabled even when brightness is zero:

```text
enabled = true
duty_cycle = 0
```

This may look unusual.

The reason is that the generic PWM API does not guarantee the physical output level of every PWM controller when the PWM is disabled.

Using:

```text
enabled + zero duty cycle
```

creates an explicit inactive waveform.

For a normal-polarity, common-cathode LED:

```text
zero duty cycle -> LED off
```

---

## 33. Suspend Behavior

The LED core sets:

```text
LED_SUSPENDED
```

during system suspend.

The brightness callback checks:

```c
suspended = !!(cdev->flags & LED_SUSPENDED);
```

Then:

```c
channel->state.enabled = !suspended;
```

Behavior:

```text
Normal runtime:
    PWM enabled

System suspend:
    PWM disabled
```

This allows the PWM controller to participate in system suspend.

---

## 34. Suspend and Resume Flag

The driver sets:

```c
channel->cdev.flags = LED_CORE_SUSPENDRESUME;
```

This asks the LED core to:

- Turn the LED channel off during suspend
- Restore its previous brightness after resume

This is useful for system power management.

---

## 35. Cleanup Action

The driver registers:

```c
devm_add_action_or_reset(
    dev,
    rpi_rgb_led_pwm_disable_all,
    rgb
);
```

The cleanup function loops through all three channels.

For each channel, it sets:

```c
duty_cycle = 0;
enabled = false;
```

Then it applies the state.

This ensures the PWM hardware is fully disabled during removal or probe failure.

---

## 36. Cleanup Ordering

The cleanup action is registered before the LED class devices.

Device-managed resources are released in reverse registration order.

The intended cleanup order is:

```text
1. Unregister LED class devices
2. Disable all PWM outputs
3. Release PWM consumer references
4. Free private data
```

This ordering is important.

The LED interfaces disappear before the PWM channels are disabled and released.

---

## 37. Remove Flow

The driver's remove callback only prints a message:

```text
Raspberry Pi RGB LED PWM driver removed
```

Device-managed cleanup performs the actual teardown:

```text
LED class devices unregistered
        |
        v
PWM duty cycles set to zero
        |
        v
PWM channels disabled
        |
        v
PWM references released
```

---

## 38. User-Space Interfaces

The three brightness interfaces are:

```text
/sys/class/leds/rpi_rgb_pwm:red/brightness
/sys/class/leds/rpi_rgb_pwm:green/brightness
/sys/class/leds/rpi_rgb_pwm:blue/brightness
```

The maximum brightness files are:

```text
/sys/class/leds/rpi_rgb_pwm:red/max_brightness
/sys/class/leds/rpi_rgb_pwm:green/max_brightness
/sys/class/leds/rpi_rgb_pwm:blue/max_brightness
```

Expected maximum:

```text
255
```

---

## 39. Build Requirements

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

Install it if necessary:

```bash
sudo apt update
sudo apt install device-tree-compiler
```

---

## 40. Build

Build the module and Device Tree overlay:

```bash
make
```

Build only the kernel module:

```bash
make modules
```

Build only the overlay:

```bash
make dtbo
```

Expected outputs:

```text
rpi_rgb_led_pwm.ko
rpi-rgb-led-pwm.dtbo
```

---

## 41. Makefile Design

The kernel module is declared with:

```make
obj-m := rpi_rgb_led_pwm.o
```

The overlay files are:

```make
OVERLAY_SRC  := rpi-rgb-led-pwm-overlay.dts
OVERLAY_DTBO := rpi-rgb-led-pwm.dtbo
```

The default target is:

```make
all: modules dtbo
```

The module build command is:

```bash
make -C /lib/modules/$(uname -r)/build \
    M=$(pwd) modules
```

The overlay build command is:

```bash
dtc -@ -I dts -O dtb \
    -o rpi-rgb-led-pwm.dtbo \
    rpi-rgb-led-pwm-overlay.dts
```

---

## 42. Install the Device Tree Overlay

Copy the generated overlay:

```bash
sudo cp rpi-rgb-led-pwm.dtbo \
    /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-rgb-led-pwm
```

Reboot:

```bash
sudo reboot
```

The overlay name is the `.dtbo` filename without the extension.

---

## 43. Load the Driver

After reboot:

```bash
sudo insmod rpi_rgb_led_pwm.ko
```

Check:

```bash
lsmod | grep rpi_rgb_led_pwm
```

Check logs:

```bash
dmesg | tail -n 60
```

Expected messages include:

```text
Raspberry Pi RGB LED PWM driver probe start
red PWM acquired: period=1000000 ns, polarity=normal
green PWM acquired: period=1000000 ns, polarity=normal
blue PWM acquired: period=1000000 ns, polarity=normal
registered PWM LED: rpi_rgb_pwm:red
registered PWM LED: rpi_rgb_pwm:green
registered PWM LED: rpi_rgb_pwm:blue
Raspberry Pi RGB LED PWM driver probe done
```

---

## 44. Verify LED Interfaces

List the LED devices:

```bash
ls -l /sys/class/leds/
```

Expected entries:

```text
rpi_rgb_pwm:red
rpi_rgb_pwm:green
rpi_rgb_pwm:blue
```

Read maximum brightness:

```bash
cat /sys/class/leds/rpi_rgb_pwm:red/max_brightness
cat /sys/class/leds/rpi_rgb_pwm:green/max_brightness
cat /sys/class/leds/rpi_rgb_pwm:blue/max_brightness
```

Expected:

```text
255
```

---

## 45. Test Individual Channels

### Red at 25%

```bash
echo 64 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:red/brightness
```

### Green at 50%

```bash
echo 128 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:green/brightness
```

### Blue at 100%

```bash
echo 255 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:blue/brightness
```

### Turn one channel off

```bash
echo 0 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:red/brightness
```

---

## 46. Test Brightness Steps

Run:

```bash
for value in 0 32 64 96 128 160 192 224 255; do
    echo "$value" | sudo tee \
        /sys/class/leds/rpi_rgb_pwm:red/brightness \
        > /dev/null

    sleep 0.5
done
```

This gradually increases the red channel brightness.

---

## 47. Generate Mixed Colors

Because the channels are independent, multiple channels can be enabled at different brightness levels.

### Yellow

```text
Red + Green
```

```bash
echo 255 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:red/brightness

echo 255 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:green/brightness

echo 0 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:blue/brightness
```

### Cyan

```text
Green + Blue
```

```bash
echo 0 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:red/brightness

echo 255 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:green/brightness

echo 255 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:blue/brightness
```

### Magenta

```text
Red + Blue
```

```bash
echo 255 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:red/brightness

echo 0 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:green/brightness

echo 255 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:blue/brightness
```

### White

```text
Red + Green + Blue
```

```bash
echo 255 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:red/brightness

echo 255 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:green/brightness

echo 255 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:blue/brightness
```

---

## 48. Adjust Color Balance

RGB LED channels do not usually produce equal visual brightness at the same numeric value.

For example:

```text
Red   = 255
Green = 120
Blue  = 80
```

may look more balanced than:

```text
255, 255, 255
```

This depends on:

- LED efficiency
- Resistor values
- Human eye sensitivity
- Module construction
- Supply voltage

The driver does not perform color calibration.

User space can choose suitable brightness ratios.

---

## 49. Simple Color-Fade Test

```bash
for value in $(seq 0 5 255); do
    echo "$value" | sudo tee \
        /sys/class/leds/rpi_rgb_pwm:red/brightness \
        > /dev/null
    sleep 0.03
done

for value in $(seq 255 -5 0); do
    echo "$value" | sudo tee \
        /sys/class/leds/rpi_rgb_pwm:red/brightness \
        > /dev/null
    sleep 0.03
done
```

This animation is performed by user space.

The driver itself does not create timers or workqueues for fading.

---

## 50. Turn All Channels Off

```bash
echo 0 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:red/brightness

echo 0 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:green/brightness

echo 0 | sudo tee \
    /sys/class/leds/rpi_rgb_pwm:blue/brightness
```

---

## 51. Unload the Driver

Turn all channels off first, then run:

```bash
sudo rmmod rpi_rgb_led_pwm
```

Check:

```bash
lsmod | grep rpi_rgb_led_pwm
```

Check logs:

```bash
dmesg | tail
```

Expected:

```text
Raspberry Pi RGB LED PWM driver removed
```

The device-managed cleanup action disables all three PWM channels.

---

## 52. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-rgb-led-pwm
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

- `rpi_rgb_led_pwm.ko`
- Kernel module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-rgb-led-pwm.dtbo`

---

## 54. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build kernel module and overlay |
| `make all` | Build kernel module and overlay |
| `make modules` | Build only `rpi_rgb_led_pwm.ko` |
| `make dtbo` | Build only `rpi-rgb-led-pwm.dtbo` |
| `make clean` | Remove generated build files |

The Makefile does not automatically:

- Install the overlay
- Edit `config.txt`
- Reboot the Raspberry Pi
- Load or unload the module
- Run the hardware test

---

## 55. Important APIs

### `module_platform_driver()`

Registers the platform driver:

```c
module_platform_driver(rpi_rgb_led_pwm_driver);
```

### `devm_pwm_get()`

Obtains a named PWM consumer channel:

```c
devm_pwm_get(dev, "red");
```

### `pwm_init_state()`

Initializes a PWM state from provider and Device Tree information:

```c
pwm_init_state(channel->pwm, &channel->state);
```

### `pwm_set_relative_duty_cycle()`

Converts a relative value into a duty cycle:

```c
pwm_set_relative_duty_cycle(
    &channel->state,
    brightness,
    max_brightness
);
```

### `pwm_apply_might_sleep()`

Applies the complete PWM state:

```c
pwm_apply_might_sleep(
    channel->pwm,
    &channel->state
);
```

### `devm_led_classdev_register()`

Registers an LED class device:

```c
devm_led_classdev_register(
    dev,
    &channel->cdev
);
```

### `brightness_set_blocking`

LED callback used when brightness changes may sleep.

### `LED_CORE_SUSPENDRESUME`

Asks the LED core to turn the channel off during suspend and restore it after resume.

### `devm_add_action_or_reset()`

Registers the cleanup function that disables all PWM outputs.

### `container_of()`

Retrieves the complete channel structure from the embedded LED class device.

---

## 56. Common Problems

### 56.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

The headers must match the running kernel.

### 56.2 `dtc` is missing

Install:

```bash
sudo apt install device-tree-compiler
```

### 56.3 Probe does not run

Possible causes:

- Overlay not installed
- `dtoverlay=rpi-rgb-led-pwm` missing
- Raspberry Pi was not rebooted
- `compatible` strings do not match
- Platform device was not created

Required string:

```text
zale,rpi-rgb-led-pwm
```

### 56.4 `failed to get red PWM`

Possible causes:

- RP1 PWM0 is not enabled
- Pin multiplexing failed
- `pwm-names` does not match
- `pwms` property is incorrect
- Another PWM consumer owns the channel
- Overlay is not compatible with the current Device Tree

### 56.5 PWM period is zero

The Device Tree PWM specifier must contain a valid period:

```text
1000000 ns
```

The driver rejects a zero period.

### 56.6 LED does not light

Check:

- RGB LED common pin
- Current-limiting resistors
- GPIO wiring
- Common-cathode versus common-anode
- Brightness value
- Driver probe messages
- PWM polarity

### 56.7 LED works in reverse

The PWM polarity is probably wrong.

For common-cathode:

```text
flag = 0
```

For common-anode:

```text
flag = 1
```

### 56.8 Wrong color channel changes

The physical RGB LED pin order may differ from the expected order.

Check the module documentation.

### 56.9 Brightness is not visually linear

Human brightness perception is nonlinear.

A numeric value of 128 may not appear exactly half as bright as 255.

Possible future improvement:

```text
gamma correction
```

### 56.10 One channel is much brighter

Different LED colors have different efficiency and forward voltage.

Use different user-space brightness values or different resistor values.

### 56.11 No LED sysfs entries appear

Check:

```bash
dmesg | tail -n 60
ls /sys/class/leds/
```

Probe may have failed before LED registration.

### 56.12 Permission denied when writing brightness

This often fails:

```bash
sudo echo 128 > brightness
```

because shell redirection is not executed by `sudo`.

Use:

```bash
echo 128 | sudo tee brightness
```

### 56.13 Overlay compilation succeeds but hardware does not work

This overlay directly references Raspberry Pi 5 RP1 nodes:

```text
rp1_gpio
rp1_pwm0
```

It is intended for Raspberry Pi 5.

It may not work on older Raspberry Pi models without modification.

### 56.14 Module unload leaves a PWM active

The driver includes a cleanup action that sets:

```text
duty_cycle = 0
enabled = false
```

Check kernel logs for cleanup warnings if the output remains active.

---

## 57. Recommended Study Flow

1. Understand the difference between GPIO on/off and PWM brightness.
2. Review period, frequency, duty cycle, and polarity.
3. Verify the RGB LED hardware type.
4. Verify GPIO12, GPIO13, and GPIO18 wiring.
5. Read the Device Tree pinctrl fragment.
6. Read the RP1 PWM0 enable fragment.
7. Study the `pwms` and `pwm-names` mapping.
8. Compare the Device Tree `compatible` string with the driver.
9. Follow `devm_pwm_get()` for one channel.
10. Study `pwm_init_state()`.
11. Follow brightness conversion with `pwm_set_relative_duty_cycle()`.
12. Follow state application with `pwm_apply_might_sleep()`.
13. Understand why each channel uses a mutex.
14. Understand why zero brightness remains enabled at runtime.
15. Study suspend behavior.
16. Study device-managed cleanup ordering.
17. Build and install the overlay.
18. Load the module.
19. Test brightness values from 0 to 255.
20. Test mixed colors and color balance.
21. Unload and verify that all channels turn off.

---

## 58. Possible Next Improvements

After understanding this driver, useful extensions include:

- Use the Linux multicolor LED subsystem
- Expose one combined RGB device
- Add gamma correction
- Add per-channel calibration
- Add Device Tree maximum-brightness values
- Add Device Tree default colors
- Add a breathing animation
- Add hardware blinking support when available
- Add a timer or workqueue animation
- Add joystick brightness control
- Add rotary encoder control
- Add button-controlled color presets
- Add suspend and resume validation
- Add runtime power management
- Add PWM frequency configuration
- Add debugfs state information
- Add a user-space RGB control application

---

## 59. Key Takeaways

- This driver controls RGB brightness through hardware PWM.
- Raspberry Pi 5 RP1 PWM0 provides three channels.
- GPIO12, GPIO13, and GPIO18 carry the PWM outputs.
- The overlay uses a 1,000,000 ns period, which equals 1 kHz.
- `pwm-names` maps red, green, and blue to PWM entries.
- `devm_pwm_get()` obtains named PWM consumer channels.
- `pwm_init_state()` reads period and polarity from Device Tree.
- The LED subsystem creates three standard brightness interfaces.
- Each brightness value ranges from 0 to 255.
- `pwm_set_relative_duty_cycle()` converts brightness into duty cycle.
- `pwm_apply_might_sleep()` applies the complete PWM state.
- A mutex protects each channel's state.
- Zero brightness uses an enabled PWM with zero duty cycle at runtime.
- PWM is disabled during suspend and device cleanup.
- `LED_CORE_SUSPENDRESUME` restores brightness after resume.
- Device-managed cleanup unregisters LEDs before disabling and releasing PWM channels.
- The driver supports independent color mixing but not the multicolor LED subsystem.
