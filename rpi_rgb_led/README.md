# Raspberry Pi RGB LED Driver

This project is a beginner-friendly Linux platform driver for controlling a three-channel RGB LED on a Raspberry Pi.

It demonstrates how several important Linux driver mechanisms work together:

- Platform driver
- Device Tree overlay
- Device Tree matching with `compatible`
- GPIO descriptor API
- Linux LED subsystem
- Sysfs control through `/sys/class/leds/`
- Device-managed resource allocation with `devm_*()`

The driver creates three LED class devices:

```text
/sys/class/leds/rpi_rgb:red/
/sys/class/leds/rpi_rgb:green/
/sys/class/leds/rpi_rgb:blue/
```

Each color can be controlled independently by writing to its `brightness` file.

---

## 1. Project Purpose

The purpose of this project is to help beginners understand:

- How a Linux platform driver binds to a Device Tree node
- Why a hardware driver often needs both a `.ko` file and a `.dtbo` file
- How the Device Tree describes GPIO connections
- How `compatible` connects the Device Tree node to the driver
- How `devm_gpiod_get()` reads GPIO properties from Device Tree
- How the GPIO descriptor API differs from old integer GPIO APIs
- How one RGB LED is represented as three independent LED channels
- How to register LEDs with the Linux LED subsystem
- How the LED subsystem creates sysfs interfaces automatically
- How a sysfs brightness write reaches the driver's callback
- How `container_of()` retrieves the parent structure
- How GPIO active-high and active-low polarity is handled
- Why `brightness_set_blocking` is used
- How device-managed APIs simplify cleanup
- How to build and install a Device Tree overlay
- How to test red, green, blue, and combined colors from user space

This project controls real GPIO hardware.

---

## 2. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- RGB LED module or discrete RGB LED circuit
- Jumper wires
- Appropriate current-limiting resistors when required by the LED hardware
- Kernel headers matching the running kernel
- Device Tree Compiler (`dtc`)

> Do not connect a bare LED directly to a GPIO without an appropriate current-limiting resistor.

---

## 3. Hardware Connection

The provided Device Tree overlay uses these GPIOs:

| RGB channel | BCM GPIO | Physical pin |
|---|---:|---:|
| Red | GPIO17 | Pin 11 |
| Green | GPIO27 | Pin 13 |
| Blue | GPIO22 | Pin 15 |
| Common cathode | GND | Any ground pin |

Default wiring for the supplied overlay:

```text
RGB LED R  -> GPIO17 / physical pin 11
RGB LED G  -> GPIO27 / physical pin 13
RGB LED B  -> GPIO22 / physical pin 15
RGB LED -  -> GND
```

This default configuration assumes a common-cathode RGB LED or module.

---

## 4. Common-Cathode and Common-Anode LEDs

An RGB LED commonly uses one of two electrical configurations.

### Common-cathode

The common pin is connected to ground:

```text
Common pin -> GND
```

A GPIO high level turns a color on.

Use:

```dts
red-gpios = <&gpio 17 0>;
```

The final cell `0` means active high.

Logical behavior:

```text
brightness = 1 -> GPIO high -> LED on
brightness = 0 -> GPIO low  -> LED off
```

### Common-anode

The common pin is connected to 3.3 V:

```text
Common pin -> 3.3 V
```

A GPIO low level turns a color on.

Use active-low flags:

```dts
red-gpios = <&gpio 17 1>;
green-gpios = <&gpio 27 1>;
blue-gpios = <&gpio 22 1>;
```

Logical behavior remains consistent for user space:

```text
brightness = 1 -> LED on
brightness = 0 -> LED off
```

The GPIO descriptor API converts the logical value to the correct physical voltage based on the Device Tree flag.

---

## 5. Project Files

Recommended directory layout:

```text
rpi_rgb_led/
├── rpi_rgb_led.c
├── rpi-rgb-led-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_rgb_led_flow.png
```

| File | Description |
|---|---|
| `rpi_rgb_led.c` | Linux platform driver |
| `rpi-rgb-led-overlay.dts` | Device Tree overlay source |
| `Makefile` | Builds the kernel module and overlay |
| `README.md` | This document |
| `docs/rpi_rgb_led_flow.png` | Architecture and data-flow diagram |

---

## 6. Build Outputs

Running:

```bash
make
```

creates two important files:

```text
rpi_rgb_led.ko
rpi-rgb-led.dtbo
```

### `rpi_rgb_led.ko`

This is the loadable Linux kernel module.

It contains:

- Platform driver registration
- Device Tree match table
- GPIO acquisition
- LED class registration
- Brightness callback

### `rpi-rgb-led.dtbo`

This is the compiled Device Tree overlay.

It tells the kernel:

- That an RGB LED device exists
- Which GPIOs are connected to the LED
- Which GPIO polarity is used
- Which `compatible` string should be matched

Both files are required for the complete example.

---

## 7. Architecture

The complete software and hardware path is:

```text
User Space
    |
    | write 0 or 1
    v
/sys/class/leds/rpi_rgb:<color>/brightness
    |
    v
Linux LED Subsystem
    |
    v
rpi_rgb_led_set_brightness()
    |
    v
gpiod_set_value_cansleep()
    |
    v
GPIO Controller
    |
    v
GPIO17 / GPIO27 / GPIO22
    |
    v
RGB LED
```

The driver is created through this matching path:

```text
Device Tree overlay
    |
    | compatible = "zale,rpi-rgb-led"
    v
Platform device
    |
    v
Platform driver match table
    |
    | .compatible = "zale,rpi-rgb-led"
    v
rpi_rgb_led_probe()
```

The complete project flow is shown below:

![Raspberry Pi RGB LED Flow](docs/rpi_rgb_led_flow.png)

---

## 8. Why This Is a Platform Driver

The RGB LED is connected directly to SoC GPIO pins.

It is not discovered through a bus such as:

- USB
- PCIe
- I2C
- SPI

The kernel therefore needs another way to describe the device.

For this project, the Device Tree creates a platform device.

The driver registers:

```c
static struct platform_driver rpi_rgb_led_driver = {
    .probe = rpi_rgb_led_probe,
    .remove = rpi_rgb_led_remove,
    .driver = {
        .name = "rpi_rgb_led",
        .of_match_table = rpi_rgb_led_of_match,
    },
};
```

The platform bus compares the Device Tree node with the driver's match table.

When they match, the kernel calls:

```c
rpi_rgb_led_probe()
```

---

## 9. Device Tree Overlay

The overlay begins with:

```dts
/dts-v1/;
/plugin/;
```

Meaning:

| Statement | Purpose |
|---|---|
| `/dts-v1/;` | Declares Device Tree source version 1 |
| `/plugin/;` | Declares that this file is an overlay |

The overlay targets the root node:

```dts
fragment@0 {
    target-path = "/";

    __overlay__ {
        ...
    };
};
```

It adds this device:

```dts
rpi_rgb_led: rpi-rgb-led {
    compatible = "zale,rpi-rgb-led";
    status = "okay";

    red-gpios = <&gpio 17 0>;
    green-gpios = <&gpio 27 0>;
    blue-gpios = <&gpio 22 0>;
};
```

---

## 10. The `compatible` String

The most important matching string is:

```text
zale,rpi-rgb-led
```

It appears in the Device Tree overlay:

```dts
compatible = "zale,rpi-rgb-led";
```

It also appears in the driver:

```c
static const struct of_device_id rpi_rgb_led_of_match[] = {
    {
        .compatible = "zale,rpi-rgb-led",
    },
    { }
};
```

Matching flow:

```text
Device Tree compatible
        ==
Driver match-table compatible
        |
        v
probe() is called
```

If the strings do not match exactly, `probe()` will not run.

---

## 11. GPIO Properties

The Device Tree contains:

```dts
red-gpios = <&gpio 17 0>;
green-gpios = <&gpio 27 0>;
blue-gpios = <&gpio 22 0>;
```

Each property contains:

```text
GPIO controller reference
GPIO number
GPIO flags
```

Example:

```dts
red-gpios = <&gpio 17 0>;
```

Meaning:

| Cell | Meaning |
|---|---|
| `&gpio` | Raspberry Pi GPIO controller |
| `17` | BCM GPIO17 |
| `0` | Active-high polarity |

---

## 12. GPIO Property Naming Rule

The driver calls:

```c
devm_gpiod_get(dev, "red", GPIOD_OUT_LOW);
```

The GPIO descriptor API automatically looks for:

```text
red-gpios
```

The naming rule is:

```text
devm_gpiod_get(dev, "red", ...)
                |
                v
Device Tree property: red-gpios
```

The same rule applies to the other colors:

| Driver connection name | Device Tree property |
|---|---|
| `"red"` | `red-gpios` |
| `"green"` | `green-gpios` |
| `"blue"` | `blue-gpios` |

If the property names are incorrect, `devm_gpiod_get()` fails.

---

## 13. GPIO Descriptor API

The driver uses:

```c
struct gpio_desc *gpiod;
```

and:

```c
devm_gpiod_get()
gpiod_set_value_cansleep()
```

This is the modern GPIO descriptor API.

It is preferred over old integer-based APIs such as:

```c
gpio_request()
gpio_direction_output()
gpio_set_value()
```

Advantages include:

- Device Tree integration
- Automatic active-high and active-low handling
- Better ownership tracking
- Device-managed cleanup
- Clear association between a GPIO and a device

---

## 14. RGB LED Data Structures

One RGB LED contains three independent color channels:

```text
red
green
blue
```

Each channel has:

```c
struct rpi_rgb_led_channel {
    struct gpio_desc *gpiod;
    struct led_classdev cdev;
};
```

### `gpiod`

Represents the GPIO controlling one LED color.

### `cdev`

Represents one LED in the Linux LED subsystem.

The complete RGB device contains three channels:

```c
struct rpi_rgb_led {
    struct device *dev;
    struct rpi_rgb_led_channel channels[3];
};
```

Mapping:

```text
channels[0] -> red
channels[1] -> green
channels[2] -> blue
```

---

## 15. Configuration Table

The driver uses a configuration table:

```c
static const struct rpi_rgb_led_config rpi_rgb_led_configs[] = {
    {
        .gpio_name = "red",
        .led_name = "rpi_rgb:red",
    },
    {
        .gpio_name = "green",
        .led_name = "rpi_rgb:green",
    },
    {
        .gpio_name = "blue",
        .led_name = "rpi_rgb:blue",
    },
};
```

This avoids writing three nearly identical blocks of code.

For each entry:

- `gpio_name` selects the Device Tree GPIO property
- `led_name` becomes the LED sysfs directory name

Example:

```text
gpio_name = "red"
    |
    v
red-gpios

led_name = "rpi_rgb:red"
    |
    v
/sys/class/leds/rpi_rgb:red/
```

---

## 16. Probe Flow

The kernel calls:

```c
rpi_rgb_led_probe()
```

after matching the platform device.

The probe flow is:

```text
rpi_rgb_led_probe()
    |
    |-- devm_kzalloc()
    |-- platform_set_drvdata()
    |
    |-- for each color:
    |      |
    |      |-- devm_gpiod_get()
    |      |-- configure LED name
    |      |-- set max_brightness = 1
    |      |-- assign brightness callback
    |      |-- set suspend/resume flag
    |      '-- devm_led_classdev_register()
    |
    '-- probe complete
```

When probe succeeds, the LED subsystem creates:

```text
/sys/class/leds/rpi_rgb:red/
/sys/class/leds/rpi_rgb:green/
/sys/class/leds/rpi_rgb:blue/
```

---

## 17. Device-Managed Memory

The driver allocates private data with:

```c
rgb = devm_kzalloc(dev, sizeof(*rgb), GFP_KERNEL);
```

`devm_kzalloc()` provides:

- Zero-initialized memory
- Automatic lifetime management
- Automatic release when the device is removed

A normal allocation would require:

```c
kzalloc()
kfree()
```

With `devm_kzalloc()`, an explicit `kfree()` is not required in `remove()`.

---

## 18. Saving Driver Private Data

The driver calls:

```c
platform_set_drvdata(pdev, rgb);
```

This associates the private data structure with the platform device.

A later callback can retrieve it with:

```c
platform_get_drvdata(pdev);
```

The current `remove()` callback does not need the private data because device-managed resources are released automatically, but storing driver data is still a standard platform-driver pattern.

---

## 19. Acquiring the GPIOs

For each color, the driver calls:

```c
channel->gpiod = devm_gpiod_get(
    dev,
    config->gpio_name,
    GPIOD_OUT_LOW
);
```

`GPIOD_OUT_LOW` means:

```text
Configure the GPIO as an output.
Set its initial logical value to 0.
```

For the supplied active-high overlay:

```text
logical 0 -> physical low -> LED off
```

For an active-low overlay:

```text
logical 0 -> physical high -> LED off
```

The GPIO descriptor layer applies the polarity conversion.

Therefore, the LED starts off in both cases.

---

## 20. Linux LED Subsystem

The driver registers one `struct led_classdev` for each color.

Registration uses:

```c
devm_led_classdev_register(dev, &channel->cdev);
```

The LED subsystem then creates standard sysfs files.

Typical files include:

```text
brightness
max_brightness
trigger
uevent
```

For example:

```text
/sys/class/leds/rpi_rgb:red/brightness
/sys/class/leds/rpi_rgb:red/max_brightness
/sys/class/leds/rpi_rgb:red/trigger
```

The driver does not manually create these sysfs files.

The LED subsystem creates them automatically.

---

## 21. Brightness Range

The driver sets:

```c
channel->cdev.max_brightness = 1;
```

Therefore, each channel supports only:

```text
0 = off
1 = on
```

This driver does not implement PWM brightness control.

Writing a non-zero value is effectively treated as on by the callback:

```c
brightness ? 1 : 0
```

---

## 22. Brightness Callback

The callback is:

```c
rpi_rgb_led_set_brightness()
```

The LED subsystem calls it when user space writes to a `brightness` file.

Example:

```bash
echo 1 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
```

Flow:

```text
User writes brightness
    |
    v
LED subsystem parses the value
    |
    v
rpi_rgb_led_set_brightness()
    |
    v
gpiod_set_value_cansleep()
    |
    v
GPIO changes state
    |
    v
LED turns on or off
```

---

## 23. Why `container_of()` Is Needed

The callback receives:

```c
struct led_classdev *cdev
```

However, the GPIO descriptor is stored in:

```c
struct rpi_rgb_led_channel
```

The `led_classdev` is embedded inside that structure:

```c
struct rpi_rgb_led_channel {
    struct gpio_desc *gpiod;
    struct led_classdev cdev;
};
```

The driver uses:

```c
channel = container_of(
    cdev,
    struct rpi_rgb_led_channel,
    cdev
);
```

Conceptually:

```text
pointer to embedded cdev
        |
        v
container_of()
        |
        v
pointer to complete channel structure
        |
        v
access channel->gpiod
```

This is a very common Linux kernel programming pattern.

---

## 24. Why `brightness_set_blocking` Is Used

The driver assigns:

```c
channel->cdev.brightness_set_blocking =
    rpi_rgb_led_set_brightness;
```

The callback uses:

```c
gpiod_set_value_cansleep()
```

The `_cansleep` suffix means the GPIO operation may sleep on some GPIO controllers.

Therefore, the driver uses the blocking LED callback rather than an atomic callback.

General rule:

```text
Operation may sleep
    |
    v
Use a callback that is allowed to sleep
```

---

## 25. Suspend and Resume Behavior

The driver sets:

```c
channel->cdev.flags = LED_CORE_SUSPENDRESUME;
```

This asks the LED core to manage the LED state across suspend and resume.

It is not required for basic GPIO control, but it demonstrates a useful LED subsystem feature.

---

## 26. Remove Flow

The remove callback is:

```c
static void rpi_rgb_led_remove(struct platform_device *pdev)
```

It only prints a message.

Most cleanup is automatic because the driver uses:

```c
devm_kzalloc()
devm_gpiod_get()
devm_led_classdev_register()
```

When the device is removed, the kernel automatically:

- Unregisters the three LED class devices
- Releases the GPIO descriptors
- Frees the private data

This is one of the main advantages of device-managed APIs.

---

## 27. Makefile Design

The Makefile builds both outputs:

```text
rpi_rgb_led.ko
rpi-rgb-led.dtbo
```

The default target is:

```make
all: modules dtbo
```

Therefore:

```bash
make
```

builds both the driver and the overlay.

---

## 28. Kernel Module Build

The kernel module is declared with:

```make
obj-m := rpi_rgb_led.o
```

The external module build command is:

```make
$(MAKE) -C $(KDIR) M=$(PWD) modules
```

Default kernel build directory:

```make
KDIR ?= /lib/modules/$(shell uname -r)/build
```

This builds against the currently running kernel.

---

## 29. Device Tree Overlay Build

The Device Tree source is:

```text
rpi-rgb-led-overlay.dts
```

The generated output is:

```text
rpi-rgb-led.dtbo
```

The Makefile uses:

```make
dtc -@ -I dts -O dtb -o rpi-rgb-led.dtbo rpi-rgb-led-overlay.dts
```

Options:

| Option | Meaning |
|---|---|
| `-@` | Generate symbols required by overlays |
| `-I dts` | Input is Device Tree source |
| `-O dtb` | Output is Device Tree binary |
| `-o` | Select output file |

---

## 30. Build Requirements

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

If `dtc` is not installed:

```bash
sudo apt update
sudo apt install device-tree-compiler
```

---

## 31. Build

Build both the kernel module and overlay:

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
rpi_rgb_led.ko
rpi-rgb-led.dtbo
```

---

## 32. Install the Device Tree Overlay

Copy the generated overlay:

```bash
sudo cp rpi-rgb-led.dtbo /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-rgb-led
```

The overlay name comes from:

```text
rpi-rgb-led.dtbo
```

without the `.dtbo` extension.

Reboot:

```bash
sudo reboot
```

After reboot, the Device Tree node should exist and the kernel can create the matching platform device.

---

## 33. Load the Driver

After rebooting with the overlay enabled, enter the project directory and run:

```bash
sudo insmod rpi_rgb_led.ko
```

Check the module:

```bash
lsmod | grep rpi_rgb_led
```

Check logs:

```bash
dmesg | tail -n 30
```

Expected messages include:

```text
Raspberry Pi RGB LED driver probe start
registered LED: rpi_rgb:red
registered LED: rpi_rgb:green
registered LED: rpi_rgb:blue
Raspberry Pi RGB LED driver probe done
```

---

## 34. Verify the LED Interfaces

List all three LED class devices:

```bash
ls -l /sys/class/leds/
```

Expected entries:

```text
rpi_rgb:red
rpi_rgb:green
rpi_rgb:blue
```

Check maximum brightness:

```bash
cat /sys/class/leds/rpi_rgb:red/max_brightness
cat /sys/class/leds/rpi_rgb:green/max_brightness
cat /sys/class/leds/rpi_rgb:blue/max_brightness
```

Expected value:

```text
1
```

---

## 35. Turn Individual Colors On and Off

### Red on

```bash
echo 1 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
```

### Red off

```bash
echo 0 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
```

### Green on

```bash
echo 1 | sudo tee /sys/class/leds/rpi_rgb:green/brightness
```

### Green off

```bash
echo 0 | sudo tee /sys/class/leds/rpi_rgb:green/brightness
```

### Blue on

```bash
echo 1 | sudo tee /sys/class/leds/rpi_rgb:blue/brightness
```

### Blue off

```bash
echo 0 | sudo tee /sys/class/leds/rpi_rgb:blue/brightness
```

---

## 36. Generate Combined Colors

An RGB LED creates combined colors by enabling multiple channels.

### Yellow

```text
red + green
```

```bash
echo 1 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
echo 1 | sudo tee /sys/class/leds/rpi_rgb:green/brightness
echo 0 | sudo tee /sys/class/leds/rpi_rgb:blue/brightness
```

### Cyan

```text
green + blue
```

```bash
echo 0 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
echo 1 | sudo tee /sys/class/leds/rpi_rgb:green/brightness
echo 1 | sudo tee /sys/class/leds/rpi_rgb:blue/brightness
```

### Magenta

```text
red + blue
```

```bash
echo 1 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
echo 0 | sudo tee /sys/class/leds/rpi_rgb:green/brightness
echo 1 | sudo tee /sys/class/leds/rpi_rgb:blue/brightness
```

### White

```text
red + green + blue
```

```bash
echo 1 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
echo 1 | sudo tee /sys/class/leds/rpi_rgb:green/brightness
echo 1 | sudo tee /sys/class/leds/rpi_rgb:blue/brightness
```

### All channels off

```bash
echo 0 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
echo 0 | sudo tee /sys/class/leds/rpi_rgb:green/brightness
echo 0 | sudo tee /sys/class/leds/rpi_rgb:blue/brightness
```

---

## 37. Simple RGB Cycle Test

Run:

```bash
while true; do
    echo 1 | sudo tee /sys/class/leds/rpi_rgb:red/brightness > /dev/null
    echo 0 | sudo tee /sys/class/leds/rpi_rgb:green/brightness > /dev/null
    echo 0 | sudo tee /sys/class/leds/rpi_rgb:blue/brightness > /dev/null
    sleep 1

    echo 0 | sudo tee /sys/class/leds/rpi_rgb:red/brightness > /dev/null
    echo 1 | sudo tee /sys/class/leds/rpi_rgb:green/brightness > /dev/null
    sleep 1

    echo 0 | sudo tee /sys/class/leds/rpi_rgb:green/brightness > /dev/null
    echo 1 | sudo tee /sys/class/leds/rpi_rgb:blue/brightness > /dev/null
    sleep 1
done
```

Stop with:

```text
Ctrl+C
```

Then turn all channels off.

---

## 38. LED Trigger Support

The LED subsystem may expose:

```text
/sys/class/leds/rpi_rgb:red/trigger
```

Display available triggers:

```bash
cat /sys/class/leds/rpi_rgb:red/trigger
```

To return to direct user-space brightness control:

```bash
echo none | sudo tee /sys/class/leds/rpi_rgb:red/trigger
```

Not every trigger is necessarily suitable for an RGB color channel, but the file demonstrates functionality provided by the LED subsystem.

---

## 39. Unload the Driver

Turn all channels off:

```bash
echo 0 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
echo 0 | sudo tee /sys/class/leds/rpi_rgb:green/brightness
echo 0 | sudo tee /sys/class/leds/rpi_rgb:blue/brightness
```

Unload the module:

```bash
sudo rmmod rpi_rgb_led
```

Check logs:

```bash
dmesg | tail
```

Expected message:

```text
Raspberry Pi RGB LED driver removed
```

The LED class directories should disappear after the module is removed.

---

## 40. Disable the Overlay

To stop loading the hardware description at boot, remove or comment out:

```text
dtoverlay=rpi-rgb-led
```

from:

```text
/boot/firmware/config.txt
```

Then reboot:

```bash
sudo reboot
```

The `.dtbo` file may remain in the overlays directory, but it will not be applied unless referenced by the boot configuration or loaded through another supported mechanism.

---

## 41. Clean Build Output

Run:

```bash
make clean
```

This removes:

- Kernel module intermediate files
- `rpi_rgb_led.ko`
- `rpi-rgb-led.dtbo`
- `Module.symvers`
- `modules.order`
- Other external-module build output

---

## 42. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the module and Device Tree overlay |
| `make all` | Build the module and Device Tree overlay |
| `make modules` | Build only `rpi_rgb_led.ko` |
| `make dtbo` | Build only `rpi-rgb-led.dtbo` |
| `make clean` | Remove module build output and the generated overlay |

The supplied Makefile does not automatically install the overlay or load the module.

These steps are performed manually.

---

## 43. Important APIs

### `module_platform_driver()`

Registers the platform driver and generates module initialization and exit code:

```c
module_platform_driver(rpi_rgb_led_driver);
```

---

### `devm_kzalloc()`

Allocates zero-initialized device-managed memory:

```c
devm_kzalloc(dev, sizeof(*rgb), GFP_KERNEL);
```

---

### `platform_set_drvdata()`

Associates private driver data with the platform device:

```c
platform_set_drvdata(pdev, rgb);
```

---

### `devm_gpiod_get()`

Gets and configures a GPIO descriptor from Device Tree:

```c
devm_gpiod_get(dev, "red", GPIOD_OUT_LOW);
```

---

### `devm_led_classdev_register()`

Registers an LED with the Linux LED subsystem:

```c
devm_led_classdev_register(dev, &channel->cdev);
```

---

### `gpiod_set_value_cansleep()`

Sets the GPIO logical state:

```c
gpiod_set_value_cansleep(channel->gpiod, value);
```

The GPIO descriptor layer handles active-high or active-low conversion.

---

### `container_of()`

Retrieves the parent structure from an embedded structure member:

```c
container_of(cdev, struct rpi_rgb_led_channel, cdev);
```

---

### `MODULE_DEVICE_TABLE()`

Exports the Device Tree match table for module alias generation:

```c
MODULE_DEVICE_TABLE(of, rpi_rgb_led_of_match);
```

This helps automatic module loading when the module is installed in the normal module tree.

---

## 44. Common Problems

### 44.1 `make` fails because kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

The headers must match the running kernel.

---

### 44.2 `dtc: command not found`

Install the Device Tree Compiler:

```bash
sudo apt update
sudo apt install device-tree-compiler
```

---

### 44.3 The module loads but `probe()` does not run

Check:

```bash
dmesg | tail -n 50
```

Possible causes:

- The overlay was not copied to `/boot/firmware/overlays/`
- `dtoverlay=rpi-rgb-led` was not added to `config.txt`
- The system was not rebooted
- The overlay failed to compile or load
- The Device Tree `compatible` string does not match the driver
- The platform device does not exist

The matching string must be exactly:

```text
zale,rpi-rgb-led
```

---

### 44.4 `failed to get red-gpios`

The driver expects these exact Device Tree properties:

```text
red-gpios
green-gpios
blue-gpios
```

Check that the overlay uses the same names.

Also verify that no other driver has reserved the selected GPIO.

---

### 44.5 LED sysfs directories do not appear

Check whether probe completed:

```bash
dmesg | grep -i rpi_rgb
```

Check:

```bash
ls /sys/class/leds/
```

If probe failed while acquiring one GPIO or registering one LED, the entire probe function returns an error.

---

### 44.6 The LED is always on or works in reverse

The GPIO polarity may be wrong.

For common-cathode hardware, use active high:

```dts
red-gpios = <&gpio 17 0>;
```

For common-anode hardware, use active low:

```dts
red-gpios = <&gpio 17 1>;
```

Rebuild and reinstall the overlay after changing it.

---

### 44.7 The wrong color turns on

Check the physical wiring:

```text
R -> GPIO17
G -> GPIO27
B -> GPIO22
```

Some RGB LED modules use a different pin order.

Do not assume the module pins are always arranged as `R`, `G`, `B`, and common.

Check the module documentation or identify the pins carefully.

---

### 44.8 The LED is very dim

Possible causes:

- The RGB module contains large resistors
- The supply voltage is low
- The LED is designed for a different current
- Multiple channels are sharing total optical output
- Wiring resistance is high

This driver only provides digital on/off control.

It does not provide PWM brightness adjustment.

---

### 44.9 `rmmod` succeeds but the LED remains on

Before unloading, turn all channels off manually.

The driver requests the GPIOs with an initial logical low value, but the final pin state after resource release can depend on pinctrl and GPIO-controller behavior.

A future version can explicitly switch all channels off in `remove()` before resources are released.

---

### 44.10 Permission denied when writing `brightness`

This often fails:

```bash
sudo echo 1 > /sys/class/leds/rpi_rgb:red/brightness
```

because shell redirection happens before `sudo`.

Use:

```bash
echo 1 | sudo tee /sys/class/leds/rpi_rgb:red/brightness
```

---

### 44.11 Overlay changes do not take effect

After changing the DTS:

```bash
make dtbo
sudo cp rpi-rgb-led.dtbo /boot/firmware/overlays/
sudo reboot
```

The boot firmware uses the installed `.dtbo`, not the source `.dts` in the project directory.

---

## 45. Recommended Study Flow

Follow this order:

### Step 1: Understand the hardware

Review:

- GPIO numbers
- Physical pin numbers
- Common-cathode versus common-anode
- Current-limiting resistor requirements

### Step 2: Read the Device Tree overlay

Focus on:

```dts
compatible
red-gpios
green-gpios
blue-gpios
```

### Step 3: Read the match table

Compare:

```c
.compatible = "zale,rpi-rgb-led"
```

with the Device Tree.

### Step 4: Read `probe()`

Follow the registration loop for the three channels.

### Step 5: Build both outputs

```bash
make
```

### Step 6: Install and activate the overlay

```bash
sudo cp rpi-rgb-led.dtbo /boot/firmware/overlays/
sudo nano /boot/firmware/config.txt
sudo reboot
```

### Step 7: Load the module

```bash
sudo insmod rpi_rgb_led.ko
```

### Step 8: Verify probe logs and sysfs

```bash
dmesg | tail -n 30
ls /sys/class/leds/
```

### Step 9: Test each channel

Turn red, green, and blue on and off separately.

### Step 10: Test combined colors

Create yellow, cyan, magenta, and white.

### Step 11: Clean up

```bash
sudo rmmod rpi_rgb_led
make clean
```

---

## 46. Possible Next Improvements

After understanding this driver, useful extensions include:

- Add default LED states in Device Tree
- Explicitly turn all channels off in `remove()`
- Add PWM support for real brightness control
- Add a multicolor LED class device
- Add color presets through sysfs
- Add blinking through LED triggers
- Add a button to cycle through colors
- Add joystick control
- Add suspend and resume testing
- Add runtime power-management support
- Add Device Tree schema documentation
- Install the module through `modules_install`
- Add automatic module loading
- Add Makefile targets for overlay installation and testing

---

## 47. Key Takeaways

- The Device Tree describes the RGB LED hardware connection.
- The platform driver provides the software behavior.
- The `.dtbo` creates the platform device.
- The `.ko` provides the platform driver.
- The Device Tree and driver bind through the same `compatible` string.
- `devm_gpiod_get(dev, "red", ...)` searches for `red-gpios`.
- GPIO descriptors handle active-high and active-low polarity.
- One RGB LED is represented by three LED class devices.
- The LED subsystem creates standard sysfs interfaces automatically.
- User space controls each channel through its `brightness` file.
- `max_brightness = 1` means this example supports only off and on.
- `brightness_set_blocking` is appropriate because the GPIO operation may sleep.
- `container_of()` retrieves the channel structure from `led_classdev`.
- Device-managed APIs simplify error handling and removal.
- The Makefile builds both the kernel module and the Device Tree overlay.
