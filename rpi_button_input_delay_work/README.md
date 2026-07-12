# Raspberry Pi GPIO Button Input delayed_work Driver

This project is a beginner-friendly Linux platform driver for a GPIO button connected to a Raspberry Pi.

It demonstrates a complete input-event path:

```text
Device Tree Overlay
        |
        v
Platform Driver
        |
        v
GPIO Descriptor API
        |
        v
GPIO Interrupt
        |
        v
delayed_work Software Debounce
        |
        v
Linux Input Subsystem
        |
        v
/dev/input/eventX
```

The driver reports the button as:

```text
KEY_ENTER
```

User space can observe press and release events with:

```bash
sudo evtest
```

---

## 1. Project Purpose

The purpose of this project is to help beginners understand:

- How a Device Tree overlay describes a GPIO button
- How a platform driver matches a Device Tree node
- How the `compatible` string connects hardware description and driver code
- How `devm_gpiod_get()` obtains a GPIO descriptor
- How `button-gpios` is related to the `"button"` connection name
- How GPIO active-low polarity is handled
- How `gpiod_to_irq()` converts a GPIO into an IRQ number
- Why both rising-edge and falling-edge interrupts are requested
- Why a hard IRQ handler should remain short
- How `mod_delayed_work()` implements software debounce
- Why repeated bounce edges restart the debounce delay
- Why the GPIO is read again after the debounce interval
- How the driver reports `KEY_ENTER` through the Linux input subsystem
- Why `input_sync()` is required after `input_report_key()`
- How `/dev/input/eventX` is created
- How device-managed resources simplify cleanup
- Why pending delayed work must be cancelled during driver removal
- How to build and install both the kernel module and Device Tree overlay

This project controls real GPIO hardware.

---

## 2. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- HW-483 button module or a compatible digital button module
- Jumper wires
- Kernel headers matching the running kernel
- Device Tree Compiler (`dtc`)
- `evtest` for input-event testing

The supplied example assumes this wiring:

| Button module pin | Raspberry Pi connection | Physical pin |
|---|---|---:|
| `S` / `OUT` | GPIO23 | Pin 16 |
| `+` / `VCC` | 3.3 V | Pin 17 |
| `-` / `GND` | Ground | Pin 20 |

---

## 3. Hardware Connection

Connect the button module as follows:

```text
HW-483 Button Module        Raspberry Pi

S / OUT   ----------------> GPIO23 / physical pin 16
+ / VCC   ----------------> 3.3 V  / physical pin 17
- / GND   ----------------> GND    / physical pin 20
```

Important:

```text
Use 3.3 V logic with Raspberry Pi GPIO.
Do not drive a Raspberry Pi GPIO with 5 V.
```

The supplied Device Tree overlay assumes:

```text
not pressed -> electrical high
pressed     -> electrical low
```

Therefore, the GPIO is configured as active low.

---

## 4. Active-Low Button Logic

The overlay contains:

```dts
button-gpios = <&gpio 23 1>;
```

The final value `1` means:

```text
GPIO_ACTIVE_LOW
```

Physical and logical values are therefore different:

| Physical GPIO level | Logical GPIO value | Button state |
|---|---:|---|
| High | `0` | Released |
| Low | `1` | Pressed |

The driver reads the logical value with:

```c
gpiod_get_value_cansleep()
```

Therefore, the driver can use a simple rule:

```text
1 = pressed
0 = released
```

The driver does not need to manually invert the GPIO value.

---

## 5. Project Files

Recommended project layout:

```text
rpi_button_input_delay_work/
├── rpi_button_input_delay_work.c
├── rpi-button-delay-work-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_button_input_delay_flow.png
```

| File | Description |
|---|---|
| `rpi_button_input_delay_work.c` | Platform driver, GPIO IRQ, debounce, and input-event implementation |
| `rpi-button-delay-work-overlay.dts` | Device Tree overlay for GPIO23 and debounce configuration |
| `Makefile` | Builds the kernel module and Device Tree overlay |
| `README.md` | This document |
| `docs/rpi_button_input_delay_flow.png` | Architecture and event-flow diagram |

---

## 6. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_button_input_delay_work.ko
rpi-button-delay-work.dtbo
```

### `rpi_button_input_delay_work.ko`

This kernel module contains:

- Platform driver registration
- Device Tree match table
- GPIO descriptor acquisition
- GPIO-to-IRQ conversion
- IRQ handler
- Delayed-work debounce logic
- Input device registration
- Key event reporting

### `rpi-button-delay-work.dtbo`

This Device Tree overlay describes:

- The GPIO button device
- The driver-compatible string
- GPIO23 as the button input
- Active-low polarity
- A 20 ms debounce interval

Both files are needed for the complete example.

---

## 7. Driver Architecture

The complete event path is:

```text
Physical Button
    |
    | electrical edge
    v
GPIO23
    |
    v
GPIO Interrupt Controller
    |
    v
rpi_button_irq_handler()
    |
    | mod_delayed_work()
    v
20 ms quiet period
    |
    v
rpi_button_debounce_work()
    |
    | read stable logical GPIO state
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

![Raspberry Pi Button Input Flow](docs/rpi_button_input_delay_flow.png)

---

## 8. Why This Is a Platform Driver

The button is connected directly to a Raspberry Pi GPIO.

It is not automatically discovered through a bus such as:

- USB
- PCIe
- I2C
- SPI

The Device Tree overlay creates a platform device that describes the button.

The driver registers:

```c
static struct platform_driver rpi_button_driver = {
    .probe = rpi_button_probe,
    .remove = rpi_button_remove,
    .driver = {
        .name = "rpi_button_input_delay_work",
        .of_match_table = rpi_button_of_match,
    },
};
```

The platform bus compares the Device Tree node with the driver's match table.

When the strings match, the kernel calls:

```c
rpi_button_probe()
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
| `/plugin/;` | Declares that this source is an overlay |

The root declares:

```dts
compatible = "brcm,bcm2835";
```

The overlay adds a button node under `/`:

```dts
rpi_button: rpi-button {
    compatible = "zale,rpi-button-input-delay-work";
    status = "okay";

    button-gpios = <&gpio 23 1>;
    debounce-ms = <20>;
};
```

---

## 10. The `compatible` Matching Rule

The Device Tree overlay contains:

```dts
compatible = "zale,rpi-button-input-delay-work";
```

The driver match table contains:

```c
static const struct of_device_id rpi_button_of_match[] = {
    {
        .compatible = "zale,rpi-button-input-delay-work",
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

If they differ by even one character, the kernel will not bind the device to this driver.

---

## 11. GPIO Property Naming Rule

The driver requests:

```c
devm_gpiod_get(dev, "button", GPIOD_IN);
```

The GPIO descriptor API automatically searches for:

```text
button-gpios
```

Naming rule:

```text
connection name: "button"
        |
        v
Device Tree property: button-gpios
```

If the Device Tree property is renamed to something else, the driver must use the matching connection name.

---

## 12. The `debounce-ms` Property

The overlay contains:

```dts
debounce-ms = <20>;
```

The driver reads it with:

```c
of_property_read_u32(
    dev->of_node,
    "debounce-ms",
    &debounce_ms
);
```

If the property is absent, the driver's default remains:

```text
20 ms
```

The driver limits the value:

```text
minimum: 1 ms
maximum: 200 ms
```

Values outside that range are clamped.

Examples:

```text
debounce-ms = <0>   -> driver uses 1 ms
debounce-ms = <20>  -> driver uses 20 ms
debounce-ms = <500> -> driver uses 200 ms
```

---

## 13. What Is Button Bounce?

A mechanical button does not usually change cleanly from one state to another.

A real press may look like:

```text
High -> Low -> High -> Low -> High -> Low
```

for a short time before becoming stable.

Without debounce, one physical press can generate several interrupts and several key events.

Example without debounce:

```text
one press
    |
    +-- press event
    +-- release event
    +-- press event
    +-- release event
    '-- press event
```

The purpose of debounce is to report only the final stable state.

---

## 14. Software Debounce Strategy

This driver uses a quiet-period debounce strategy.

When an interrupt occurs:

```text
schedule work 20 ms later
```

If another edge occurs before the 20 ms expires:

```text
restart the 20 ms delay
```

Only after the signal remains quiet for 20 ms does the work function run.

Example:

```text
edge 1 at 0 ms
    -> work scheduled for 20 ms

edge 2 at 4 ms
    -> work moved to 24 ms

edge 3 at 8 ms
    -> work moved to 28 ms

no more edges
    -> work runs at approximately 28 ms
```

The work function then reads the final stable GPIO state.

---

## 15. Why `mod_delayed_work()` Is Used

The IRQ handler calls:

```c
mod_delayed_work(
    system_wq,
    &button->debounce_work,
    button->debounce_delay
);
```

`mod_delayed_work()` is useful because it handles both cases:

```text
Work is not pending
    -> queue it

Work is already pending
    -> move its execution time
```

This behavior is ideal for debounce.

Each new bounce edge restarts the quiet-period timer.

---

## 16. Private Driver Data

The driver uses:

```c
struct rpi_button {
    struct device *dev;
    struct gpio_desc *button_gpiod;
    int irq;
    struct input_dev *input;
    struct delayed_work debounce_work;
    unsigned long debounce_delay;
    int last_pressed;
};
```

| Member | Purpose |
|---|---|
| `dev` | Device used for logging and device-managed APIs |
| `button_gpiod` | GPIO descriptor for GPIO23 |
| `irq` | IRQ number converted from the GPIO |
| `input` | Linux input device |
| `debounce_work` | Delayed work used for software debounce |
| `debounce_delay` | Debounce interval in jiffies |
| `last_pressed` | Last stable logical state |

One platform-device instance controls one button.

---

## 17. Probe Flow

The main initialization function is:

```c
rpi_button_probe()
```

Its flow is:

```text
rpi_button_probe()
    |
    |-- devm_kzalloc()
    |-- platform_set_drvdata()
    |
    |-- read debounce-ms
    |-- clamp debounce range
    |-- convert milliseconds to jiffies
    |
    |-- devm_gpiod_get(..., GPIOD_IN)
    |-- try gpiod_set_debounce()
    |-- read initial GPIO state
    |
    |-- gpiod_to_irq()
    |
    |-- devm_input_allocate_device()
    |-- configure input-device identity
    |-- input_set_capability(EV_KEY, KEY_ENTER)
    |-- input_register_device()
    |
    |-- INIT_DELAYED_WORK()
    |-- register delayed-work cleanup action
    |
    |-- devm_request_irq()
    '-- probe complete
```

---

## 18. Device-Managed Memory

The driver allocates private data with:

```c
button = devm_kzalloc(dev, sizeof(*button), GFP_KERNEL);
```

Advantages:

- Memory starts initialized to zero
- Memory belongs to the device
- Memory is automatically released when the device is removed
- Probe error handling is simpler

Without device-managed allocation, the driver would need:

```c
kzalloc()
kfree()
```

---

## 19. Reading the Debounce Time

The driver starts with:

```c
u32 debounce_ms = 20;
```

Then it attempts to read the Device Tree value:

```c
of_property_read_u32(
    dev->of_node,
    "debounce-ms",
    &debounce_ms
);
```

The return value is intentionally not treated as a fatal error.

If the property is missing, the default value remains valid.

The delay is converted to kernel jiffies:

```c
button->debounce_delay = msecs_to_jiffies(debounce_ms);
```

Many kernel scheduling APIs use jiffies instead of milliseconds.

---

## 20. Acquiring the GPIO

The driver calls:

```c
button->button_gpiod =
    devm_gpiod_get(dev, "button", GPIOD_IN);
```

Meaning:

| Argument | Purpose |
|---|---|
| `dev` | Device that owns the GPIO |
| `"button"` | Connection name |
| `GPIOD_IN` | Configure GPIO as input |

The corresponding Device Tree property must be:

```text
button-gpios
```

Because this is a device-managed API, the GPIO descriptor is automatically released later.

---

## 21. Optional Hardware Debounce

The driver calls:

```c
gpiod_set_debounce(
    button->button_gpiod,
    debounce_ms * 1000
);
```

The API receives microseconds.

For a 20 ms debounce:

```text
20 ms * 1000 = 20000 microseconds
```

Some GPIO controllers support hardware debounce.

The Raspberry Pi GPIO controller may not support it.

Therefore, failure is only reported as a warning:

```text
GPIO hardware debounce not supported
```

The driver continues because software debounce is already implemented.

---

## 22. Reading the Initial State

Before enabling the IRQ, the driver reads the current logical button state:

```c
initial_state =
    gpiod_get_value_cansleep(button->button_gpiod);
```

It stores:

```c
button->last_pressed = !!initial_state;
```

This avoids a false first event.

Without an initial state, the driver might incorrectly report a change even though the button state did not actually change.

The `!!` converts any non-zero logical value to exactly:

```text
1
```

and zero remains:

```text
0
```

---

## 23. Converting GPIO to IRQ

The driver converts the GPIO descriptor to an interrupt number:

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

The returned IRQ number is a kernel IRQ identifier.

It is not necessarily the same as GPIO23.

---

## 24. Linux Input Device Allocation

The driver allocates an input device with:

```c
button->input = devm_input_allocate_device(dev);
```

It then sets identifying information:

```c
button->input->name = "Raspberry Pi GPIO Button";
button->input->phys = "rpi-button/input0";
button->input->id.bustype = BUS_HOST;
button->input->id.vendor  = 0x0001;
button->input->id.product = 0x0002;
button->input->id.version = 0x0200;
```

The name appears in tools such as:

```bash
cat /proc/bus/input/devices
sudo evtest
```

---

## 25. Declaring Input Capability

The driver declares:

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

The input subsystem then knows that this device can generate Enter-key press and release events.

---

## 26. Registering the Input Device

The driver calls:

```c
input_register_device(button->input);
```

After registration, Linux input core creates an event interface such as:

```text
/dev/input/event0
/dev/input/event1
/dev/input/event2
```

The exact event number depends on other input devices already registered.

Do not assume that the button is always `event0`.

Use:

```bash
sudo evtest
```

or:

```bash
cat /proc/bus/input/devices
```

to identify the correct device.

---

## 27. Initializing Delayed Work

The driver initializes:

```c
INIT_DELAYED_WORK(
    &button->debounce_work,
    rpi_button_debounce_work
);
```

Important:

```text
INIT_DELAYED_WORK() only initializes the work object.
It does not schedule the work.
```

The IRQ handler schedules or reschedules it later.

---

## 28. IRQ Handler Design

The hard IRQ handler is:

```c
static irqreturn_t rpi_button_irq_handler(
    int irq,
    void *data
)
```

Its only main action is:

```c
mod_delayed_work(...)
```

The handler does not:

- Read the GPIO
- Sleep
- Report an input event
- Perform long processing
- Allocate memory

This keeps interrupt handling short.

General rule:

```text
Hard IRQ context
    |
    v
Do the minimum required work
    |
    v
Defer slower processing
```

---

## 29. Rising and Falling Edge Interrupts

The driver requests:

```c
IRQF_TRIGGER_RISING |
IRQF_TRIGGER_FALLING
```

Both edges are required because the driver reports:

```text
button press
button release
```

For an active-low button:

```text
High -> Low
    = physical falling edge
    = logical pressed

Low -> High
    = physical rising edge
    = logical released
```

Mechanical bounce may generate several edges during one press or release.

The debounce logic filters them.

---

## 30. Requesting the IRQ

The driver calls:

```c
devm_request_irq(
    dev,
    button->irq,
    rpi_button_irq_handler,
    IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING,
    dev_name(dev),
    button
);
```

Arguments:

| Argument | Meaning |
|---|---|
| `dev` | Device that owns the IRQ |
| `button->irq` | IRQ number |
| `rpi_button_irq_handler` | Hard IRQ handler |
| Trigger flags | Interrupt on both signal edges |
| `dev_name(dev)` | IRQ name |
| `button` | Private data passed to the handler |

Because this is device-managed, the IRQ is automatically freed on device removal.

---

## 31. Debounce Work Function

After the GPIO remains quiet for the debounce interval, the kernel runs:

```c
rpi_button_debounce_work()
```

Flow:

```text
Convert work_struct to delayed_work
    |
    v
Use container_of() to get struct rpi_button
    |
    v
Read logical GPIO state
    |
    v
Compare with last_pressed
    |
    +-- same -> ignore duplicate state
    |
    '-- different
          |
          v
      save new state
          |
          v
      input_report_key()
          |
          v
      input_sync()
```

---

## 32. `to_delayed_work()` and `container_of()`

The work callback receives:

```c
struct work_struct *work
```

The driver first converts it:

```c
dwork = to_delayed_work(work);
```

Then it retrieves the parent structure:

```c
button = container_of(
    dwork,
    struct rpi_button,
    debounce_work
);
```

Conceptually:

```text
work_struct pointer
    |
    v
delayed_work pointer
    |
    v
struct rpi_button pointer
```

The parent structure gives access to:

- GPIO descriptor
- Input device
- Previous stable state
- Device object

---

## 33. Reading GPIO in Process Context

The debounce work function uses:

```c
gpiod_get_value_cansleep()
```

The `_cansleep` suffix means the operation may sleep.

This is safe because delayed work runs in process context.

It would not be appropriate to call this function directly from a hard IRQ handler.

That is another reason the driver defers GPIO reading to delayed work.

---

## 34. Stable-State Comparison

The work function compares:

```c
if (pressed == button->last_pressed)
    return;
```

This prevents duplicate input events.

Example:

```text
Last stable state: released

Several bounce IRQs occur.
After 20 ms, GPIO still reads released.

Result:
    no event is reported
```

Only a real stable transition is reported.

---

## 35. Reporting a Key Event

The driver reports:

```c
input_report_key(
    button->input,
    KEY_ENTER,
    pressed
);
```

Values:

| `pressed` | Input event meaning |
|---:|---|
| `1` | `KEY_ENTER` pressed |
| `0` | `KEY_ENTER` released |

The driver then calls:

```c
input_sync(button->input);
```

`input_sync()` marks the end of the current input-event group.

User space normally receives:

```text
EV_KEY KEY_ENTER 1
EV_SYN SYN_REPORT 0
```

for a press, and:

```text
EV_KEY KEY_ENTER 0
EV_SYN SYN_REPORT 0
```

for a release.

---

## 36. Why `input_sync()` Is Required

Input events may be reported in groups.

`input_report_key()` adds the key event, but user space needs a synchronization event to know that the group is complete.

Therefore, the normal sequence is:

```c
input_report_key(...);
input_sync(...);
```

Without `input_sync()`, user-space event delivery may not behave as expected.

---

## 37. Delayed Work Cleanup

The driver defines:

```c
static void rpi_button_cancel_work(void *data)
```

It calls:

```c
cancel_delayed_work_sync(
    &button->debounce_work
);
```

This handles two cases:

```text
Delayed work is pending
    -> cancel it

Delayed work is currently running
    -> wait for it to finish
```

This is required because module code must not be unloaded while a work function can still execute.

---

## 38. Why the Cleanup Action Is Registered Before the IRQ

The driver registers the delayed-work cleanup action before requesting the device-managed IRQ:

```text
register delayed-work cleanup action
request device-managed IRQ
```

Device-managed resources are released in reverse order.

Therefore, removal becomes:

```text
free IRQ first
cancel delayed work second
```

This order is important.

After the IRQ is freed, no new interrupt can schedule more delayed work.

Then pending work can be cancelled safely.

---

## 39. `devm_add_action_or_reset()`

The driver calls:

```c
devm_add_action_or_reset(
    dev,
    rpi_button_cancel_work,
    button
);
```

This registers a custom device-managed cleanup action.

If registration succeeds:

```text
the action runs when the device is removed
```

If registration itself fails:

```text
the action is executed immediately
```

That is the meaning of the `_or_reset` suffix.

---

## 40. Remove Flow

The driver's remove callback is:

```c
static void rpi_button_remove(
    struct platform_device *pdev
)
```

Most cleanup is performed automatically.

Conceptually:

```text
rpi_button_remove()
    |
    v
device-managed cleanup begins
    |
    |-- free GPIO IRQ
    |-- cancel delayed work
    |-- unregister/release input-device resources
    |-- release GPIO descriptor
    '-- free private memory
```

The driver logs:

```text
Raspberry Pi GPIO button delayed_work driver removed
```

---

## 41. Makefile Design

The Makefile builds two outputs:

```text
rpi_button_input_delay_work.ko
rpi-button-delay-work.dtbo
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

## 42. Kernel Module Build

The kernel module is declared with:

```make
obj-m := rpi_button_input.o
```

The external module command is:

```make
$(MAKE) -C $(KDIR) M=$(PWD) modules
```

The default kernel build directory is:

```make
KDIR ?= /lib/modules/$(shell uname -r)/build
```

This builds against the currently running kernel.

---

## 43. Device Tree Overlay Build

The source file is:

```text
rpi-button-delay-work-overlay.dts
```

The generated file is:

```text
rpi-button-delay-work.dtbo
```

The Makefile runs:

```bash
dtc -@ -I dts -O dtb \
    -o rpi-button-delay-work.dtbo \
    rpi-button-delay-work-overlay.dts
```

Options:

| Option | Meaning |
|---|---|
| `-@` | Generate symbols required for overlay linking |
| `-I dts` | Input format is Device Tree source |
| `-O dtb` | Output format is Device Tree binary |
| `-o` | Specify the output file |

---

## 44. Build Requirements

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

Install it if necessary:

```bash
sudo apt update
sudo apt install device-tree-compiler
```

Install `evtest`:

```bash
sudo apt install evtest
```

---

## 45. Build

Build both outputs:

```bash
make
```

Build only the kernel module:

```bash
make modules
```

Build only the Device Tree overlay:

```bash
make dtbo
```

Expected output:

```text
rpi_button_input_delay_work.ko
rpi-button-delay-work.dtbo
```

---

## 46. Install the Device Tree Overlay

Copy the generated overlay:

```bash
sudo cp rpi-button-delay-work.dtbo /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-button-delay-work
```

The overlay name is the `.dtbo` filename without the extension.

Reboot:

```bash
sudo reboot
```

After reboot, the overlay creates the platform device.

---

## 47. Load the Driver

After reboot:

```bash
sudo insmod rpi_button_input_delay_work.ko
```

Check the loaded module:

```bash
lsmod | grep rpi_button_input_delay_work
```

Check kernel messages:

```bash
dmesg | tail -n 40
```

Expected messages include:

```text
Raspberry Pi GPIO button delayed_work driver probe start
software debounce = 20 ms
initial button state = released
button IRQ number = ...
Raspberry Pi GPIO button delayed_work driver probe done
```

A warning similar to this may appear:

```text
GPIO hardware debounce not supported
```

This is normally acceptable because the driver uses software debounce.

---

## 48. Find the Input Device

List input devices:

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

Select the entry named:

```text
Raspberry Pi GPIO Button
```

The corresponding event node may be:

```text
/dev/input/eventX
```

where `X` depends on the system.

---

## 49. Test with `evtest`

Run:

```bash
sudo evtest
```

Select:

```text
Raspberry Pi GPIO Button
```

Press the button.

Expected events:

```text
Event: time ..., type 1 (EV_KEY), code 28 (KEY_ENTER), value 1
Event: time ..., type 0 (EV_SYN), code 0 (SYN_REPORT), value 0
```

Release the button.

Expected events:

```text
Event: time ..., type 1 (EV_KEY), code 28 (KEY_ENTER), value 0
Event: time ..., type 0 (EV_SYN), code 0 (SYN_REPORT), value 0
```

Meaning:

| Value | Meaning |
|---:|---|
| `1` | Press |
| `0` | Release |

---

## 50. Watch Kernel Logs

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

Because debounce is active, one normal press should not produce many repeated state-change messages.

---

## 51. Test a Different Debounce Time

Edit:

```dts
debounce-ms = <20>;
```

For example:

```dts
debounce-ms = <50>;
```

Then rebuild and reinstall:

```bash
make dtbo
sudo cp rpi-button-delay-work.dtbo /boot/firmware/overlays/
sudo reboot
```

Reload the driver:

```bash
sudo insmod rpi_button_input_delay_work.ko
```

Check:

```bash
dmesg | grep -i debounce
```

Expected:

```text
software debounce = 50 ms
```

A larger value filters longer bouncing periods but also adds more input latency.

---

## 52. Unload the Driver

Stop `evtest` first:

```text
Ctrl+C
```

Then unload:

```bash
sudo rmmod rpi_button_input_delay_work
```

Check:

```bash
lsmod | grep rpi_button_input_delay_work
```

The command should return no matching module.

Check logs:

```bash
dmesg | tail
```

Expected:

```text
Raspberry Pi GPIO button delayed_work driver removed
```

---

## 53. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-button-delay-work
```

from:

```text
/boot/firmware/config.txt
```

Then reboot:

```bash
sudo reboot
```

The `.dtbo` file may remain installed, but it will not be applied without the configuration entry.

---

## 54. Clean Build Output

Run:

```bash
make clean
```

This removes:

- `rpi_button_input_delay_work.ko`
- Kernel module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-button-delay-work.dtbo`

---

## 55. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the module and Device Tree overlay |
| `make all` | Build the module and Device Tree overlay |
| `make modules` | Build only `rpi_button_input_delay_work.ko` |
| `make dtbo` | Build only `rpi-button-delay-work.dtbo` |
| `make clean` | Remove module build output and generated overlay |

The supplied Makefile does not automatically:

- Install the overlay
- Edit `config.txt`
- Reboot the Raspberry Pi
- Load the module
- Run `evtest`

Those steps are performed manually.

---

## 56. Important APIs

### `module_platform_driver()`

Registers the platform driver and generates the normal module init and exit code:

```c
module_platform_driver(rpi_button_driver);
```

---

### `devm_kzalloc()`

Allocates zero-initialized device-managed private memory:

```c
devm_kzalloc(dev, sizeof(*button), GFP_KERNEL);
```

---

### `of_property_read_u32()`

Reads the optional debounce value from Device Tree:

```c
of_property_read_u32(
    dev->of_node,
    "debounce-ms",
    &debounce_ms
);
```

---

### `devm_gpiod_get()`

Obtains and configures the button GPIO:

```c
devm_gpiod_get(dev, "button", GPIOD_IN);
```

---

### `gpiod_set_debounce()`

Requests hardware debounce from the GPIO controller:

```c
gpiod_set_debounce(gpiod, debounce_us);
```

Failure is non-fatal in this driver.

---

### `gpiod_get_value_cansleep()`

Reads the logical GPIO state in a sleepable context:

```c
gpiod_get_value_cansleep(button->button_gpiod);
```

---

### `gpiod_to_irq()`

Converts a GPIO descriptor into an IRQ number:

```c
gpiod_to_irq(button->button_gpiod);
```

---

### `devm_input_allocate_device()`

Allocates a device-managed input device:

```c
devm_input_allocate_device(dev);
```

---

### `input_set_capability()`

Declares that the device can report `KEY_ENTER`:

```c
input_set_capability(input, EV_KEY, KEY_ENTER);
```

---

### `input_register_device()`

Registers the device with Linux input core:

```c
input_register_device(input);
```

---

### `INIT_DELAYED_WORK()`

Initializes the software-debounce work item:

```c
INIT_DELAYED_WORK(
    &button->debounce_work,
    rpi_button_debounce_work
);
```

---

### `mod_delayed_work()`

Queues or reschedules delayed work:

```c
mod_delayed_work(
    system_wq,
    &button->debounce_work,
    button->debounce_delay
);
```

---

### `devm_request_irq()`

Requests a device-managed GPIO IRQ:

```c
devm_request_irq(...);
```

---

### `input_report_key()`

Reports a key press or release:

```c
input_report_key(input, KEY_ENTER, pressed);
```

---

### `input_sync()`

Completes the input-event group:

```c
input_sync(input);
```

---

### `cancel_delayed_work_sync()`

Cancels pending work and waits for running work:

```c
cancel_delayed_work_sync(&button->debounce_work);
```

---

### `devm_add_action_or_reset()`

Registers a custom device-managed cleanup action:

```c
devm_add_action_or_reset(
    dev,
    rpi_button_cancel_work,
    button
);
```

---

## 57. Common Problems

### 57.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

The headers must match the running kernel.

---

### 57.2 `dtc` is not installed

Install:

```bash
sudo apt update
sudo apt install device-tree-compiler
```

---

### 57.3 The module loads but `probe()` does not run

Possible causes:

- Overlay was not installed
- `dtoverlay=rpi-button-delay-work` is missing
- Raspberry Pi was not rebooted
- Overlay failed to load
- `compatible` strings do not match
- Device Tree node status is not `"okay"`

Check:

```bash
dmesg | grep -i rpi_button_input_delay_work
```

The matching string must be:

```text
zale,rpi-button-input-delay-work
```

---

### 57.4 `failed to get button-gpios`

The driver expects:

```text
button-gpios
```

because it calls:

```c
devm_gpiod_get(dev, "button", GPIOD_IN);
```

Check the property spelling and GPIO controller reference.

---

### 57.5 Button state is reversed

The supplied overlay uses active low:

```dts
button-gpios = <&gpio 23 1>;
```

Use this when:

```text
pressed = electrical low
```

If your hardware outputs high when pressed, use active high:

```dts
button-gpios = <&gpio 23 0>;
```

Rebuild and reinstall the overlay after changing it.

---

### 57.6 No input device appears

Check:

```bash
cat /proc/bus/input/devices
dmesg | tail -n 50
```

Possible causes:

- Probe failed before `input_register_device()`
- GPIO could not be acquired
- GPIO-to-IRQ conversion failed
- IRQ request failed
- Overlay is not active

---

### 57.7 `evtest` does not show the button

Install:

```bash
sudo apt install evtest
```

Run as root:

```bash
sudo evtest
```

Look for:

```text
Raspberry Pi GPIO Button
```

Do not assume a fixed `/dev/input/eventX` number.

---

### 57.8 One press still produces repeated events

Possible causes:

- Debounce interval is too short
- Wiring is unstable
- Button module power is noisy
- Ground connection is poor
- The module contains unusual output circuitry

Try:

```dts
debounce-ms = <50>;
```

Then rebuild, reinstall, and reboot.

---

### 57.9 Press or release feels delayed

Software debounce intentionally waits before reporting a stable state.

A 20 ms setting adds approximately 20 ms of quiet-period delay.

Reduce carefully:

```dts
debounce-ms = <10>;
```

Too small a value may allow bounce events through.

---

### 57.10 Hardware debounce warning appears

A message such as:

```text
GPIO hardware debounce not supported
```

is not fatal.

The driver continues using delayed-work software debounce.

---

### 57.11 `rmmod` reports the module is in use

Stop programs using the input device, such as:

```text
evtest
```

Then retry:

```bash
sudo rmmod rpi_button_input_delay_work
```

---

### 57.12 Overlay changes do not take effect

After editing the DTS:

```bash
make dtbo
sudo cp rpi-button-delay-work.dtbo /boot/firmware/overlays/
sudo reboot
```

The firmware loads the installed `.dtbo`, not the project source file.

---

## 58. Recommended Study Flow

### Step 1: Understand the wiring

Confirm:

```text
OUT -> GPIO23
VCC -> 3.3 V
GND -> GND
```

### Step 2: Understand active-low logic

Review:

```text
physical low -> logical 1 -> pressed
```

### Step 3: Read the Device Tree overlay

Focus on:

```dts
compatible
button-gpios
debounce-ms
```

### Step 4: Compare the match strings

Verify:

```text
zale,rpi-button-input-delay-work
```

appears in both the driver and overlay.

### Step 5: Follow `probe()`

Trace:

```text
GPIO -> IRQ -> input device -> delayed work -> IRQ registration
```

### Step 6: Build both outputs

```bash
make
```

### Step 7: Install and enable the overlay

```bash
sudo cp rpi-button-delay-work.dtbo /boot/firmware/overlays/
sudo nano /boot/firmware/config.txt
sudo reboot
```

### Step 8: Load the module

```bash
sudo insmod rpi_button_input_delay_work.ko
```

### Step 9: Verify logs

```bash
dmesg | tail -n 40
```

### Step 10: Test input events

```bash
sudo evtest
```

### Step 11: Experiment with debounce time

Try:

```dts
debounce-ms = <10>;
debounce-ms = <20>;
debounce-ms = <50>;
```

### Step 12: Clean up

```bash
sudo rmmod rpi_button_input_delay_work
make clean
```

---

## 59. Possible Next Improvements

After understanding this driver, useful extensions include:

- Make the key code configurable through Device Tree
- Support multiple buttons
- Use the `gpio-keys` binding for comparison
- Add long-press detection
- Add double-click detection
- Add key-repeat behavior
- Report different keys for different GPIOs
- Add wake-up-from-suspend support
- Add runtime power management
- Add press counters through sysfs
- Add debugfs state information
- Connect button events to the RGB LED driver
- Use button events to cycle red, green, and blue
- Add a user-space event-monitor application
- Add Device Tree schema documentation
- Add Makefile install and test targets

---

## 60. Key Takeaways

- The Device Tree overlay describes the GPIO button hardware.
- The platform driver provides the button behavior.
- The `.dtbo` creates the platform device.
- The `.ko` provides the matching platform driver.
- The driver and overlay bind through the same `compatible` string.
- `devm_gpiod_get(dev, "button", ...)` searches for `button-gpios`.
- Active-low Device Tree polarity converts physical low into logical pressed.
- `gpiod_to_irq()` converts the button GPIO into an IRQ.
- Both rising and falling edges are required for press and release.
- The hard IRQ handler only schedules delayed work.
- `mod_delayed_work()` restarts the debounce delay for every bounce edge.
- The GPIO is read again only after the signal remains quiet.
- The driver compares the new stable state with `last_pressed`.
- `input_report_key()` reports `KEY_ENTER`.
- `input_sync()` completes the input-event group.
- Linux input core creates `/dev/input/eventX`.
- The exact event number is not fixed.
- `evtest` is the recommended verification tool.
- Hardware-debounce failure is not fatal because software debounce is available.
- `cancel_delayed_work_sync()` prevents work from running after removal.
- Device-managed cleanup order prevents new IRQs from scheduling work during teardown.
