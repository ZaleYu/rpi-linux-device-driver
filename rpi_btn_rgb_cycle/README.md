# Raspberry Pi Button-Controlled RGB LED Cycle Driver

This project is a beginner-friendly Linux platform driver for controlling an RGB LED with a GPIO button on a Raspberry Pi.

The initial LED color is red.

Each valid button press changes the color in this sequence:

```text
Red -> Green -> Blue -> Red -> ...
```

The driver combines several important Linux driver concepts:

- Platform driver
- Device Tree overlay
- GPIO descriptor API
- GPIO input and output
- GPIO interrupt
- `delayed_work` software debounce
- Device-managed resource cleanup

This driver controls the RGB LED directly inside the kernel.

It does **not** create:

```text
/dev/input/eventX
/sys/class/leds/*
```

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand:

- How one platform driver can control both a GPIO input and GPIO outputs
- How Device Tree describes an RGB LED and a button
- How the `compatible` string binds the Device Tree node to the driver
- How GPIO connection names map to `*-gpios` properties
- How GPIO active-high and active-low polarity works
- How to convert a GPIO descriptor into an IRQ number
- Why both rising-edge and falling-edge interrupts are requested
- Why a hard IRQ handler should remain short
- How `mod_delayed_work()` implements software debounce
- Why every bounce edge restarts the debounce timer
- Why the button state is read again after the debounce interval
- Why the color changes only on a stable press event
- How the driver cycles through red, green, and blue
- How `devm_*()` APIs simplify cleanup
- Why pending delayed work must be cancelled during removal
- How to build and install a kernel module and Device Tree overlay

---

## 2. Driver Behavior

After the driver binds successfully:

```text
Initial color = Red
```

Each stable button press changes the color:

```text
Press 1 -> Green
Press 2 -> Blue
Press 3 -> Red
Press 4 -> Green
...
```

Button release events are detected and logged, but they do not change the color.

This is important because one physical button operation normally contains two stable transitions:

```text
press
release
```

If the driver changed color on both transitions, one button operation would advance the color twice.

---

## 3. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- Common-cathode RGB LED module
- HW-483 button module or compatible digital button
- Jumper wires
- Kernel headers matching the running kernel
- Device Tree Compiler (`dtc`)

For a bare RGB LED, use suitable current-limiting resistors.

---

## 4. Hardware Connection

### RGB LED

| RGB channel | Raspberry Pi GPIO | Physical pin |
|---|---:|---:|
| Red | GPIO17 | Pin 11 |
| Green | GPIO27 | Pin 13 |
| Blue | GPIO22 | Pin 15 |
| Common cathode | GND | Any ground pin |

```text
RGB R       -> GPIO17 / physical pin 11
RGB G       -> GPIO27 / physical pin 13
RGB B       -> GPIO22 / physical pin 15
RGB common  -> GND
```

### HW-483 Button

| Button pin | Raspberry Pi connection | Physical pin |
|---|---|---:|
| `S` / `OUT` | GPIO23 | Pin 16 |
| `+` / `VCC` | 3.3 V | Pin 17 |
| `-` / `GND` | GND | Pin 20 |

```text
Button S / OUT -> GPIO23 / physical pin 16
Button + / VCC -> 3.3 V  / physical pin 17
Button - / GND -> GND    / physical pin 20
```

Important:

```text
Raspberry Pi GPIO uses 3.3 V logic.
Do not drive a Raspberry Pi GPIO with 5 V.
```

---

## 5. GPIO Polarity

The supplied overlay assumes:

### RGB LED: active high

```dts
red-gpios   = <&gpio 17 0>;
green-gpios = <&gpio 27 0>;
blue-gpios  = <&gpio 22 0>;
```

The final value `0` means:

```text
GPIO_ACTIVE_HIGH
```

For the common-cathode RGB LED:

```text
logical 1 -> physical high -> LED on
logical 0 -> physical low  -> LED off
```

### Button: active low

```dts
button-gpios = <&gpio 23 1>;
```

The final value `1` means:

```text
GPIO_ACTIVE_LOW
```

The GPIO descriptor API returns logical values:

| Physical level | Logical value | Button state |
|---|---:|---|
| High | `0` | Released |
| Low | `1` | Pressed |

Therefore, the driver can consistently use:

```text
1 = pressed
0 = released
```

---

## 6. Project Files

Recommended project structure:

```text
rpi_btn_rgb_cycle/
├── rpi_btn_rgb_cycle.c
├── rpi-btn-rgb-cycle-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_btn_rgb_cycle_flow.png
```

| File | Description |
|---|---|
| `rpi_btn_rgb_cycle.c` | Platform driver implementation |
| `rpi-btn-rgb-cycle-overlay.dts` | Hardware description for the RGB LED and button |
| `Makefile` | Builds the kernel module and Device Tree overlay |
| `README.md` | This document |
| `docs/rpi_btn_rgb_cycle_flow.png` | Driver architecture and event-flow diagram |

---

## 7. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_btn_rgb_cycle.ko
rpi-btn-rgb-cycle.dtbo
```

### Kernel module

```text
rpi_btn_rgb_cycle.ko
```

This contains:

- Platform driver registration
- GPIO handling
- IRQ handling
- Software debounce
- RGB color control

### Device Tree overlay

```text
rpi-btn-rgb-cycle.dtbo
```

This describes:

- GPIO17 for red
- GPIO27 for green
- GPIO22 for blue
- GPIO23 for the button
- GPIO polarity
- Debounce time
- Driver-compatible string

---

## 8. Driver Architecture

The complete control flow is:

```text
Physical Button
    |
    | electrical edge
    v
GPIO23
    |
    v
GPIO IRQ
    |
    v
rpi_btn_rgb_irq_handler()
    |
    | mod_delayed_work()
    v
Debounce quiet period
    |
    v
rpi_btn_rgb_debounce_work()
    |
    | read stable logical button state
    v
Stable press?
    |
    +-- No -> log release or ignore unchanged state
    |
    '-- Yes
          |
          v
      rpi_btn_rgb_next_color()
          |
          v
      rpi_btn_rgb_set_color()
          |
          v
      GPIO17 / GPIO27 / GPIO22
          |
          v
      RGB LED changes color
```

The complete project flow is shown below:

![Raspberry Pi Button RGB Cycle Flow](docs/rpi_btn_rgb_cycle_flow.png)

---

## 9. Why This Is a Platform Driver

The RGB LED and button are directly connected to Raspberry Pi GPIO pins.

They are not automatically discovered through:

- USB
- PCIe
- I2C
- SPI

The Device Tree overlay creates a platform device.

The driver registers:

```c
static struct platform_driver rpi_btn_rgb_driver = {
    .probe = rpi_btn_rgb_probe,
    .remove = rpi_btn_rgb_remove,
    .driver = {
        .name = "rpi_btn_rgb_cycle",
        .of_match_table = rpi_btn_rgb_of_match,
    },
};
```

When the Device Tree node matches the driver's table, the kernel calls:

```c
rpi_btn_rgb_probe()
```

---

## 10. Device Tree Overlay

The overlay adds this device:

```dts
rpi_btn_rgb_cycle: rpi-btn-rgb-cycle {
    compatible = "zale,rpi-btn-rgb-cycle";
    status = "okay";

    red-gpios = <&gpio 17 0>;
    green-gpios = <&gpio 27 0>;
    blue-gpios = <&gpio 22 0>;

    button-gpios = <&gpio 23 1>;

    debounce-ms = <20>;
};
```

The overlay contains all hardware-specific information.

The C driver does not hard-code physical GPIO polarity.

---

## 11. Device Tree Matching

The overlay contains:

```dts
compatible = "zale,rpi-btn-rgb-cycle";
```

The driver match table contains:

```c
static const struct of_device_id rpi_btn_rgb_of_match[] = {
    {
        .compatible = "zale,rpi-btn-rgb-cycle",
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
rpi_btn_rgb_probe()
```

The strings must match exactly.

---

## 12. GPIO Property Naming

The driver requests four GPIO connections:

```c
devm_gpiod_get(dev, "red", GPIOD_OUT_LOW);
devm_gpiod_get(dev, "green", GPIOD_OUT_LOW);
devm_gpiod_get(dev, "blue", GPIOD_OUT_LOW);
devm_gpiod_get(dev, "button", GPIOD_IN);
```

The corresponding Device Tree properties are:

| Driver connection name | Device Tree property |
|---|---|
| `"red"` | `red-gpios` |
| `"green"` | `green-gpios` |
| `"blue"` | `blue-gpios` |
| `"button"` | `button-gpios` |

This naming convention is handled by the GPIO descriptor API.

---

## 13. Private Driver Data

The driver stores one device instance in:

```c
struct rpi_btn_rgb {
    struct device *dev;

    struct gpio_desc *red_gpiod;
    struct gpio_desc *green_gpiod;
    struct gpio_desc *blue_gpiod;
    struct gpio_desc *button_gpiod;

    int irq;

    struct delayed_work debounce_work;
    unsigned long debounce_delay;

    int last_pressed;
    int color_index;
};
```

| Member | Purpose |
|---|---|
| `dev` | Device object used for logs and resource ownership |
| `red_gpiod` | Red LED GPIO output |
| `green_gpiod` | Green LED GPIO output |
| `blue_gpiod` | Blue LED GPIO output |
| `button_gpiod` | Button GPIO input |
| `irq` | IRQ number converted from the button GPIO |
| `debounce_work` | Delayed work for software debounce |
| `debounce_delay` | Debounce time in jiffies |
| `last_pressed` | Last stable button state |
| `color_index` | Current red, green, or blue state |

---

## 14. Color Enumeration

The driver defines:

```c
enum rpi_rgb_color {
    RPI_RGB_RED = 0,
    RPI_RGB_GREEN,
    RPI_RGB_BLUE,
    RPI_RGB_MAX,
};
```

This produces:

```text
RPI_RGB_RED   = 0
RPI_RGB_GREEN = 1
RPI_RGB_BLUE  = 2
RPI_RGB_MAX   = 3
```

`RPI_RGB_MAX` is used as the wraparound limit.

---

## 15. Setting the RGB Color

The function:

```c
rpi_btn_rgb_set_color()
```

first calculates three logical output values:

```text
Red:
    red = 1
    green = 0
    blue = 0

Green:
    red = 0
    green = 1
    blue = 0

Blue:
    red = 0
    green = 0
    blue = 1
```

It then calls:

```c
gpiod_set_value_cansleep(rgb->red_gpiod, red);
gpiod_set_value_cansleep(rgb->green_gpiod, green);
gpiod_set_value_cansleep(rgb->blue_gpiod, blue);
```

Only one channel is enabled at a time.

---

## 16. Cycling to the Next Color

The function:

```c
rpi_btn_rgb_next_color()
```

increments:

```c
rgb->color_index++;
```

If the value reaches `RPI_RGB_MAX`, it wraps back to red:

```c
if (rgb->color_index >= RPI_RGB_MAX)
    rgb->color_index = RPI_RGB_RED;
```

Sequence:

```text
0 -> 1 -> 2 -> 0
Red -> Green -> Blue -> Red
```

---

## 17. What Is Button Bounce?

A mechanical button does not always produce one clean electrical transition.

One press may look like:

```text
High -> Low -> High -> Low -> Low
```

Each transition can generate an IRQ.

Without debounce, one press could change the color several times.

This driver uses software debounce to wait until the button signal becomes stable.

---

## 18. Software Debounce Flow

The driver uses a quiet-period debounce method.

Example with a 20 ms delay:

```text
edge at 0 ms
    -> schedule work for 20 ms

edge at 4 ms
    -> move work to 24 ms

edge at 8 ms
    -> move work to 28 ms

no more edges
    -> work runs at approximately 28 ms
```

Only after the signal remains quiet for the full delay does the driver read the GPIO.

---

## 19. IRQ Handler

The IRQ handler is:

```c
rpi_btn_rgb_irq_handler()
```

It does not:

- Read the GPIO
- Change the RGB LED
- Sleep
- Perform long processing

It only calls:

```c
mod_delayed_work(
    system_wq,
    &rgb->debounce_work,
    rgb->debounce_delay
);
```

This keeps the hard IRQ path short.

---

## 20. Why `mod_delayed_work()` Is Used

`mod_delayed_work()` handles two cases:

```text
Work is not pending
    -> queue it

Work is already pending
    -> restart or modify its delay
```

This is ideal for debounce because every new bounce edge restarts the quiet-period timer.

---

## 21. Debounce Work Function

The delayed-work function is:

```c
rpi_btn_rgb_debounce_work()
```

It runs in process context.

Flow:

```text
Convert work_struct to delayed_work
    |
    v
Use container_of() to get struct rpi_btn_rgb
    |
    v
Read logical button state
    |
    v
Compare with last_pressed
    |
    +-- same -> ignore
    |
    '-- changed
          |
          v
      save new stable state
          |
          +-- pressed -> change color
          |
          '-- released -> log only
```

---

## 22. Why GPIO Reading Is Deferred

The work function uses:

```c
gpiod_get_value_cansleep()
```

The `_cansleep` suffix means this API may sleep on some GPIO controllers.

Sleeping is not allowed in hard IRQ context.

Delayed work runs in process context, so it is safe to call the API there.

---

## 23. Stable-State Comparison

The driver checks:

```c
if (pressed == rgb->last_pressed)
    return;
```

This filters duplicate stable states.

Example:

```text
last stable state = released
bounce IRQs occur
final state after 20 ms = released
```

Result:

```text
No state change is reported.
No color change occurs.
```

---

## 24. Why Only Press Changes the Color

The driver uses:

```c
if (pressed)
    rpi_btn_rgb_next_color(rgb);
```

A complete button operation includes:

```text
pressed = 1
released = 0
```

Changing color only when `pressed == 1` ensures:

```text
one physical press -> one color change
```

---

## 25. Reading the Debounce Time

The driver starts with:

```c
u32 debounce_ms = 20;
```

It reads the optional Device Tree property:

```c
of_property_read_u32(
    dev->of_node,
    "debounce-ms",
    &debounce_ms
);
```

If the property is absent, the default remains 20 ms.

The driver clamps the value:

```text
minimum = 1 ms
maximum = 200 ms
```

The value is converted to jiffies:

```c
rgb->debounce_delay = msecs_to_jiffies(debounce_ms);
```

---

## 26. Optional Hardware Debounce

The driver also calls:

```c
gpiod_set_debounce(
    rgb->button_gpiod,
    debounce_ms * 1000
);
```

The API expects microseconds.

A 20 ms setting becomes:

```text
20000 microseconds
```

Raspberry Pi GPIO may not support hardware debounce.

Failure is only a warning because the driver already implements software debounce.

---

## 27. Reading the Initial Button State

During probe, the driver reads:

```c
initial_pressed =
    gpiod_get_value_cansleep(rgb->button_gpiod);
```

It stores:

```c
rgb->last_pressed = !!initial_pressed;
```

This prevents the first IRQ from being mistaken for a state change when the state is actually unchanged.

---

## 28. GPIO-to-IRQ Conversion

The driver calls:

```c
rgb->irq = gpiod_to_irq(rgb->button_gpiod);
```

Conceptually:

```text
Button GPIO descriptor
    |
    v
gpiod_to_irq()
    |
    v
Linux IRQ number
```

The returned IRQ number is a kernel identifier.

It is not necessarily equal to GPIO23.

---

## 29. Rising and Falling Edge IRQs

The driver requests:

```c
IRQF_TRIGGER_RISING |
IRQF_TRIGGER_FALLING
```

Both edges are needed to detect:

```text
press
release
```

For the active-low button:

```text
High -> Low
    = falling edge
    = pressed

Low -> High
    = rising edge
    = released
```

Software debounce determines the final stable logical state.

---

## 30. Probe Flow

The complete initialization flow is:

```text
rpi_btn_rgb_probe()
    |
    |-- devm_kzalloc()
    |-- platform_set_drvdata()
    |
    |-- read debounce-ms
    |-- clamp and convert debounce delay
    |
    |-- get red GPIO
    |-- get green GPIO
    |-- get blue GPIO
    |-- get button GPIO
    |
    |-- try hardware debounce
    |-- read initial button state
    |-- gpiod_to_irq()
    |
    |-- INIT_DELAYED_WORK()
    |-- register work cleanup action
    |-- devm_request_irq()
    |
    |-- color_index = RED
    |-- turn red LED on
    '-- probe complete
```

---

## 31. Initial LED State

At the end of probe:

```c
rgb->color_index = RPI_RGB_RED;
rpi_btn_rgb_set_color(rgb, rgb->color_index);
```

Therefore, successful driver binding produces:

```text
Red LED on
Green LED off
Blue LED off
```

This also provides a visible indication that probe completed.

---

## 32. Delayed Work Cleanup

The driver defines:

```c
rpi_btn_rgb_cancel_work()
```

It calls:

```c
cancel_delayed_work_sync(&rgb->debounce_work);
```

This safely handles:

```text
pending work
running work
```

The driver must not unload while its work function can still execute.

---

## 33. Cleanup Ordering

The cleanup action is registered before the device-managed IRQ is requested.

Device-managed resources are released in reverse order.

Therefore, removal occurs in this order:

```text
1. Free IRQ
2. Cancel delayed work
3. Release remaining resources
```

After the IRQ is freed, no new interrupt can schedule more work.

---

## 34. Remove Flow

The remove callback obtains private data with:

```c
platform_get_drvdata(pdev);
```

It turns off all LED channels:

```c
gpiod_set_value_cansleep(rgb->red_gpiod, 0);
gpiod_set_value_cansleep(rgb->green_gpiod, 0);
gpiod_set_value_cansleep(rgb->blue_gpiod, 0);
```

Most other resources are released automatically by the device-managed framework.

Conceptual flow:

```text
Driver removal
    |
    |-- stop/finalize device activity
    |-- turn all LED channels off
    |-- free IRQ
    |-- cancel delayed work
    |-- release GPIO descriptors
    '-- free private data
```

---

## 35. User-Space Interfaces

This driver intentionally does not register:

```text
Linux input device
Linux LED class device
character device
misc device
```

Therefore, it does not create:

```text
/dev/input/eventX
/sys/class/leds/*
/dev/rpi_btn_rgb_cycle
```

The main observation interfaces are:

```text
Physical RGB LED
dmesg
```

This project focuses on direct kernel-side interaction between one GPIO input and three GPIO outputs.

---

## 36. Makefile Design

The Makefile builds:

```text
rpi_btn_rgb_cycle.ko
rpi-btn-rgb-cycle.dtbo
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

## 37. Kernel Module Build

The module is declared with:

```make
obj-m := rpi_btn_rgb_cycle.o
```

The external-module build command is:

```make
$(MAKE) -C $(KDIR) M=$(PWD) modules
```

The default kernel build directory is:

```make
KDIR ?= /lib/modules/$(shell uname -r)/build
```

---

## 38. Device Tree Overlay Build

The Makefile uses:

```make
OVERLAY_SRC  := rpi-btn-rgb-cycle-overlay.dts
OVERLAY_DTBO := rpi-btn-rgb-cycle.dtbo
```

The compile command is:

```bash
dtc -@ -I dts -O dtb \
    -o rpi-btn-rgb-cycle.dtbo \
    rpi-btn-rgb-cycle-overlay.dts
```

Options:

| Option | Meaning |
|---|---|
| `-@` | Generate symbols required for overlays |
| `-I dts` | Input format is Device Tree source |
| `-O dtb` | Output format is Device Tree binary |
| `-o` | Select output file |

---

## 39. Build Requirements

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

Install it if necessary:

```bash
sudo apt update
sudo apt install device-tree-compiler
```

---

## 40. Build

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

Expected files:

```text
rpi_btn_rgb_cycle.ko
rpi-btn-rgb-cycle.dtbo
```

---

## 41. Install the Device Tree Overlay

Copy the overlay:

```bash
sudo cp rpi-btn-rgb-cycle.dtbo /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-btn-rgb-cycle
```

Reboot:

```bash
sudo reboot
```

The overlay name is the `.dtbo` filename without the extension.

---

## 42. Load the Driver

After reboot:

```bash
sudo insmod rpi_btn_rgb_cycle.ko
```

Check the module:

```bash
lsmod | grep rpi_btn_rgb_cycle
```

Check logs:

```bash
dmesg | tail -n 50
```

Expected messages include:

```text
Raspberry Pi Button + RGB cycle driver probe start
software debounce = 20 ms
initial button state = released
button IRQ number = ...
RGB color = red
Raspberry Pi Button + RGB cycle driver probe done
```

A hardware-debounce warning may also appear:

```text
GPIO hardware debounce not supported
```

This is not fatal.

---

## 43. Test the Color Cycle

After loading the driver:

```text
Red should be on initially.
```

Press and release the button repeatedly.

Expected sequence:

| Stable press count | LED color |
|---:|---|
| 0 | Red |
| 1 | Green |
| 2 | Blue |
| 3 | Red |
| 4 | Green |

The release event does not change the color.

---

## 44. Watch Kernel Logs

Run:

```bash
sudo dmesg -w
```

Press and release the button.

Expected messages:

```text
button pressed
RGB color = green
button released
```

Next press:

```text
button pressed
RGB color = blue
button released
```

Next press:

```text
button pressed
RGB color = red
button released
```

---

## 45. Test a Different Debounce Time

Edit:

```dts
debounce-ms = <20>;
```

For example:

```dts
debounce-ms = <50>;
```

Rebuild and reinstall:

```bash
make dtbo
sudo cp rpi-btn-rgb-cycle.dtbo /boot/firmware/overlays/
sudo reboot
```

Load the driver again:

```bash
sudo insmod rpi_btn_rgb_cycle.ko
```

Check:

```bash
dmesg | grep -i debounce
```

A longer debounce interval provides stronger filtering but adds more response latency.

---

## 46. Unload the Driver

Unload:

```bash
sudo rmmod rpi_btn_rgb_cycle
```

The remove callback turns all three LED channels off.

Check logs:

```bash
dmesg | tail
```

Expected:

```text
Raspberry Pi Button + RGB cycle driver removed
```

---

## 47. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-btn-rgb-cycle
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

## 48. Clean Build Output

Run:

```bash
make clean
```

This removes:

- `rpi_btn_rgb_cycle.ko`
- Kernel module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-btn-rgb-cycle.dtbo`

---

## 49. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the kernel module and Device Tree overlay |
| `make all` | Build the module and overlay |
| `make modules` | Build only `rpi_btn_rgb_cycle.ko` |
| `make dtbo` | Build only `rpi-btn-rgb-cycle.dtbo` |
| `make clean` | Remove generated module and overlay files |

The Makefile does not automatically:

- Install the overlay
- Modify `config.txt`
- Reboot the Raspberry Pi
- Load or unload the module
- Run the hardware test

---

## 50. Important APIs

### `module_platform_driver()`

Registers the platform driver:

```c
module_platform_driver(rpi_btn_rgb_driver);
```

### `devm_kzalloc()`

Allocates device-managed private data:

```c
devm_kzalloc(dev, sizeof(*rgb), GFP_KERNEL);
```

### `devm_gpiod_get()`

Obtains GPIO descriptors from Device Tree:

```c
devm_gpiod_get(dev, "red", GPIOD_OUT_LOW);
devm_gpiod_get(dev, "button", GPIOD_IN);
```

### `gpiod_set_value_cansleep()`

Sets an LED GPIO's logical value:

```c
gpiod_set_value_cansleep(gpiod, value);
```

### `gpiod_get_value_cansleep()`

Reads the logical button state:

```c
gpiod_get_value_cansleep(rgb->button_gpiod);
```

### `gpiod_to_irq()`

Converts the button GPIO to an IRQ:

```c
gpiod_to_irq(rgb->button_gpiod);
```

### `INIT_DELAYED_WORK()`

Initializes the debounce work item:

```c
INIT_DELAYED_WORK(
    &rgb->debounce_work,
    rpi_btn_rgb_debounce_work
);
```

### `mod_delayed_work()`

Queues or reschedules the debounce work:

```c
mod_delayed_work(
    system_wq,
    &rgb->debounce_work,
    rgb->debounce_delay
);
```

### `devm_request_irq()`

Requests both-edge GPIO interrupts:

```c
devm_request_irq(...);
```

### `cancel_delayed_work_sync()`

Cancels pending work and waits for running work:

```c
cancel_delayed_work_sync(&rgb->debounce_work);
```

### `devm_add_action_or_reset()`

Registers custom device-managed cleanup:

```c
devm_add_action_or_reset(
    dev,
    rpi_btn_rgb_cancel_work,
    rgb
);
```

---

## 51. Common Problems

### 51.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

The headers must match the running kernel.

### 51.2 `dtc` is missing

Install:

```bash
sudo apt update
sudo apt install device-tree-compiler
```

### 51.3 The module loads but `probe()` does not run

Possible causes:

- Overlay was not copied to `/boot/firmware/overlays/`
- `dtoverlay=rpi-btn-rgb-cycle` is missing
- The board was not rebooted
- Overlay failed to load
- `compatible` strings do not match

The required string is:

```text
zale,rpi-btn-rgb-cycle
```

### 51.4 A GPIO cannot be acquired

The driver expects:

```text
red-gpios
green-gpios
blue-gpios
button-gpios
```

Check the property names and whether another driver is using the GPIO.

### 51.5 The LED colors are reversed

Check the physical RGB module pin order.

Some modules do not use the same `R`, `G`, `B`, and common-pin layout.

### 51.6 The LED behaves in reverse

The supplied overlay assumes a common-cathode RGB LED.

For common-anode hardware, change the RGB GPIO flags to active low:

```dts
red-gpios = <&gpio 17 1>;
green-gpios = <&gpio 27 1>;
blue-gpios = <&gpio 22 1>;
```

Rebuild, reinstall, and reboot.

### 51.7 Button behavior is reversed

The supplied overlay assumes an active-low button:

```dts
button-gpios = <&gpio 23 1>;
```

For an active-high module, use:

```dts
button-gpios = <&gpio 23 0>;
```

### 51.8 One press changes several colors

Possible causes:

- Debounce time is too short
- Wiring is unstable
- Ground is poor
- Button module output is noisy

Try:

```dts
debounce-ms = <50>;
```

### 51.9 The button response feels slow

The debounce quiet period intentionally delays the response.

Try a smaller value such as:

```dts
debounce-ms = <10>;
```

Do not reduce it so far that bouncing returns.

### 51.10 Hardware debounce warning appears

This is expected on GPIO controllers that do not support hardware debounce.

The software debounce remains active.

### 51.11 No `/sys/class/leds/` entry appears

This is expected.

The driver controls GPIO outputs directly and does not register with the LED subsystem.

### 51.12 No `/dev/input/eventX` appears

This is expected.

The driver does not register an input device.

---

## 52. Recommended Study Flow

1. Verify the RGB LED and button wiring.
2. Understand common-cathode active-high LED logic.
3. Understand active-low button logic.
4. Read the Device Tree GPIO properties.
5. Compare the `compatible` strings.
6. Follow the GPIO acquisition sequence in `probe()`.
7. Understand GPIO-to-IRQ conversion.
8. Follow the short IRQ handler.
9. Understand how `mod_delayed_work()` restarts the debounce timer.
10. Follow the stable-state check in the work function.
11. Follow the color-index wraparound.
12. Build and install the overlay.
13. Load the module and test the physical button.
14. Watch logs with `dmesg -w`.
15. Experiment with different debounce values.
16. Unload the module and verify that all LEDs turn off.

---

## 53. Possible Next Improvements

After understanding this driver, useful extensions include:

- Register the RGB channels with the LED subsystem
- Register the button with the input subsystem
- Support yellow, cyan, magenta, and white
- Add a long press to turn all LEDs off
- Add a double press to select another mode
- Store the last color in a module parameter or NVMEM
- Add sysfs status for the current color
- Add debugfs counters for IRQs and debounce runs
- Support multiple buttons
- Add PWM brightness control
- Convert the RGB LED to the multicolor LED subsystem
- Add suspend and resume behavior
- Compare this direct-control design with separate button and LED drivers

---

## 54. Key Takeaways

- One platform driver controls one button and three LED GPIOs.
- Device Tree describes GPIO numbers, polarity, and debounce time.
- The driver and overlay bind through `zale,rpi-btn-rgb-cycle`.
- The RGB LED starts red after successful probe.
- Each stable press advances red, green, blue, then red again.
- Release events do not change the color.
- The hard IRQ handler only schedules delayed work.
- `mod_delayed_work()` restarts the debounce timer for every bounce edge.
- The delayed-work function reads the final stable button state.
- GPIO descriptor APIs handle active-high and active-low polarity.
- The driver directly controls GPIOs and creates no input or LED class interface.
- `cancel_delayed_work_sync()` is required for safe removal.
- The remove callback turns all LED channels off.
- The Makefile builds both `.ko` and `.dtbo` files.
