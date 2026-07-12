# Raspberry Pi GPIO Button Input Driver with Spinlock Statistics

This project is a beginner-friendly Linux platform driver for a GPIO button connected to a Raspberry Pi.

It is based on the earlier GPIO interrupt plus `delayed_work` debounce driver, but adds a new learning goal:

```text
Practice spinlock synchronization across:

1. Hard IRQ context
2. delayed_work / workqueue context
3. Sysfs process context
```

The driver reports the button as:

```text
KEY_ENTER
```

through the Linux input subsystem.

Linux creates an event device such as:

```text
/dev/input/eventX
```

The driver also exposes internal statistics through sysfs:

```text
/sys/bus/platform/devices/rpi-button-spin/stats
/sys/bus/platform/devices/rpi-button-spin/clear_stats
```

---

## 1. Project Purpose

The purpose of this project is to help beginners understand:

- How a Device Tree overlay describes a GPIO button
- How a platform driver matches a Device Tree node
- How the GPIO descriptor API handles active-low polarity
- How `gpiod_to_irq()` converts a GPIO into an IRQ
- Why both rising and falling edges are requested
- Why the hard IRQ handler must remain short
- How `delayed_work` implements software debounce
- Why repeated bounce edges restart the debounce timer
- How the Linux input subsystem reports `KEY_ENTER`
- Why `input_sync()` is required
- What a spinlock protects
- Why a spinlock is appropriate for data shared with hard IRQ context
- Why a mutex cannot be used in a hard IRQ handler
- Why `spin_lock_irqsave()` is used in workqueue and sysfs context
- Why sleeping APIs must never be called while holding a spinlock
- How to take a protected snapshot of statistics
- How sysfs reads driver state safely
- How sysfs clears statistics safely
- How device-managed cleanup interacts with pending delayed work
- How to build and install a kernel module and Device Tree overlay

---

## 2. Driver Features

This driver provides two user-space interfaces.

### Input event interface

```text
/dev/input/eventX
```

The driver reports:

```text
EV_KEY KEY_ENTER 1
EV_KEY KEY_ENTER 0
```

Meaning:

```text
1 = pressed
0 = released
```

### Statistics interface

```text
/sys/bus/platform/devices/rpi-button-spin/stats
```

The file reports:

```text
irq_count
work_count
press_count
release_count
duplicate_count
stable_pressed
last_irq_jiffies
last_event_jiffies
last_irq_age_ms
last_event_age_ms
```

### Statistics reset interface

```text
/sys/bus/platform/devices/rpi-button-spin/clear_stats
```

Accepted values:

```text
1
reset
```

Example:

```bash
echo 1 | sudo tee \
    /sys/bus/platform/devices/rpi-button-spin/clear_stats
```

---

## 3. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- HW-483 button module or a compatible digital button
- Jumper wires
- Kernel headers matching the running kernel
- Device Tree Compiler (`dtc`)
- `evtest`

---

## 4. Hardware Connection

Connect the button module as follows:

| Button pin | Raspberry Pi connection | Physical pin |
|---|---|---:|
| `S` / `OUT` | GPIO23 | Pin 16 |
| `+` / `VCC` | 3.3 V | Pin 17 |
| `-` / `GND` | Ground | Pin 20 |

Wiring:

```text
HW-483 Button Module        Raspberry Pi

S / OUT   ----------------> GPIO23 / physical pin 16
+ / VCC   ----------------> 3.3 V  / physical pin 17
- / GND   ----------------> GND    / physical pin 20
```

Important:

```text
Raspberry Pi GPIO uses 3.3 V logic.
Do not connect a 5 V signal directly to GPIO23.
```

---

## 5. Active-Low Button Logic

The Device Tree overlay contains:

```dts
button-gpios = <&gpio 23 1>;
```

The final value `1` means:

```text
GPIO_ACTIVE_LOW
```

The electrical and logical values are:

| Physical GPIO level | Logical GPIO value | Button state |
|---|---:|---|
| High | `0` | Released |
| Low | `1` | Pressed |

The driver reads the logical value with:

```c
gpiod_get_value_cansleep()
```

Therefore, the driver can use:

```text
1 = pressed
0 = released
```

without manually inverting the GPIO value.

---

## 6. Project Files

Recommended project structure:

```text
rpi_button_input_spin/
├── rpi_button_input_spin.c
├── rpi-button-spin-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_button_spin_flow.png
```

| File | Description |
|---|---|
| `rpi_button_input_spin.c` | Platform driver with IRQ, debounce, spinlock, input, and sysfs |
| `rpi-button-spin-overlay.dts` | Device Tree overlay for GPIO23 |
| `Makefile` | Builds the kernel module and overlay |
| `README.md` | This document |
| `docs/rpi_button_spin_flow.png` | Driver architecture and synchronization flow |

---

## 7. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_button_input_spin.ko
rpi-button-spin.dtbo
```

### Kernel module

```text
rpi_button_input_spin.ko
```

Contains:

- Platform driver
- GPIO descriptor handling
- GPIO IRQ handler
- `delayed_work` debounce
- Spinlock-protected state and counters
- Linux input device
- Sysfs statistics

### Device Tree overlay

```text
rpi-button-spin.dtbo
```

Describes:

- GPIO23 input
- GPIO23 pull-up
- Active-low polarity
- 20 ms debounce interval
- Driver-compatible string

---

## 8. Driver Architecture

The complete event path is:

```text
Physical Button
    |
    | electrical edge
    v
GPIO23
    |
    v
Hard IRQ Handler
    |
    | spinlock:
    |   irq_count++
    |   last_irq_jiffies = jiffies
    |
    | mod_delayed_work()
    v
Software Debounce Delay
    |
    v
delayed_work Handler
    |
    | read GPIO outside spinlock
    |
    | spinlock:
    |   work_count++
    |   compare stable_pressed
    |   update press/release counters
    |
    v
Linux Input Subsystem
    |
    v
/dev/input/eventX
```

Sysfs accesses the same protected state:

```text
stats_show()
    |
    | spinlock:
    |   copy counters to local variables
    |
    | unlock
    v
Format text with sysfs_emit()
```

The complete project flow is shown below:

![Raspberry Pi Button Spinlock Flow](docs/rpi_button_spin_flow.png)

---

## 9. Why This Is a Platform Driver

The button is directly connected to a Raspberry Pi GPIO.

It is not discovered through:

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
        .name = "rpi_button_input_spin",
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

The overlay contains two fragments.

### GPIO pin configuration

```dts
fragment@0 {
    target = <&gpio>;

    __overlay__ {
        button_spin_pins: button_spin_pins {
            brcm,pins = <23>;
            brcm,function = <0>;
            brcm,pull = <2>;
        };
    };
};
```

Meaning:

| Property | Meaning |
|---|---|
| `brcm,pins = <23>` | Configure GPIO23 |
| `brcm,function = <0>` | Input mode |
| `brcm,pull = <2>` | Pull-up enabled |

### Platform device node

```dts
fragment@1 {
    target-path = "/";

    __overlay__ {
        rpi_button_spin: rpi-button-spin {
            compatible = "zale,rpi-button-input-spin";
            status = "okay";

            pinctrl-names = "default";
            pinctrl-0 = <&button_spin_pins>;

            button-gpios = <&gpio 23 1>;
            debounce-ms = <20>;
        };
    };
};
```

---

## 11. Device Tree Matching

The overlay contains:

```dts
compatible = "zale,rpi-button-input-spin";
```

The driver match table contains:

```c
static const struct of_device_id rpi_button_of_match[] = {
    {
        .compatible = "zale,rpi-button-input-spin",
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

Mapping:

```text
Connection name: "button"
        |
        v
Device Tree property: button-gpios
```

If the property name does not match, probe fails.

---

## 13. Debounce Property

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

The allowed range is clamped to:

```text
minimum = 1 ms
maximum = 200 ms
```

If the property is absent, the default is:

```text
20 ms
```

---

## 14. Private Driver Data

The private structure contains:

```c
struct rpi_button {
    struct device *dev;
    struct gpio_desc *button_gpiod;
    int irq;
    struct input_dev *input;

    struct delayed_work debounce_work;
    unsigned long debounce_delay;

    spinlock_t lock;

    int stable_pressed;

    unsigned long irq_count;
    unsigned long work_count;
    unsigned long press_count;
    unsigned long release_count;
    unsigned long duplicate_count;
    unsigned long last_irq_jiffies;
    unsigned long last_event_jiffies;
};
```

The spinlock protects:

```text
stable_pressed
irq_count
work_count
press_count
release_count
duplicate_count
last_irq_jiffies
last_event_jiffies
```

---

## 15. Why a Spinlock Is Needed

The protected fields are accessed from several execution contexts:

### Hard IRQ context

```text
rpi_button_irq_handler()
```

Updates:

```text
irq_count
last_irq_jiffies
```

### Workqueue context

```text
rpi_button_debounce_work()
```

Updates:

```text
work_count
stable_pressed
press_count
release_count
duplicate_count
last_event_jiffies
```

### Sysfs process context

```text
stats_show()
clear_stats_store()
```

Reads or resets the same fields.

These contexts may execute concurrently.

Without synchronization, data can be inconsistent or lost.

---

## 16. Why Not Use a Mutex?

A hard IRQ handler cannot sleep.

A mutex may put the current task to sleep when the lock is unavailable.

Therefore, this is illegal in hard IRQ context:

```c
mutex_lock(&button->lock);
```

A spinlock does not sleep.

It waits by spinning for a very short critical section.

General rule:

```text
Shared with hard IRQ context
        |
        v
Use spinlock or another IRQ-safe synchronization mechanism
```

---

## 17. Spinlock Initialization

The driver initializes the lock during probe:

```c
spin_lock_init(&button->lock);
```

This must happen before:

- IRQ registration
- Work scheduling
- Sysfs access
- Any protected field access

---

## 18. Why `spin_lock_irqsave()` Is Used

The driver consistently uses:

```c
spin_lock_irqsave(&button->lock, flags);
...
spin_unlock_irqrestore(&button->lock, flags);
```

This does two things:

1. Acquires the spinlock.
2. Saves and disables local interrupts.

When unlocking, the original interrupt state is restored.

This prevents a local IRQ handler from interrupting process or workqueue context while that context holds the same lock.

---

## 19. Why IRQ Disabling Matters

Consider workqueue context:

```text
Workqueue acquires spinlock
    |
    v
Local button IRQ occurs
    |
    v
IRQ handler tries to acquire same spinlock
```

The IRQ handler would spin forever because the interrupted workqueue code cannot resume and release the lock.

Using:

```c
spin_lock_irqsave()
```

prevents the local IRQ from running while the lock is held.

---

## 20. Critical Section Rules

A spinlock critical section should be:

- Short
- Non-sleeping
- Limited to shared-memory updates
- Free of slow subsystem calls

Good operations under the lock:

```text
Increment a counter
Copy a field
Update a boolean
Store jiffies
Compare simple state
```

Bad operations under the lock:

```text
msleep()
gpiod_get_value_cansleep()
input_report_key()
input_sync()
sysfs_emit() for large output
Memory allocation with GFP_KERNEL
I2C transactions
```

---

## 21. Never Sleep While Holding a Spinlock

The debounce work calls:

```c
gpiod_get_value_cansleep()
```

The API may sleep.

Therefore, the driver reads the GPIO before acquiring the spinlock:

```c
pressed = gpiod_get_value_cansleep(...);

spin_lock_irqsave(...);
/* update shared state */
spin_unlock_irqrestore(...);
```

This is a critical learning point.

Incorrect design:

```c
spin_lock_irqsave(...);
pressed = gpiod_get_value_cansleep(...);  /* illegal */
spin_unlock_irqrestore(...);
```

---

## 22. Hard IRQ Handler Flow

The IRQ handler is:

```c
rpi_button_irq_handler()
```

Its flow is:

```text
Enter hard IRQ context
    |
    v
Acquire spinlock
    |
    | irq_count++
    | last_irq_jiffies = jiffies
    v
Release spinlock
    |
    v
mod_delayed_work()
    |
    v
Return IRQ_HANDLED
```

The handler does not:

- Read the GPIO
- Call a sleeping API
- Report an input event
- Format sysfs output
- Perform long processing

---

## 23. Why the IRQ Handler Is Short

Hard IRQ context blocks normal execution and may increase interrupt latency.

The handler performs only:

```text
Statistics update
Debounce scheduling
```

The slower work is deferred to:

```text
system_wq
```

This is the normal top-half and bottom-half design pattern.

---

## 24. Software Debounce

Mechanical buttons often bounce.

One physical press can generate:

```text
falling edge
rising edge
falling edge
rising edge
falling edge
```

The IRQ handler calls:

```c
mod_delayed_work()
```

for every edge.

If the work is already pending, the timer is restarted.

Only after the GPIO remains quiet for the full debounce interval does the work function execute.

---

## 25. Debounce Example

With a 20 ms debounce interval:

```text
Edge at 0 ms
    -> work scheduled for 20 ms

Edge at 5 ms
    -> work moved to 25 ms

Edge at 9 ms
    -> work moved to 29 ms

No more edges
    -> work runs near 29 ms
```

The final GPIO state is then treated as stable.

---

## 26. Delayed Work Flow

The work function is:

```c
rpi_button_debounce_work()
```

Flow:

```text
Convert work_struct to delayed_work
    |
    v
Use container_of() to obtain struct rpi_button
    |
    v
Read GPIO outside spinlock
    |
    v
Acquire spinlock
    |
    | work_count++
    | compare pressed with stable_pressed
    | update counters and state
    v
Release spinlock
    |
    +-- unchanged -> return
    |
    '-- changed
          |
          v
      input_report_key()
          |
          v
      input_sync()
```

---

## 27. Duplicate Count

If the delayed work reads the same stable state as before:

```c
if (pressed == button->stable_pressed)
```

the driver increments:

```text
duplicate_count
```

This usually means:

- Bounce generated IRQs
- The final state returned to the old state
- The delayed work ran without a real stable transition

No input event is reported in this case.

---

## 28. Stable State Update

When the state changes, the driver updates:

```text
stable_pressed
last_event_jiffies
press_count or release_count
```

All updates happen inside one spinlock critical section.

This keeps the statistics and stable state consistent.

---

## 29. Input Reporting Outside the Lock

After releasing the spinlock, the driver calls:

```c
input_report_key(button->input, KEY_ENTER, pressed);
input_sync(button->input);
```

This is intentionally outside the lock.

The spinlock only protects the shared fields.

Subsystem APIs should not be called while holding the spinlock unless their locking rules explicitly require it.

---

## 30. Input Device

The driver registers an input device named:

```text
Raspberry Pi GPIO Button Spin
```

It reports:

```text
EV_KEY
KEY_ENTER
```

Linux creates:

```text
/dev/input/eventX
```

The exact event number is assigned dynamically.

---

## 31. Statistics Sysfs File

The driver creates:

```text
stats
```

with:

```c
DEVICE_ATTR_RO(stats);
```

This means:

```text
read only
```

Example:

```bash
cat /sys/bus/platform/devices/rpi-button-spin/stats
```

---

## 32. Snapshot Pattern in `stats_show()`

The sysfs callback should not hold the spinlock while formatting all output.

Instead, it uses this pattern:

```text
Acquire spinlock
    |
    v
Copy shared fields to local variables
    |
    v
Release spinlock
    |
    v
Calculate ages and format output
```

This is called taking a protected snapshot.

It minimizes the time spent holding the spinlock.

---

## 33. Why Local Copies Are Useful

After copying the values under the lock, the callback can safely perform:

```c
jiffies_to_msecs()
sysfs_emit()
```

outside the critical section.

Advantages:

- Shorter lock hold time
- Lower IRQ latency
- Simpler formatting
- No slow work while interrupts are disabled

---

## 34. Statistics Fields

### `irq_count`

Number of GPIO interrupt edges received.

Because both rising and falling edges are enabled, this can be larger than the number of press events.

Bounce can increase this counter further.

### `work_count`

Number of times the debounce work function ran.

### `press_count`

Number of stable press transitions reported.

### `release_count`

Number of stable release transitions reported.

### `duplicate_count`

Number of delayed-work runs where the stable state did not change.

### `stable_pressed`

Current stable logical state:

```text
1 = pressed
0 = released
```

### `last_irq_jiffies`

Kernel jiffies value when the latest GPIO IRQ occurred.

### `last_event_jiffies`

Kernel jiffies value when the latest stable press or release was accepted.

### `last_irq_age_ms`

Approximate milliseconds since the last IRQ.

### `last_event_age_ms`

Approximate milliseconds since the last stable event.

---

## 35. Example Statistics Output

Example:

```text
irq_count=12
work_count=4
press_count=2
release_count=2
duplicate_count=0
stable_pressed=0
last_irq_jiffies=4294923456
last_event_jiffies=4294923478
last_irq_age_ms=850
last_event_age_ms=828
```

The exact values depend on:

- Button bounce
- Debounce interval
- Number of presses
- Kernel timer frequency
- Time since the last event

---

## 36. Clear Statistics Interface

The driver creates:

```text
clear_stats
```

with:

```c
DEVICE_ATTR_WO(clear_stats);
```

This means:

```text
write only
```

Accepted commands:

```text
1
reset
```

Examples:

```bash
echo 1 | sudo tee \
    /sys/bus/platform/devices/rpi-button-spin/clear_stats
```

or:

```bash
echo reset | sudo tee \
    /sys/bus/platform/devices/rpi-button-spin/clear_stats
```

---

## 37. What Clear Statistics Resets

The command resets:

```text
irq_count
work_count
press_count
release_count
duplicate_count
last_irq_jiffies
last_event_jiffies
```

It does not reset:

```text
stable_pressed
```

This is intentional.

The stable state must continue to represent the real button state.

Resetting it could create a false press or release on the next debounce run.

---

## 38. `sysfs_streq()`

The clear callback uses:

```c
sysfs_streq(buf, "1")
sysfs_streq(buf, "reset")
```

`sysfs_streq()` is useful for sysfs because it accepts the normal newline added by shell commands.

For example:

```bash
echo reset > clear_stats
```

writes:

```text
"reset\n"
```

`sysfs_streq()` still recognizes it as `"reset"`.

---

## 39. Probe Flow

The complete initialization flow is:

```text
rpi_button_probe()
    |
    |-- devm_kzalloc()
    |-- spin_lock_init()
    |-- platform_set_drvdata()
    |
    |-- read debounce-ms
    |-- clamp debounce value
    |
    |-- devm_gpiod_get()
    |-- try hardware debounce
    |-- read initial stable state
    |-- gpiod_to_irq()
    |
    |-- devm_input_allocate_device()
    |-- configure KEY_ENTER
    |-- input_register_device()
    |
    |-- devm_device_add_group()
    |      |
    |      +-- stats
    |      '-- clear_stats
    |
    |-- INIT_DELAYED_WORK()
    |-- register work cleanup action
    |-- devm_request_irq()
    '-- probe complete
```

---

## 40. Initial Stable State

Before requesting the IRQ, the driver reads:

```c
gpiod_get_value_cansleep()
```

and stores:

```c
button->stable_pressed = !!initial_state;
```

This prevents the first delayed-work run from reporting a false transition.

Because the IRQ has not yet been registered, no spinlock is needed for this initial assignment.

---

## 41. GPIO-to-IRQ Conversion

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

The IRQ number is not necessarily equal to GPIO23.

---

## 42. Rising and Falling Edge IRQs

The driver requests:

```c
IRQF_TRIGGER_RISING |
IRQF_TRIGGER_FALLING
```

For an active-low button:

```text
High -> Low
    = falling edge
    = press

Low -> High
    = rising edge
    = release
```

Both edges are required to report both states.

---

## 43. Hardware and Software Debounce

The driver attempts:

```c
gpiod_set_debounce()
```

The Raspberry Pi GPIO controller may not support hardware debounce.

If it fails, the driver prints a warning and continues.

This is safe because software debounce is already implemented with:

```text
IRQ
    |
    v
mod_delayed_work()
    |
    v
stable-state read
```

---

## 44. Work Cleanup

The cleanup function calls:

```c
cancel_delayed_work_sync()
```

This:

- Cancels pending delayed work
- Waits for currently running work to finish

The driver must not be removed while its work function can still access private data.

---

## 45. Cleanup Ordering

The work cleanup action is registered before the device-managed IRQ.

Device-managed resources are released in reverse order.

Removal order becomes:

```text
1. Free IRQ
2. Cancel delayed work
3. Remove sysfs group
4. Release input device
5. Release GPIO
6. Free private data
```

Freeing the IRQ first prevents new work from being scheduled during teardown.

---

## 46. Remove Flow

The remove callback mainly prints:

```text
Raspberry Pi GPIO button input spin driver removed
```

Most resources are automatically released through `devm_*()` APIs.

---

## 47. Build Requirements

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
sudo apt install device-tree-compiler evtest
```

---

## 48. Build

Build the kernel module and overlay:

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
rpi_button_input_spin.ko
rpi-button-spin.dtbo
```

---

## 49. Makefile Design

The Makefile declares:

```make
obj-m := rpi_button_input_spin.o
```

The overlay files are:

```make
OVERLAY_SRC  := rpi-button-spin-overlay.dts
OVERLAY_DTBO := rpi-button-spin.dtbo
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
    -o rpi-button-spin.dtbo \
    rpi-button-spin-overlay.dts
```

---

## 50. Install the Device Tree Overlay

Copy the overlay:

```bash
sudo cp rpi-button-spin.dtbo /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-button-spin
```

Reboot:

```bash
sudo reboot
```

---

## 51. Load the Driver

Run:

```bash
sudo insmod rpi_button_input_spin.ko
```

Check:

```bash
lsmod | grep rpi_button_input_spin
```

Check logs:

```bash
dmesg | tail -n 50
```

Expected messages include:

```text
Raspberry Pi GPIO button input spin driver probe start
software debounce = 20 ms
initial button state = released
button IRQ number = ...
Raspberry Pi GPIO button input spin driver probe done
```

A hardware-debounce warning may appear.

This is not fatal.

---

## 52. Find the Input Device

Run:

```bash
cat /proc/bus/input/devices
```

Look for:

```text
N: Name="Raspberry Pi GPIO Button Spin"
```

You can also run:

```bash
sudo evtest
```

Select:

```text
Raspberry Pi GPIO Button Spin
```

The event device is:

```text
/dev/input/eventX
```

The event number is assigned dynamically.

---

## 53. Test Input Events

Run:

```bash
sudo evtest
```

Press the button.

Expected:

```text
EV_KEY KEY_ENTER 1
EV_SYN SYN_REPORT 0
```

Release the button.

Expected:

```text
EV_KEY KEY_ENTER 0
EV_SYN SYN_REPORT 0
```

---

## 54. Read Statistics

Run:

```bash
cat /sys/bus/platform/devices/rpi-button-spin/stats
```

Press and release the button several times, then read the file again.

You should observe changes in:

```text
irq_count
work_count
press_count
release_count
last_irq_age_ms
last_event_age_ms
```

---

## 55. Compare IRQ Count and Event Count

A useful experiment is to compare:

```text
irq_count
```

with:

```text
press_count + release_count
```

Because of mechanical bounce:

```text
irq_count
```

may be larger.

Software debounce reduces many electrical edges into one stable event.

This demonstrates why interrupt count and logical event count are not always equal.

---

## 56. Reset Statistics

Run:

```bash
echo 1 | sudo tee \
    /sys/bus/platform/devices/rpi-button-spin/clear_stats
```

Then:

```bash
cat /sys/bus/platform/devices/rpi-button-spin/stats
```

The counters and timestamps should be reset.

The current `stable_pressed` value remains unchanged.

---

## 57. Watch Logs

Run:

```bash
sudo dmesg -w
```

Expected messages:

```text
button pressed
button released
button statistics cleared
```

`dev_dbg()` messages may not appear unless dynamic debug is enabled.

---

## 58. Test a Different Debounce Time

Edit:

```dts
debounce-ms = <20>;
```

Examples:

```dts
debounce-ms = <10>;
debounce-ms = <50>;
```

Rebuild and reinstall:

```bash
make dtbo
sudo cp rpi-button-spin.dtbo /boot/firmware/overlays/
sudo reboot
```

A longer delay filters more bounce but adds more input latency.

---

## 59. Unload the Driver

Stop `evtest` first:

```text
Ctrl+C
```

Unload:

```bash
sudo rmmod rpi_button_input_spin
```

Check:

```bash
lsmod | grep rpi_button_input_spin
```

Check logs:

```bash
dmesg | tail
```

Expected:

```text
Raspberry Pi GPIO button input spin driver removed
```

---

## 60. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-button-spin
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

## 61. Clean Build Output

Run:

```bash
make clean
```

This removes:

- `rpi_button_input_spin.ko`
- Module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-button-spin.dtbo`

---

## 62. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build module and overlay |
| `make all` | Build module and overlay |
| `make modules` | Build only `rpi_button_input_spin.ko` |
| `make dtbo` | Build only `rpi-button-spin.dtbo` |
| `make clean` | Remove generated build files |

---

## 63. Important APIs

### `spin_lock_init()`

Initializes the spinlock:

```c
spin_lock_init(&button->lock);
```

### `spin_lock_irqsave()`

Acquires the lock and saves/disables local IRQ state:

```c
spin_lock_irqsave(&button->lock, flags);
```

### `spin_unlock_irqrestore()`

Releases the lock and restores IRQ state:

```c
spin_unlock_irqrestore(&button->lock, flags);
```

### `mod_delayed_work()`

Schedules or restarts the debounce delay:

```c
mod_delayed_work(
    system_wq,
    &button->debounce_work,
    button->debounce_delay
);
```

### `gpiod_get_value_cansleep()`

Reads the logical GPIO state in sleepable context.

It must not be called while holding the spinlock.

### `devm_request_irq()`

Registers the hard IRQ handler.

### `input_report_key()`

Reports the `KEY_ENTER` state.

### `input_sync()`

Completes one input report.

### `DEVICE_ATTR_RO()`

Creates the read-only `stats` attribute.

### `DEVICE_ATTR_WO()`

Creates the write-only `clear_stats` attribute.

### `devm_device_add_group()`

Registers the sysfs attribute group.

### `sysfs_streq()`

Compares sysfs input while handling the trailing newline.

### `cancel_delayed_work_sync()`

Stops delayed work safely during removal.

---

## 64. Common Problems

### 64.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

### 64.2 `dtc` is missing

Install:

```bash
sudo apt install device-tree-compiler
```

### 64.3 Probe does not run

Possible causes:

- Overlay not installed
- `dtoverlay=rpi-button-spin` missing
- No reboot
- Wrong `compatible` string
- Device Tree node disabled

Required string:

```text
zale,rpi-button-input-spin
```

### 64.4 `button-gpios` cannot be acquired

The driver expects:

```text
button-gpios
```

because it calls:

```c
devm_gpiod_get(dev, "button", GPIOD_IN);
```

### 64.5 Button state is reversed

The overlay assumes active low:

```dts
button-gpios = <&gpio 23 1>;
```

Use active high for hardware that drives high when pressed:

```dts
button-gpios = <&gpio 23 0>;
```

### 64.6 No input device appears

Check:

```bash
dmesg | tail -n 50
cat /proc/bus/input/devices
```

Probe may have failed before input registration.

### 64.7 Statistics path does not exist

Check the actual platform-device name:

```bash
find /sys/bus/platform/devices \
    -maxdepth 2 -name stats
```

The expected path is:

```text
/sys/bus/platform/devices/rpi-button-spin/stats
```

### 64.8 `clear_stats` returns `Invalid argument`

Accepted values are only:

```text
1
reset
```

### 64.9 IRQ count is much larger than press count

This is expected when the button bounces.

The IRQ count records physical edges.

The press count records stable logical presses.

### 64.10 One press still produces repeated events

Try a larger debounce value:

```dts
debounce-ms = <50>;
```

Also check wiring and ground stability.

### 64.11 Kernel reports sleeping while atomic

This usually means a sleeping API was called while holding a spinlock or from hard IRQ context.

Check that these remain outside the lock:

```text
gpiod_get_value_cansleep()
input_report_key()
input_sync()
```

### 64.12 Lockup or deadlock occurs

Check that all lock paths have a matching unlock.

Also ensure process and workqueue contexts use:

```c
spin_lock_irqsave()
```

when the same lock is used by a hard IRQ handler.

---

## 65. Recommended Study Flow

1. Review the earlier delayed-work button driver.
2. Identify every field shared between contexts.
3. List which context reads or writes each field.
4. Understand why the IRQ handler cannot use a mutex.
5. Study `spin_lock_irqsave()`.
6. Follow the hard IRQ critical section.
7. Confirm the GPIO read occurs outside the spinlock.
8. Follow the workqueue state-update critical section.
9. Confirm input reporting occurs outside the lock.
10. Follow the sysfs snapshot pattern.
11. Compare IRQ count with stable event count.
12. Reset statistics while pressing the button.
13. Experiment with different debounce values.
14. Unload and confirm delayed work is cancelled safely.

---

## 66. Possible Next Improvements

After understanding this driver, useful extensions include:

- Add separate counters for rising and falling IRQ edges
- Track maximum bounce edges per stable event
- Track debounce latency
- Add a histogram of IRQ-to-event time
- Use `atomic_t` for simple independent counters and compare designs
- Use `seqcount_t` for read-mostly statistics
- Add multiple buttons
- Add per-button statistics
- Add debugfs instead of sysfs for diagnostic-only data
- Add long-press detection
- Add double-click detection
- Add wake-up-from-suspend support
- Compare spinlock, mutex, atomic, and seqlock use cases
- Add lockdep testing and dynamic debug

---

## 67. Key Takeaways

- The button uses GPIO23 with active-low logic.
- The hard IRQ handler records statistics and schedules delayed work.
- The delayed work performs the sleepable GPIO read.
- Software debounce converts many bounce edges into one stable event.
- The input subsystem reports `KEY_ENTER`.
- Spinlock protects fields shared by IRQ, workqueue, and sysfs contexts.
- A mutex cannot be used in hard IRQ context.
- `spin_lock_irqsave()` prevents local IRQ re-entry while the lock is held.
- Sleeping APIs must remain outside the spinlock.
- Input subsystem calls are intentionally outside the critical section.
- Sysfs reads use a protected snapshot and format data after unlocking.
- Clearing statistics does not change the current stable button state.
- `irq_count` may be larger than logical press and release counts.
- Device-managed cleanup frees the IRQ before cancelling delayed work.
- The Makefile builds both the `.ko` and `.dtbo` files.
