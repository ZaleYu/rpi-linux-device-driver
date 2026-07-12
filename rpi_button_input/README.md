# Raspberry Pi GPIO Button Input Driver

This project is a beginner-friendly Linux platform driver for a GPIO button connected to a Raspberry Pi.

It demonstrates the following Linux driver concepts:

- Platform driver
- Device Tree matching
- GPIO descriptor API
- GPIO-to-IRQ conversion
- Threaded IRQ handling
- Linux input subsystem
- Input events through `/dev/input/eventX`

The button is reported to Linux as:

```text
KEY_ENTER
```

You can observe button press and release events with:

```bash
sudo evtest
```

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand:

- How a Device Tree overlay describes a GPIO button
- How a platform driver matches a Device Tree node
- How `compatible` connects the Device Tree and the driver
- How `devm_gpiod_get()` obtains a GPIO descriptor
- How `button-gpios` is derived from the connection name `"button"`
- How active-low GPIO logic works
- How `gpiod_to_irq()` converts a GPIO into an IRQ number
- Why both rising-edge and falling-edge IRQ triggers are used
- What a threaded IRQ handler is
- Why sleeping APIs cannot be called from a hard IRQ handler
- Why `gpiod_get_value_cansleep()` is used in an IRQ thread
- How to register a Linux input device
- How to report `KEY_ENTER` press and release events
- Why `input_sync()` is required
- How Linux creates `/dev/input/eventX`
- How `devm_*()` APIs simplify cleanup
- How to build a kernel module and Device Tree overlay

This driver controls real GPIO hardware.

---

## 2. Driver Version

This is the basic threaded-IRQ version of the button driver.

Its event flow is:

```text
GPIO edge
    |
    v
Threaded IRQ handler
    |
    v
Read GPIO state
    |
    v
Report KEY_ENTER event
```

This version does not implement software debounce with `delayed_work`.

It only attempts optional GPIO-controller debounce through:

```c
gpiod_set_debounce()
```

If the Raspberry Pi GPIO controller does not support hardware debounce, the driver prints a warning and continues.

---

## 3. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- HW-483 button module or a compatible digital button module
- Jumper wires
- Matching Linux kernel headers
- Device Tree Compiler (`dtc`)
- `evtest` for testing input events

---

## 4. Hardware Connection

Connect the HW-483 button module as follows:

| Button pin | Raspberry Pi connection | Physical pin |
|---|---|---:|
| `S` / `OUT` | GPIO23 | Pin 16 |
| `+` / `VCC` | 3.3 V | Pin 17 |
| `-` / `GND` | Ground | Pin 20 |

Wiring diagram:

```text
HW-483 Button Module        Raspberry Pi

S / OUT   ----------------> GPIO23 / physical pin 16
+ / VCC   ----------------> 3.3 V  / physical pin 17
- / GND   ----------------> GND    / physical pin 20
```

Important:

```text
Raspberry Pi GPIO uses 3.3 V logic.
Do not connect a 5 V output directly to a Raspberry Pi GPIO.
```

---

## 5. Active-Low Button Logic

The Device Tree overlay uses:

```dts
button-gpios = <&gpio 23 1>;
```

The final value `1` means:

```text
GPIO_ACTIVE_LOW
```

The physical and logical values are:

| Physical GPIO level | Logical value returned by GPIO API | Meaning |
|---|---:|---|
| High | `0` | Released |
| Low | `1` | Pressed |

The driver reads the GPIO with:

```c
gpiod_get_value_cansleep()
```

Because the GPIO is active low, the GPIO descriptor layer performs the inversion automatically.

The driver can therefore use:

```text
1 = pressed
0 = released
```

---

## 6. Project Files

Recommended project structure:

```text
rpi_button_input/
├── rpi_button_input.c
├── rpi-button-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_button_threaded_irq_flow.png
```

| File | Description |
|---|---|
| `rpi_button_input.c` | Platform driver, threaded IRQ, and input-subsystem implementation |
| `rpi-button-overlay.dts` | Device Tree overlay for GPIO23 |
| `Makefile` | Builds the kernel module and Device Tree overlay |
| `README.md` | This document |
| `docs/rpi_button_threaded_irq_flow.png` | Architecture and event-flow diagram |

---

## 7. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_button_input.ko
rpi-button.dtbo
```

### `rpi_button_input.ko`

This is the loadable kernel module.

It contains:

- Platform driver registration
- Device Tree match table
- GPIO descriptor handling
- GPIO-to-IRQ conversion
- Threaded IRQ registration
- Input device registration
- Button event reporting

### `rpi-button.dtbo`

This is the compiled Device Tree overlay.

It tells the kernel:

- A GPIO button device exists
- The button uses GPIO23
- The GPIO is active low
- The device should bind to `zale,rpi-button-input`

---

## 8. Driver Architecture

The complete event path is:

```text
Physical Button
    |
    | electrical level changes
    v
GPIO23
    |
    v
GPIO Interrupt
    |
    v
rpi_button_irq_thread()
    |
    | gpiod_get_value_cansleep()
    v
Logical state
    |
    | 1 = pressed
    | 0 = released
    v
input_report_key(KEY_ENTER, pressed)
    |
    v
input_sync()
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

![Raspberry Pi Button Threaded IRQ Flow](docs/rpi_button_threaded_irq_flow.png)

---

## 9. Why This Is a Platform Driver

The button is connected directly to a Raspberry Pi GPIO.

It is not automatically discovered through a bus such as:

- USB
- PCIe
- I2C
- SPI

The Device Tree overlay creates a platform device.

The driver registers:

```c
static struct platform_driver rpi_button_driver = {
    .probe = rpi_button_probe,
    .remove = rpi_button_remove,
    .driver = {
        .name = "rpi_button_input",
        .of_match_table = rpi_button_of_match,
    },
};
```

When the Device Tree node matches the driver's table, the kernel calls:

```c
rpi_button_probe()
```

---

## 10. Device Tree Overlay

The overlay begins with:

```dts
/dts-v1/;
/plugin/;
```

Meaning:

| Statement | Meaning |
|---|---|
| `/dts-v1/;` | Device Tree source version 1 |
| `/plugin/;` | This file is a Device Tree overlay |

The overlay adds this node:

```dts
rpi_button: rpi-button {
    compatible = "zale,rpi-button-input";
    status = "okay";

    button-gpios = <&gpio 23 1>;
};
```

---

## 11. The `compatible` String

The Device Tree overlay contains:

```dts
compatible = "zale,rpi-button-input";
```

The driver contains:

```c
static const struct of_device_id rpi_button_of_match[] = {
    {
        .compatible = "zale,rpi-button-input",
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
rpi_button_probe()
```

The strings must match exactly.

---

## 12. GPIO Property Naming Rule

The driver requests:

```c
devm_gpiod_get(dev, "button", GPIOD_IN);
```

The GPIO descriptor API searches for:

```text
button-gpios
```

Naming rule:

```text
connection name: "button"
        |
        v
property name: button-gpios
```

If the property name is different, `devm_gpiod_get()` fails.

---

## 13. Private Driver Data

The driver stores all per-device state in:

```c
struct rpi_button {
    struct device *dev;
    struct gpio_desc *button_gpiod;
    int irq;
    struct input_dev *input;
};
```

| Member | Purpose |
|---|---|
| `dev` | Device object used for logging and resource ownership |
| `button_gpiod` | GPIO descriptor for the button |
| `irq` | Linux IRQ number generated from the GPIO |
| `input` | Linux input device |

One platform-device instance controls one button.

---

## 14. Probe Flow

The main initialization flow is:

```text
rpi_button_probe()
    |
    |-- devm_kzalloc()
    |-- platform_set_drvdata()
    |
    |-- devm_gpiod_get(..., GPIOD_IN)
    |-- gpiod_set_debounce()
    |-- gpiod_to_irq()
    |
    |-- devm_input_allocate_device()
    |-- configure input-device information
    |-- input_set_capability(EV_KEY, KEY_ENTER)
    |-- input_register_device()
    |
    |-- devm_request_threaded_irq()
    '-- probe complete
```

---

## 15. Device-Managed Memory

The driver allocates private data with:

```c
button = devm_kzalloc(dev, sizeof(*button), GFP_KERNEL);
```

`devm_kzalloc()` provides:

- Zero-initialized memory
- Automatic ownership by the device
- Automatic cleanup during device removal
- Simpler probe error handling

A normal allocation would require:

```c
kzalloc()
kfree()
```

With `devm_kzalloc()`, an explicit `kfree()` is not required.

---

## 16. Saving Driver Private Data

The driver calls:

```c
platform_set_drvdata(pdev, button);
```

This associates the private data structure with the platform device.

A later callback can retrieve it with:

```c
platform_get_drvdata(pdev);
```

The current `remove()` callback does not need it, but this is a standard platform-driver pattern.

---

## 17. Acquiring the GPIO

The driver calls:

```c
button->button_gpiod =
    devm_gpiod_get(dev, "button", GPIOD_IN);
```

Arguments:

| Argument | Meaning |
|---|---|
| `dev` | Device that owns the GPIO |
| `"button"` | GPIO connection name |
| `GPIOD_IN` | Configure the GPIO as input |

The corresponding Device Tree property is:

```text
button-gpios
```

Because this is a device-managed API, the GPIO descriptor is released automatically later.

---

## 18. Optional Hardware Debounce

The driver calls:

```c
gpiod_set_debounce(button->button_gpiod, 20000);
```

The debounce time is specified in microseconds:

```text
20000 microseconds = 20 milliseconds
```

The goal is to ask the GPIO controller to filter mechanical button bounce.

However, not all GPIO controllers support this feature.

If it is unsupported, the driver prints:

```text
GPIO debounce not supported
```

and continues.

This is not fatal.

Important limitation:

```text
This driver does not provide a software-debounce fallback.
```

Therefore, a bouncing button may still generate repeated events.

---

## 19. What Is Button Bounce?

A mechanical button may generate several rapid transitions during one press.

Example:

```text
High -> Low -> High -> Low -> Low
```

Without debounce, one press may generate:

```text
press
release
press
```

or more events.

This driver requests hardware debounce, but the Raspberry Pi GPIO controller may not support it.

A later version can add:

```text
delayed_work software debounce
```

to filter bounce reliably in software.

---

## 20. Converting GPIO to IRQ

The driver calls:

```c
button->irq = gpiod_to_irq(button->button_gpiod);
```

Conceptually:

```text
GPIO descriptor
    |
    v
gpiod_to_irq()
    |
    v
Linux IRQ number
```

The returned IRQ number is managed by the kernel.

It is not necessarily equal to GPIO23.

---

## 21. Linux Input Device Allocation

The driver allocates an input device with:

```c
button->input = devm_input_allocate_device(dev);
```

The driver then configures:

```c
button->input->name = "Raspberry Pi GPIO Button";
button->input->phys = "rpi-button/input0";
button->input->id.bustype = BUS_HOST;
button->input->id.vendor  = 0x0001;
button->input->id.product = 0x0001;
button->input->id.version = 0x0100;
```

The device name appears in:

```bash
cat /proc/bus/input/devices
sudo evtest
```

---

## 22. Declaring Input Capability

The driver calls:

```c
input_set_capability(
    button->input,
    EV_KEY,
    KEY_ENTER
);
```

Meaning:

```text
Event type: EV_KEY
Key code:   KEY_ENTER
```

This makes the GPIO button behave like an Enter key from the Linux input subsystem's point of view.

---

## 23. Registering the Input Device

The driver calls:

```c
input_register_device(button->input);
```

After registration, Linux creates an event device such as:

```text
/dev/input/event0
/dev/input/event1
/dev/input/event2
```

The exact event number depends on other input devices.

Do not assume a fixed number.

Use:

```bash
sudo evtest
```

to identify:

```text
Raspberry Pi GPIO Button
```

---

## 24. Why a Threaded IRQ Is Used

The handler reads the GPIO with:

```c
gpiod_get_value_cansleep()
```

The `_cansleep` suffix means the API may sleep.

Sleeping is not allowed in hard IRQ context.

Therefore, this driver uses:

```c
devm_request_threaded_irq()
```

with:

```text
primary hard IRQ handler = NULL
threaded handler         = rpi_button_irq_thread
```

Flow:

```text
GPIO interrupt occurs
    |
    v
Kernel wakes IRQ thread
    |
    v
rpi_button_irq_thread() runs
```

The threaded handler runs in a context where sleeping APIs are allowed.

---

## 25. Requesting the Threaded IRQ

The driver calls:

```c
devm_request_threaded_irq(
    dev,
    button->irq,
    NULL,
    rpi_button_irq_thread,
    IRQF_TRIGGER_RISING |
    IRQF_TRIGGER_FALLING |
    IRQF_ONESHOT,
    dev_name(dev),
    button
);
```

Arguments:

| Argument | Purpose |
|---|---|
| `dev` | Device that owns the IRQ |
| `button->irq` | IRQ number |
| `NULL` | No primary hard IRQ handler |
| `rpi_button_irq_thread` | Threaded IRQ handler |
| Trigger flags | Rising, falling, and one-shot behavior |
| `dev_name(dev)` | IRQ name |
| `button` | Private data passed to the handler |

---

## 26. Rising and Falling Edge Triggers

The driver requests:

```c
IRQF_TRIGGER_RISING |
IRQF_TRIGGER_FALLING
```

Both edges are needed because the driver reports:

```text
button press
button release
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

---

## 27. `IRQF_ONESHOT`

The driver also uses:

```c
IRQF_ONESHOT
```

This is commonly used with a threaded IRQ handler.

While the IRQ thread is running, the interrupt line remains masked.

This prevents the same IRQ from repeatedly re-entering while the threaded handler is still processing the previous event.

After the thread finishes, the IRQ can be enabled again.

---

## 28. Threaded IRQ Handler Flow

The handler is:

```c
rpi_button_irq_thread()
```

Flow:

```text
rpi_button_irq_thread()
    |
    |-- get struct rpi_button from data
    |-- gpiod_get_value_cansleep()
    |
    |-- input_report_key(KEY_ENTER, pressed)
    |-- input_sync()
    |
    |-- print pressed or released log
    '-- return IRQ_HANDLED
```

The private data is passed through the last argument of:

```c
devm_request_threaded_irq()
```

---

## 29. Reading the Logical GPIO State

The handler calls:

```c
pressed =
    gpiod_get_value_cansleep(button->button_gpiod);
```

Possible results:

| Return value | Meaning |
|---:|---|
| `1` | Button logically pressed |
| `0` | Button logically released |
| `< 0` | GPIO read error |

Because the Device Tree uses active low, the GPIO subsystem performs the polarity conversion.

---

## 30. Reporting a Key Event

The driver calls:

```c
input_report_key(
    button->input,
    KEY_ENTER,
    pressed
);
```

Values:

| `pressed` | Meaning |
|---:|---|
| `1` | `KEY_ENTER` pressed |
| `0` | `KEY_ENTER` released |

User space normally sees:

```text
EV_KEY KEY_ENTER 1
```

for a press and:

```text
EV_KEY KEY_ENTER 0
```

for a release.

---

## 31. Why `input_sync()` Is Required

After reporting the key state, the driver calls:

```c
input_sync(button->input);
```

Input events are delivered in groups.

`input_sync()` adds a synchronization event that tells user space:

```text
This input report is complete.
```

The normal sequence is:

```c
input_report_key(...);
input_sync(...);
```

---

## 32. Remove Flow

The remove callback is:

```c
static void rpi_button_remove(
    struct platform_device *pdev
)
```

Most resources are released automatically because the driver uses:

```c
devm_kzalloc()
devm_gpiod_get()
devm_input_allocate_device()
devm_request_threaded_irq()
```

Conceptually:

```text
Driver removal
    |
    |-- free threaded IRQ
    |-- release GPIO descriptor
    |-- release input-device resources
    '-- free private data
```

The callback mainly prints:

```text
Raspberry Pi GPIO button input driver removed
```

---

## 33. Makefile Design

The Makefile builds:

```text
rpi_button_input.ko
rpi-button.dtbo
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

## 34. Kernel Module Build

The module is declared with:

```make
obj-m := rpi_button_input.o
```

The build command is:

```make
$(MAKE) -C $(KDIR) M=$(PWD) modules
```

The default kernel build directory is:

```make
KDIR ?= /lib/modules/$(shell uname -r)/build
```

This builds against the running kernel.

---

## 35. Device Tree Overlay Build

The source is:

```text
rpi-button-overlay.dts
```

The output is:

```text
rpi-button.dtbo
```

The Makefile runs:

```bash
dtc -@ -I dts -O dtb \
    -o rpi-button.dtbo \
    rpi-button-overlay.dts
```

Options:

| Option | Meaning |
|---|---|
| `-@` | Generate overlay symbols |
| `-I dts` | Input is Device Tree source |
| `-O dtb` | Output is Device Tree binary |
| `-o` | Select output filename |

---

## 36. Build Requirements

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

Install required packages if necessary:

```bash
sudo apt update
sudo apt install device-tree-compiler evtest
```

---

## 37. Build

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
rpi_button_input.ko
rpi-button.dtbo
```

---

## 38. Install the Device Tree Overlay

Copy the overlay:

```bash
sudo cp rpi-button.dtbo /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-button
```

Reboot:

```bash
sudo reboot
```

The overlay name is the `.dtbo` filename without the extension.

---

## 39. Load the Driver

After reboot:

```bash
sudo insmod rpi_button_input.ko
```

Check the module:

```bash
lsmod | grep rpi_button_input
```

Check logs:

```bash
dmesg | tail -n 40
```

Expected messages include:

```text
Raspberry Pi GPIO button input driver probe start
button IRQ number = ...
Raspberry Pi GPIO button input driver probe done
```

You may also see:

```text
GPIO debounce not supported
```

This warning is not fatal.

---

## 40. Find the Input Device

Run:

```bash
cat /proc/bus/input/devices
```

Look for:

```text
N: Name="Raspberry Pi GPIO Button"
```

You can also run:

```bash
sudo evtest
```

Select:

```text
Raspberry Pi GPIO Button
```

The device node will be:

```text
/dev/input/eventX
```

The value of `X` is assigned dynamically.

---

## 41. Test with `evtest`

Run:

```bash
sudo evtest
```

Select the Raspberry Pi GPIO button.

Press the button.

Expected output:

```text
Event: type 1 (EV_KEY), code 28 (KEY_ENTER), value 1
Event: type 0 (EV_SYN), code 0 (SYN_REPORT), value 0
```

Release the button.

Expected output:

```text
Event: type 1 (EV_KEY), code 28 (KEY_ENTER), value 0
Event: type 0 (EV_SYN), code 0 (SYN_REPORT), value 0
```

---

## 42. Watch Kernel Logs

Run:

```bash
sudo dmesg -w
```

Press and release the button.

Expected messages:

```text
button pressed
button released
```

If button bounce is not filtered by hardware, you may see repeated messages.

---

## 43. Unload the Driver

Stop `evtest` first:

```text
Ctrl+C
```

Unload the module:

```bash
sudo rmmod rpi_button_input
```

Check:

```bash
lsmod | grep rpi_button_input
```

Check logs:

```bash
dmesg | tail
```

Expected message:

```text
Raspberry Pi GPIO button input driver removed
```

---

## 44. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-button
```

from:

```text
/boot/firmware/config.txt
```

Then reboot:

```bash
sudo reboot
```

The installed `.dtbo` file may remain in the overlay directory.

---

## 45. Clean Build Output

Run:

```bash
make clean
```

This removes:

- `rpi_button_input.ko`
- Module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-button.dtbo`

---

## 46. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the module and Device Tree overlay |
| `make all` | Build the module and Device Tree overlay |
| `make modules` | Build only `rpi_button_input.ko` |
| `make dtbo` | Build only `rpi-button.dtbo` |
| `make clean` | Remove generated module and overlay output |

The Makefile does not automatically:

- Install the overlay
- Modify `config.txt`
- Reboot the board
- Load the module
- Run `evtest`

---

## 47. Important APIs

### `module_platform_driver()`

Registers the platform driver:

```c
module_platform_driver(rpi_button_driver);
```

---

### `devm_kzalloc()`

Allocates device-managed private memory:

```c
devm_kzalloc(dev, sizeof(*button), GFP_KERNEL);
```

---

### `platform_set_drvdata()`

Associates private data with the platform device:

```c
platform_set_drvdata(pdev, button);
```

---

### `devm_gpiod_get()`

Gets the GPIO descriptor from Device Tree:

```c
devm_gpiod_get(dev, "button", GPIOD_IN);
```

---

### `gpiod_set_debounce()`

Requests hardware debounce:

```c
gpiod_set_debounce(gpiod, 20000);
```

---

### `gpiod_to_irq()`

Converts a GPIO into an IRQ:

```c
gpiod_to_irq(button->button_gpiod);
```

---

### `devm_input_allocate_device()`

Allocates an input device:

```c
devm_input_allocate_device(dev);
```

---

### `input_set_capability()`

Declares `KEY_ENTER` support:

```c
input_set_capability(input, EV_KEY, KEY_ENTER);
```

---

### `input_register_device()`

Registers the input device:

```c
input_register_device(input);
```

---

### `devm_request_threaded_irq()`

Registers a threaded IRQ handler:

```c
devm_request_threaded_irq(...);
```

---

### `gpiod_get_value_cansleep()`

Reads the logical GPIO state in sleepable context:

```c
gpiod_get_value_cansleep(button->button_gpiod);
```

---

### `input_report_key()`

Reports a key press or release:

```c
input_report_key(input, KEY_ENTER, pressed);
```

---

### `input_sync()`

Completes the input report:

```c
input_sync(input);
```

---

## 48. Common Problems

### 48.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

The headers must match the running kernel.

---

### 48.2 `dtc` is not installed

Install:

```bash
sudo apt update
sudo apt install device-tree-compiler
```

---

### 48.3 The module loads but `probe()` does not run

Possible causes:

- Overlay was not installed
- `dtoverlay=rpi-button` is missing
- The board was not rebooted
- Overlay failed to load
- `compatible` strings do not match

The matching string must be:

```text
zale,rpi-button-input
```

---

### 48.4 `failed to get button-gpios`

The driver expects:

```text
button-gpios
```

because it calls:

```c
devm_gpiod_get(dev, "button", GPIOD_IN);
```

Check the property name and GPIO controller reference.

---

### 48.5 Button behavior is reversed

The supplied overlay uses active low:

```dts
button-gpios = <&gpio 23 1>;
```

Use this when pressing the button drives the GPIO low.

If your hardware drives the GPIO high when pressed, use:

```dts
button-gpios = <&gpio 23 0>;
```

Rebuild and reinstall the overlay.

---

### 48.6 Hardware debounce warning appears

This warning may appear:

```text
GPIO debounce not supported
```

It means the GPIO controller does not implement hardware debounce.

The driver still runs.

However, this version may report duplicate events caused by button bounce.

---

### 48.7 One press creates several events

This is likely mechanical bounce.

This driver does not implement software debounce.

Use the later delayed-work version to filter bouncing reliably.

---

### 48.8 No `/dev/input/eventX` device appears

Check:

```bash
cat /proc/bus/input/devices
dmesg | tail -n 50
```

Possible causes:

- Probe failed
- GPIO could not be acquired
- `gpiod_to_irq()` failed
- Input registration failed
- IRQ registration failed

---

### 48.9 `evtest` cannot find the device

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
Raspberry Pi GPIO Button
```

Do not assume a fixed event number.

---

### 48.10 Overlay changes do not take effect

After editing the DTS:

```bash
make dtbo
sudo cp rpi-button.dtbo /boot/firmware/overlays/
sudo reboot
```

The boot firmware loads the installed `.dtbo`, not the source file in the project directory.

---

## 49. Recommended Study Flow

1. Verify the hardware wiring.
2. Understand active-low logic.
3. Read the Device Tree `compatible` and `button-gpios`.
4. Compare the Device Tree match string with the driver's match table.
5. Follow `rpi_button_probe()` step by step.
6. Understand why `gpiod_get_value_cansleep()` requires a threaded IRQ.
7. Build the module and overlay.
8. Install and activate the overlay.
9. Load the kernel module.
10. Find the input device with `evtest`.
11. Observe press and release events.
12. Check whether button bounce creates duplicate events.
13. Compare this version with a delayed-work debounce version.
14. Unload and clean the project.

Typical commands:

```bash
make
sudo cp rpi-button.dtbo /boot/firmware/overlays/
sudo reboot
sudo insmod rpi_button_input.ko
sudo evtest
sudo rmmod rpi_button_input
make clean
```

---

## 50. Possible Next Improvements

After understanding this driver, useful extensions include:

- Add delayed-work software debounce
- Read debounce time from Device Tree
- Support multiple buttons
- Make the key code configurable
- Add long-press detection
- Add double-click detection
- Add wake-up-from-suspend support
- Add button press counters through sysfs
- Add debugfs status information
- Connect the button to the RGB LED driver
- Compare this custom driver with the standard `gpio-keys` driver
- Add Device Tree schema documentation

---

## 51. Key Takeaways

- The Device Tree overlay describes the GPIO button hardware.
- The platform driver provides the software behavior.
- The `.dtbo` creates the platform device.
- The `.ko` provides the matching driver.
- The driver and overlay bind through the same `compatible` string.
- `devm_gpiod_get(dev, "button", ...)` searches for `button-gpios`.
- Active-low configuration converts physical low into logical pressed.
- `gpiod_to_irq()` converts the GPIO to a Linux IRQ number.
- Rising and falling edges report both press and release.
- A threaded IRQ is used because `gpiod_get_value_cansleep()` may sleep.
- `IRQF_ONESHOT` masks the IRQ while the thread is running.
- `input_report_key()` reports `KEY_ENTER`.
- `input_sync()` completes the input event report.
- Linux creates `/dev/input/eventX`.
- The event number is assigned dynamically.
- `evtest` is the recommended test tool.
- Hardware debounce may not be supported on Raspberry Pi GPIO.
- This version has no software-debounce fallback.
- Device-managed APIs simplify resource cleanup.
