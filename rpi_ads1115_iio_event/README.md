# Raspberry Pi ADS1115 IIO Threshold-Event Driver

This project is a beginner-friendly Linux I2C client driver that exposes ADS1115 AIN0 through the Linux Industrial I/O subsystem and reports rising and falling threshold events.

The driver uses the ADS1115 digital comparator and the `ALERT/RDY` pin.

Supported event flow:

```text
AIN0 rises above the rising threshold
        |
        v
ADS1115 comparator asserts ALERT/RDY low
        |
        v
GPIO23 interrupt
        |
        v
Linux IIO rising threshold event
```

Later:

```text
AIN0 falls below the falling threshold
        |
        v
ADS1115 comparator releases ALERT/RDY high
        |
        v
GPIO23 interrupt
        |
        v
Linux IIO falling threshold event
```

The driver exposes standard IIO event controls:

```text
/sys/bus/iio/devices/iio:deviceX/events/
    in_voltage0_thresh_rising_value
    in_voltage0_thresh_rising_en
    in_voltage0_thresh_falling_value
    in_voltage0_thresh_falling_en
```

The threshold values use raw ADS1115 ADC codes.

---

## 1. Project Purpose

The purpose of this project is to help beginners understand:

- How an ADS1115 I2C client is created through Device Tree
- How the driver binds through a Device Tree `compatible` string
- How ADS1115 AIN0 is exposed through the IIO subsystem
- How `struct iio_event_spec` creates standard event sysfs files
- How rising and falling threshold values are configured
- How the ADS1115 traditional comparator works
- Why the low and high thresholds form a hysteresis pair
- Why the falling threshold must remain below the rising threshold
- How the ADS1115 `ALERT/RDY` pin becomes a Raspberry Pi GPIO interrupt
- How active-low GPIO descriptor logic simplifies IRQ interpretation
- Why a threaded IRQ handler is used
- How `iio_push_event()` sends timestamped events to user space
- How direct raw reads behave while comparator mode is active
- How event enable state controls ADS1115 continuous conversion
- Why the driver returns to idle mode when all events are disabled
- How a mutex protects register access and event configuration
- How the driver cleans up the comparator and IRQ during removal

---

## 2. Supported Features

This driver supports:

- ADS1115 at I2C address `0x48`
- AIN0 single-ended input
- Fixed ±4.096 V PGA range
- Fixed 128 SPS conversion rate
- Direct raw reads
- Scale reporting
- Sampling-frequency reporting
- Rising threshold event
- Falling threshold event
- Independent software enable for rising and falling directions
- Traditional comparator mode
- Active-low, non-latching comparator output
- One-conversion assertion
- Timestamped IIO events
- GPIO23 threaded IRQ handling

The driver intentionally does not implement:

- IIO triggered buffers
- AIN1, AIN2, or AIN3
- Differential channels
- Programmable gain
- Programmable sample rate
- Window-comparator mode
- Runtime power management
- Averaging or filtering

---

## 3. Hardware Requirements

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- ADS1115 ADC module
- Analog voltage source or analog sensor
- Jumper wires
- Kernel headers matching the running kernel
- Device Tree Compiler (`dtc`)
- `i2c-tools`
- An IIO event-monitor utility

---

## 4. Hardware Connection

### ADS1115 to Raspberry Pi

| ADS1115 pin | Raspberry Pi connection | Physical pin |
|---|---|---:|
| `VDD` | 3.3 V | Pin 1 or Pin 17 |
| `GND` | Ground | Any GND pin |
| `SDA` | GPIO2 / SDA1 | Pin 3 |
| `SCL` | GPIO3 / SCL1 | Pin 5 |
| `ADDR` | Ground | Selects address `0x48` |
| `ALERT/RDY` | GPIO23 | Pin 16 |
| `A0` | Analog sensor output | Not applicable |

Important:

```text
All devices must share the same ground.
Do not apply a voltage above the ADS1115 supply voltage to AIN0.
```

---

## 5. ALERT/RDY Electrical Behavior

The ADS1115 `ALERT/RDY` output is:

```text
active low
open drain
```

The Device Tree overlay configures GPIO23 as:

```text
input
pull-up enabled
active low
```

The GPIO descriptor API returns logical values:

| Physical ALERT/RDY level | Logical GPIO value | Meaning |
|---|---:|---|
| Low | `1` | Comparator asserted |
| High | `0` | Comparator released |

The driver uses this rule:

```text
logical 1 -> rising threshold event
logical 0 -> falling threshold event
```

For longer wiring or more reliable operation, add an external pull-up resistor:

```text
4.7 kΩ to 10 kΩ
```

from:

```text
ALERT/RDY to 3.3 V
```

---

## 6. Project Files

Recommended project structure:

```text
rpi_ads1115_iio_event/
├── rpi_ads1115_iio_event.c
├── rpi-ads1115-iio-event-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_ads1115_iio_event_flow.png
```

| File | Description |
|---|---|
| `rpi_ads1115_iio_event.c` | IIO threshold-event driver |
| `rpi-ads1115-iio-event-overlay.dts` | ADS1115 and GPIO23 Device Tree overlay |
| `Makefile` | Builds the kernel module and overlay |
| `README.md` | This document |
| `docs/rpi_ads1115_iio_event_flow.png` | Architecture and threshold-event flow |

---

## 7. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_ads1115_iio_event.ko
rpi-ads1115-iio-event.dtbo
```

### Kernel module

```text
rpi_ads1115_iio_event.ko
```

Contains:

- I2C client driver
- IIO voltage channel
- Direct raw read support
- Rising and falling event controls
- Comparator configuration
- GPIO23 threaded IRQ
- IIO event delivery

### Device Tree overlay

```text
rpi-ads1115-iio-event.dtbo
```

Describes:

- I2C bus activation
- ADS1115 address `0x48`
- GPIO23 input and pull-up
- Active-low ALERT/RDY line
- Driver-compatible string

---

## 8. Driver Architecture

The complete event path is:

```text
Analog Sensor
    |
    v
ADS1115 AIN0
    |
    v
Continuous conversion at 128 SPS
    |
    v
Traditional comparator
    |
    +-- AIN0 > rising threshold
    |       |
    |       v
    |   ALERT/RDY low
    |       |
    |       v
    |   GPIO23 IRQ
    |       |
    |       v
    |   IIO rising event
    |
    '-- AIN0 < falling threshold
            |
            v
        ALERT/RDY high
            |
            v
        GPIO23 IRQ
            |
            v
        IIO falling event
```

The complete project flow is shown below:

![Raspberry Pi ADS1115 IIO Event Flow](docs/rpi_ads1115_iio_event_flow.png)

---

## 9. Direct Data Interface

The driver also exposes:

```text
in_voltage0_raw
in_voltage0_scale
in_voltage_sampling_frequency
```

Typical paths:

```text
/sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
/sys/bus/iio/devices/iio:deviceX/in_voltage0_scale
/sys/bus/iio/devices/iio:deviceX/in_voltage_sampling_frequency
```

The exact `iio:deviceX` number is assigned dynamically.

---

## 10. Event Interface

The event directory contains:

```text
in_voltage0_thresh_rising_value
in_voltage0_thresh_rising_en
in_voltage0_thresh_falling_value
in_voltage0_thresh_falling_en
```

Meaning:

| File | Purpose |
|---|---|
| `rising_value` | Raw ADC code that asserts the comparator |
| `rising_en` | Enables or disables rising-event delivery |
| `falling_value` | Raw ADC code that releases the comparator |
| `falling_en` | Enables or disables falling-event delivery |

---

## 11. Device Tree Overlay

The overlay contains two fragments.

### GPIO23 configuration

```dts
fragment@0 {
    target = <&gpio>;

    __overlay__ {
        ads1115_event_alert_pins:
        ads1115_event_alert_pins {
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

### ADS1115 I2C client

```dts
ads1115_iio_event:
ads1115-iio-event@48 {
    compatible = "zale,rpi-ads1115-iio-event";
    reg = <0x48>;
    status = "okay";

    pinctrl-names = "default";
    pinctrl-0 = <&ads1115_event_alert_pins>;

    alert-gpios = <&gpio 23 1>;
};
```

The final GPIO flag `1` means active low.

---

## 12. Device Tree Matching

The overlay contains:

```dts
compatible = "zale,rpi-ads1115-iio-event";
```

The driver match table contains:

```c
.compatible = "zale,rpi-ads1115-iio-event"
```

Matching flow:

```text
Device Tree compatible
        ==
Driver of_match_table compatible
        |
        v
rpi_ads1115_iio_event_probe()
```

The strings must match exactly.

---

## 13. GPIO Property Naming Rule

The driver calls:

```c
devm_gpiod_get(dev, "alert", GPIOD_IN);
```

The GPIO descriptor API searches for:

```text
alert-gpios
```

Mapping:

```text
connection name: "alert"
        |
        v
Device Tree property: alert-gpios
```

---

## 14. ADS1115 I2C Address

The project connects:

```text
ADDR -> GND
```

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

## 15. ADS1115 Registers

The driver uses:

| Register | Address | Purpose |
|---|---:|---|
| Conversion | `0x00` | Latest ADC result |
| Configuration | `0x01` | Channel, mode, rate, comparator |
| Low threshold | `0x02` | Falling threshold |
| High threshold | `0x03` | Rising threshold |

---

## 16. Single-Shot Direct Read Configuration

The direct raw read uses:

```text
0xC383
```

Meaning:

| Field | Setting |
|---|---|
| OS | Start conversion |
| MUX | AIN0 single-ended |
| PGA | ±4.096 V |
| MODE | Single-shot |
| DR | 128 SPS |
| Comparator | Disabled |

When no event is active:

```text
write 0xC383
wait 10 ms
read conversion register
```

---

## 17. Idle Configuration

When no threshold event is enabled, the driver uses:

```text
0x4383
```

This keeps:

```text
AIN0 selected
±4.096 V range
single-shot power-down mode
128 SPS setting
comparator disabled
```

No new conversion is started.

---

## 18. Event Configuration

When at least one event direction is enabled, the driver writes:

```text
0x4280
```

Meaning:

| Field | Setting |
|---|---|
| MUX | AIN0 single-ended |
| PGA | ±4.096 V |
| MODE | Continuous |
| DR | 128 SPS |
| Comparator mode | Traditional |
| Comparator polarity | Active low |
| Comparator latch | Non-latching |
| Comparator queue | Assert after one conversion |

The ADS1115 then converts continuously and drives ALERT/RDY according to the threshold pair.

---

## 19. Traditional Comparator Behavior

Traditional comparator mode uses two thresholds:

```text
falling threshold
rising threshold
```

Behavior:

```text
AIN0 rises above high threshold
    -> comparator asserts

AIN0 remains between thresholds
    -> comparator keeps previous state

AIN0 falls below low threshold
    -> comparator releases
```

This creates hysteresis.

---

## 20. Why Hysteresis Is Important

Suppose one threshold were used at raw value `16000`.

Noise might produce:

```text
15990
16010
15995
16005
```

The comparator could toggle repeatedly.

With two thresholds:

```text
falling threshold = 8192
rising threshold  = 16384
```

the signal must move through a large range before the state reverses.

This greatly reduces event chatter.

---

## 21. Default Thresholds

The driver starts with:

```text
falling threshold = 8192
rising threshold  = 16384
```

Using the fixed scale:

```text
voltage_mV = raw × 4096 / 32768
```

Approximate voltages:

| Raw threshold | Approximate voltage |
|---:|---:|
| `8192` | `1.024 V` |
| `16384` | `2.048 V` |

---

## 22. Threshold Validation

The driver requires:

```text
0 <= falling threshold < rising threshold <= 32767
```

Invalid examples:

```text
falling = 20000
rising  = 10000
```

or:

```text
falling = 12000
rising  = 12000
```

These return:

```text
-EINVAL
```

Values outside `0..32767` return:

```text
-ERANGE
```

---

## 23. Writing a Rising Threshold

User space writes:

```bash
echo 20000 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/events/\
in_voltage0_thresh_rising_value
```

The driver:

1. Checks the value range.
2. Checks that it remains above the falling threshold.
3. Updates the cached rising threshold.
4. If comparator mode is active, writes the high-threshold register immediately.
5. Restores the old value if the I2C write fails.

---

## 24. Writing a Falling Threshold

User space writes:

```bash
echo 10000 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/events/\
in_voltage0_thresh_falling_value
```

The driver:

1. Checks the value range.
2. Checks that it remains below the rising threshold.
3. Updates the cached falling threshold.
4. If comparator mode is active, writes the low-threshold register immediately.
5. Restores the old value if the I2C write fails.

---

## 25. Event Enable State

The driver tracks:

```text
rising_enabled
falling_enabled
```

Hardware comparator mode is active while:

```text
rising_enabled || falling_enabled
```

This means:

- Enabling the first direction starts comparator mode.
- Enabling the second direction does not restart the comparator.
- Disabling one direction keeps comparator mode active if the other direction remains enabled.
- Disabling the final active direction returns the ADS1115 to idle mode.

---

## 26. Enabling Rising Events

```bash
echo 1 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/events/\
in_voltage0_thresh_rising_en
```

If no event was previously active, the driver:

1. Writes the falling threshold.
2. Writes the rising threshold.
3. Starts continuous conversion.
4. Enables the traditional comparator.

---

## 27. Enabling Falling Events

```bash
echo 1 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/events/\
in_voltage0_thresh_falling_en
```

The hardware comparator still uses both threshold registers.

The software flag controls whether a falling-direction event is pushed to user space.

---

## 28. Hardware Versus Software Direction Enable

The ADS1115 traditional comparator naturally produces both transitions:

```text
assert low above high threshold
release high below low threshold
```

The hardware therefore continues to transition in both directions while comparator mode is active.

The driver uses the software enable flags to decide whether to push each direction to the IIO event queue.

Example:

```text
rising enabled  = 1
falling enabled = 0
```

The comparator still releases when the signal falls below the low threshold, but the driver does not push a falling event.

---

## 29. Direct Raw Reads

When no event is active, `in_voltage0_raw` performs a new single-shot conversion.

When event mode is active, the ADS1115 is already converting continuously.

The driver therefore reads the current conversion register directly.

It does not write the single-shot configuration because that would disable the comparator.

---

## 30. Scale

The fixed scale is:

```text
4096 / 2^15 mV/count
```

Equivalent:

```text
0.125 mV/count
125 µV/count
```

The driver returns:

```c
IIO_VAL_FRACTIONAL_LOG2
```

with:

```text
val  = 4096
val2 = 15
```

---

## 31. Sampling Frequency

The driver reports:

```text
128
```

through:

```text
in_voltage_sampling_frequency
```

This means:

```text
128 samples per second
```

The event comparator checks new conversion results at this rate.

---

## 32. IIO Event Specification

The driver defines two `struct iio_event_spec` entries:

```text
threshold rising
threshold falling
```

Each exposes:

```text
VALUE
ENABLE
```

This generates four standard sysfs files.

The driver does not manually create these filenames.

The IIO core creates them from the event specification.

---

## 33. IIO Event Callbacks

The `iio_info` structure provides:

```text
read_raw
read_event_value
write_event_value
read_event_config
write_event_config
```

Responsibilities:

| Callback | Purpose |
|---|---|
| `read_raw()` | Raw, scale, and sample-frequency reads |
| `read_event_value()` | Read rising or falling threshold |
| `write_event_value()` | Change rising or falling threshold |
| `read_event_config()` | Read enable state |
| `write_event_config()` | Enable or disable one direction |

---

## 34. Why a Threaded IRQ Is Used

The IRQ handler calls:

```c
gpiod_get_value_cansleep()
```

This API may sleep.

Sleeping is not allowed in hard IRQ context.

Therefore, the driver requests:

```c
devm_request_threaded_irq()
```

with:

```text
primary handler = NULL
threaded handler = rpi_ads1115_event_irq_thread
```

---

## 35. IRQ Flags

The driver uses:

```text
IRQF_TRIGGER_RISING
IRQF_TRIGGER_FALLING
IRQF_ONESHOT
```

### Falling physical edge

```text
ALERT/RDY high -> low
comparator asserted
AIN0 crossed above rising threshold
IIO rising event
```

### Rising physical edge

```text
ALERT/RDY low -> high
comparator released
AIN0 crossed below falling threshold
IIO falling event
```

### `IRQF_ONESHOT`

The IRQ line remains masked while the threaded handler is running.

This prevents re-entry while the handler performs the sleepable GPIO read.

---

## 36. Threaded IRQ Flow

The handler performs:

```text
Read logical ALERT/RDY state
    |
    +-- logical 1
    |       -> comparator asserted
    |       -> rising threshold direction
    |
    '-- logical 0
            -> comparator released
            -> falling threshold direction
    |
    v
Check whether this direction is enabled
    |
    +-- disabled -> ignore
    |
    '-- enabled
            |
            v
        iio_push_event()
```

---

## 37. Pushing an IIO Event

The driver calls:

```c
iio_push_event(
    indio_dev,
    IIO_UNMOD_EVENT_CODE(
        IIO_VOLTAGE,
        0,
        IIO_EV_TYPE_THRESH,
        dir
    ),
    iio_get_time_ns(indio_dev)
);
```

The event contains:

```text
channel type: voltage
channel: 0
event type: threshold
direction: rising or falling
timestamp: nanoseconds
```

---

## 38. Event Device Versus Buffer Device

This driver does not implement an IIO data buffer.

Threshold events are read through the IIO event interface.

Do not expect:

```text
buffer/enable
scan_elements
continuous sample stream
```

from this driver.

Use an IIO event-monitor tool that opens the IIO character device and requests event data.

The previous IIO buffer project is the correct project for continuous sample streaming.

---

## 39. Mutex Protection

The mutex protects:

```text
ADS1115 register access
rising threshold
falling threshold
rising enable state
falling enable state
hardware operating mode
```

A mutex is appropriate because:

- I2C operations may sleep
- GPIO reads in the threaded IRQ may sleep
- Sysfs callbacks run in process context

---

## 40. Probe Flow

The complete probe sequence is:

```text
rpi_ads1115_iio_event_probe()
    |
    |-- verify SMBus word-data support
    |-- allocate IIO device and private data
    |-- initialize mutex
    |-- set default thresholds
    |
    |-- devm_gpiod_get("alert")
    |-- gpiod_to_irq()
    |
    |-- configure IIO device
    |-- put ADS1115 into idle mode
    |
    |-- request both-edge threaded IRQ
    |-- register IIO device
    '-- probe complete
```

---

## 41. Initial Driver State

After probe:

```text
falling threshold = 8192
rising threshold  = 16384
rising enabled    = 0
falling enabled   = 0
ADS1115 mode      = idle single-shot power-down
comparator        = disabled
```

Continuous conversion does not begin until an event is enabled.

---

## 42. Remove Flow

During removal, the driver:

1. Disables the IRQ.
2. Locks the driver state.
3. Clears both software enable flags.
4. Places ADS1115 into idle mode.
5. Unlocks.
6. Allows device-managed resources to be released.

This prevents new comparator callbacks while the hardware is being disabled.

---

## 43. Build Requirements

Check the running kernel:

```bash
uname -r
```

Check matching kernel headers:

```bash
ls /lib/modules/$(uname -r)/build
```

Check the Device Tree Compiler:

```bash
dtc --version
```

Install required packages:

```bash
sudo apt update
sudo apt install device-tree-compiler i2c-tools
```

---

## 44. Build

Build the module and overlay:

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
rpi_ads1115_iio_event.ko
rpi-ads1115-iio-event.dtbo
```

---

## 45. Makefile Design

The kernel module is declared with:

```make
obj-m := rpi_ads1115_iio_event.o
```

The overlay files are:

```make
OVERLAY_SRC  := rpi-ads1115-iio-event-overlay.dts
OVERLAY_DTBO := rpi-ads1115-iio-event.dtbo
```

The default target is:

```make
all: modules dtbo
```

---

## 46. Enable I2C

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

Reboot if required.

---

## 47. Install the Device Tree Overlay

Copy the overlay:

```bash
sudo cp rpi-ads1115-iio-event.dtbo \
    /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-ads1115-iio-event
```

Reboot:

```bash
sudo reboot
```

---

## 48. Verify the ADS1115

Run:

```bash
sudo i2cdetect -y 1
```

Expected address:

```text
48
```

If the kernel driver already owns the address, the result may show:

```text
UU
```

at `0x48`.

---

## 49. Load the Driver

Run:

```bash
sudo insmod rpi_ads1115_iio_event.ko
```

Check:

```bash
lsmod | grep rpi_ads1115_iio_event
```

Check logs:

```bash
dmesg | tail -n 60
```

Expected messages include:

```text
Raspberry Pi ADS1115 IIO event driver probe start
probe done: address=0x48, IRQ=..., falling threshold=8192, rising threshold=16384
```

---

## 50. Find the IIO Device

Run:

```bash
for d in /sys/bus/iio/devices/iio:device*; do
    echo "$d: $(cat "$d/name" 2>/dev/null)"
done
```

Look for:

```text
rpi_ads1115_iio_event
```

Assume the device is:

```text
/sys/bus/iio/devices/iio:device0
```

Replace `device0` with the actual number.

---

## 51. Verify Event Files

Run:

```bash
ls -l \
/sys/bus/iio/devices/iio:deviceX/events/
```

Expected files:

```text
in_voltage0_thresh_rising_value
in_voltage0_thresh_rising_en
in_voltage0_thresh_falling_value
in_voltage0_thresh_falling_en
```

---

## 52. Read Default Thresholds

```bash
cat \
/sys/bus/iio/devices/iio:deviceX/events/\
in_voltage0_thresh_falling_value

cat \
/sys/bus/iio/devices/iio:deviceX/events/\
in_voltage0_thresh_rising_value
```

Expected:

```text
8192
16384
```

---

## 53. Configure Easy Test Thresholds

For a 0 V to 3.3 V analog source, an easy demonstration pair is:

```text
falling = 8000
rising  = 12000
```

Approximate voltages:

```text
8000  -> 1.000 V
12000 -> 1.500 V
```

Configure:

```bash
DEV=/sys/bus/iio/devices/iio:deviceX

echo 8000 | sudo tee \
"$DEV/events/in_voltage0_thresh_falling_value"

echo 12000 | sudo tee \
"$DEV/events/in_voltage0_thresh_rising_value"
```

The rising value must remain greater than the falling value.

---

## 54. Enable Both Events

```bash
echo 1 | sudo tee \
"$DEV/events/in_voltage0_thresh_rising_en"

echo 1 | sudo tee \
"$DEV/events/in_voltage0_thresh_falling_en"
```

Check:

```bash
cat "$DEV/events/in_voltage0_thresh_rising_en"
cat "$DEV/events/in_voltage0_thresh_falling_en"
```

Expected:

```text
1
1
```

---

## 55. Generate Events

Use a potentiometer, joystick axis, or controllable analog source.

Test flow:

```text
Start below falling threshold
    |
    v
Raise AIN0 above rising threshold
    |
    v
Rising event
    |
    v
Lower AIN0 below falling threshold
    |
    v
Falling event
```

The voltage must cross both thresholds.

Moving only inside the hysteresis region does not create another transition.

---

## 56. Monitor Events

Use the IIO event monitor available in your kernel source tools.

A typical command is:

```bash
sudo iio_event_monitor rpi_ads1115_iio_event
```

On some systems, the tool may require the IIO device name or device number.

Expected events resemble:

```text
Event: threshold rising, channel voltage0
Event: threshold falling, channel voltage0
```

If the command is not installed, build the IIO tools from the matching Linux kernel source tree under:

```text
tools/iio/
```

---

## 57. Monitor Raw Values During Event Mode

You can still read:

```bash
cat "$DEV/in_voltage0_raw"
```

while events are active.

The driver reads the current continuous-conversion result.

It does not stop the comparator.

---

## 58. Convert Raw Threshold to Voltage

Formula:

```text
voltage_mV = raw × 4096 / 32768
```

Shell example:

```bash
RAW=12000

awk -v raw="$RAW" \
'BEGIN {
    mv = raw * 4096 / 32768;
    printf "raw=%d voltage=%.3f mV voltage=%.6f V\n",
           raw, mv, mv / 1000;
}'
```

---

## 59. Enable Only Rising Events

```bash
echo 1 | sudo tee \
"$DEV/events/in_voltage0_thresh_rising_en"

echo 0 | sudo tee \
"$DEV/events/in_voltage0_thresh_falling_en"
```

The comparator still releases physically below the falling threshold, but the driver pushes only rising events.

---

## 60. Disable All Events

```bash
echo 0 | sudo tee \
"$DEV/events/in_voltage0_thresh_rising_en"

echo 0 | sudo tee \
"$DEV/events/in_voltage0_thresh_falling_en"
```

When the final enabled direction is disabled, the driver returns the ADS1115 to:

```text
single-shot idle mode
comparator disabled
```

---

## 61. Check Interrupt Activity

Run:

```bash
cat /proc/interrupts
```

Look for the platform or I2C device name associated with GPIO23.

The interrupt count should increase when:

```text
ALERT/RDY asserts low
ALERT/RDY releases high
```

---

## 62. Unload the Driver

Disable events first:

```bash
echo 0 | sudo tee \
"$DEV/events/in_voltage0_thresh_rising_en"

echo 0 | sudo tee \
"$DEV/events/in_voltage0_thresh_falling_en"
```

Then unload:

```bash
sudo rmmod rpi_ads1115_iio_event
```

Check:

```bash
dmesg | tail
```

Expected:

```text
Raspberry Pi ADS1115 IIO event driver removed
```

---

## 63. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-ads1115-iio-event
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

## 64. Clean Build Output

Run:

```bash
make clean
```

This removes:

- `rpi_ads1115_iio_event.ko`
- Kernel module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-ads1115-iio-event.dtbo`

---

## 65. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build module and overlay |
| `make all` | Build module and overlay |
| `make modules` | Build only `rpi_ads1115_iio_event.ko` |
| `make dtbo` | Build only `rpi-ads1115-iio-event.dtbo` |
| `make clean` | Remove generated files |

---

## 66. Important APIs

### `devm_iio_device_alloc()`

Allocates the IIO device and private data.

### `iio_priv()`

Returns the driver-private structure.

### `struct iio_event_spec`

Describes threshold-event type, direction, value, and enable controls.

### `read_event_value()`

Returns the configured rising or falling threshold.

### `write_event_value()`

Validates and changes a threshold.

### `read_event_config()`

Returns whether one event direction is enabled.

### `write_event_config()`

Enables or disables one event direction and updates hardware mode.

### `devm_gpiod_get()`

Obtains the active-low ALERT/RDY GPIO.

### `gpiod_to_irq()`

Converts GPIO23 into a Linux IRQ number.

### `devm_request_threaded_irq()`

Registers the sleepable ALERT/RDY handler.

### `gpiod_get_value_cansleep()`

Reads whether the comparator is asserted or released.

### `iio_push_event()`

Pushes one timestamped IIO event.

### `IIO_UNMOD_EVENT_CODE()`

Builds the IIO event code for voltage channel 0.

---

## 67. Common Problems

### 67.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

### 67.2 `dtc` is missing

Install:

```bash
sudo apt install device-tree-compiler
```

### 67.3 ADS1115 is not detected

Check:

- 3.3 V power
- Shared ground
- SDA and SCL
- `ADDR -> GND`
- I2C enabled

### 67.4 Probe fails to get `alert-gpios`

The driver expects:

```text
alert-gpios
```

because it calls:

```c
devm_gpiod_get(dev, "alert", GPIOD_IN);
```

### 67.5 No events directory appears

Check:

```bash
dmesg | tail -n 60
ls /sys/bus/iio/devices/iio:deviceX/
```

The IIO device may not have registered successfully.

### 67.6 Event monitor shows nothing

Check:

- Rising or falling event is enabled
- Input crosses the correct thresholds
- ALERT/RDY is connected to GPIO23
- Pull-up is present
- IRQ count increases in `/proc/interrupts`
- Threshold ordering is valid

### 67.7 Only one event occurs

Traditional comparator mode requires the input to cross the opposite threshold before it can return to the first state.

Example:

```text
After rising event:
    input must fall below falling threshold

Before another rising event:
    input must rise above rising threshold again
```

### 67.8 Threshold write returns `Invalid argument`

Check:

```text
falling < rising
```

and:

```text
0 <= threshold <= 32767
```

### 67.9 ALERT/RDY logic appears reversed

The overlay uses:

```dts
alert-gpios = <&gpio 23 1>;
```

This means active low.

Logical `1` means physical low and comparator asserted.

### 67.10 Repeated events near a threshold

Increase the hysteresis gap:

```text
lower falling threshold
raise rising threshold
```

Also check analog noise and grounding.

### 67.11 Raw reads break event operation

The supplied driver avoids this by reading the current continuous result while event mode is active.

Do not replace this logic with a single-shot configuration write during active comparator mode.

### 67.12 `iio_event_monitor` is not found

Build the IIO tools from the matching Linux source tree:

```text
tools/iio/
```

or install a distribution package that provides them.

---

## 68. Recommended Study Flow

1. Review the earlier ADS1115 direct-mode IIO driver.
2. Understand low and high threshold registers.
3. Study traditional comparator hysteresis.
4. Verify ALERT/RDY active-low wiring.
5. Read the Device Tree GPIO descriptor configuration.
6. Study `struct iio_event_spec`.
7. Follow event sysfs file generation.
8. Follow a rising-threshold write.
9. Follow a falling-threshold write.
10. Study first-event enable and last-event disable transitions.
11. Follow ALERT/RDY physical edges.
12. Understand active-low logical GPIO values.
13. Follow the threaded IRQ handler.
14. Study `iio_push_event()`.
15. Monitor events while moving an analog source.
16. Compare threshold events with the previous IIO buffer project.
17. Disable events and verify idle mode.
18. Unload and clean the project.

---

## 69. Possible Next Improvements

After understanding this driver, useful extensions include:

- Add AIN1, AIN2, and AIN3
- Add per-channel threshold events
- Add window-comparator mode
- Add programmable sample rate
- Add programmable gain
- Add event debounce or persistence options
- Add event counters through debugfs
- Add runtime power management
- Add threshold values in millivolts
- Add calibration offset
- Add event logging application
- Combine threshold events with an LED or buzzer
- Compare IIO events with triggered buffers
- Reuse the upstream ADS1115 driver where appropriate

---

## 70. Key Takeaways

- The ADS1115 traditional comparator provides hardware threshold detection.
- AIN0 is monitored continuously at 128 SPS while events are active.
- The high threshold creates the rising event.
- The low threshold creates the falling event.
- The two thresholds form hysteresis.
- ALERT/RDY is active low and open drain.
- GPIO23 receives both assertion and release edges.
- A threaded IRQ is used because the GPIO read may sleep.
- Active-low GPIO logic maps low to asserted.
- `iio_push_event()` sends timestamped threshold events.
- Event sysfs files are created by `struct iio_event_spec`.
- Hardware comparator mode remains active while either event direction is enabled.
- Software enable flags decide which directions are delivered.
- Direct raw reads preserve comparator mode while events are active.
- Disabling the final event returns ADS1115 to idle mode.
- This driver provides IIO events, not a triggered data buffer.
