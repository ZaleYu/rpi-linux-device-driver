# Raspberry Pi ADS1115 IIO Triggered-Buffer Driver

This project is a beginner-friendly Linux I2C client driver that extends a simple ADS1115 IIO direct-mode driver with hardware-triggered buffered capture.

The driver supports:

```text
ADS1115 AIN0 single-ended input
Fixed PGA range: ±4.096 V
Fixed data rate: 128 SPS
Direct raw reads
Hardware-backed IIO trigger
IIO triggered kfifo buffer
Per-sample timestamps
```

The ADS1115 `ALERT/RDY` pin is configured as a conversion-ready output and connected to Raspberry Pi GPIO23.

The buffered data path is:

```text
ADS1115 continuous conversion
        |
        v
ALERT/RDY falling edge
        |
        v
GPIO23 IRQ
        |
        v
IIO hardware trigger
        |
        v
IIO poll function
        |
        v
Read ADS1115 conversion register
        |
        v
Push sample and timestamp into IIO buffer
        |
        v
/dev/iio:deviceX
```

---

## 1. Project Purpose

The purpose of this driver is to help beginners understand:

- How to extend an IIO direct-mode ADC driver with buffered capture
- How ADS1115 continuous-conversion mode differs from single-shot mode
- How ADS1115 `ALERT/RDY` can signal conversion completion
- How Device Tree supplies an I2C address and interrupt
- How GPIO23 becomes `client->irq`
- How to register a hardware-backed IIO trigger
- How `iio_trigger_generic_data_rdy_poll()` connects a physical IRQ to IIO
- How `iio_pollfunc_store_time()` records a timestamp near the trigger event
- How the threaded poll function performs sleepable I2C access
- How `devm_iio_triggered_buffer_setup()` creates an IIO kfifo buffer
- How scan elements describe buffered binary data
- Why the timestamp is aligned to 64 bits
- How `iio_push_to_buffers_with_timestamp()` stores one complete scan
- Why every trigger poll must call `iio_trigger_notify_done()`
- How direct raw reads are prevented while the buffer is active
- What `iio_device_claim_direct()` protects
- How the driver switches between single-shot idle mode and continuous mode
- Why the physical IRQ is requested with `IRQF_NO_AUTOEN`
- How the IIO trigger core enables and disables hardware capture
- How to configure and read `/dev/iio:deviceX`

---

## 2. Supported Features

This driver supports:

- ADS1115 at I2C address `0x48`
- AIN0 single-ended input
- Fixed ±4.096 V input range
- Fixed 128 SPS sample rate
- Direct raw reads
- Direct scale reads
- Sampling-frequency reporting
- Continuous conversion during buffered capture
- Conversion-ready interrupt through `ALERT/RDY`
- Active-low falling-edge IRQ
- Hardware-backed IIO trigger
- IIO triggered kfifo buffer
- Software timestamps
- One enabled voltage scan channel
- Immutable trigger assignment

The direct-mode files include:

```text
/sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
/sys/bus/iio/devices/iio:deviceX/in_voltage0_scale
/sys/bus/iio/devices/iio:deviceX/in_voltage_sampling_frequency
```

The buffer-related files include:

```text
/sys/bus/iio/devices/iio:deviceX/scan_elements/
/sys/bus/iio/devices/iio:deviceX/buffer/
/sys/bus/iio/devices/iio:deviceX/trigger/current_trigger
```

Buffered samples are read from:

```text
/dev/iio:deviceX
```

---

## 3. Features Not Implemented

This learning driver intentionally does not support:

- AIN1
- AIN2
- AIN3
- Differential channels
- Programmable gain
- Programmable sample rate
- Runtime channel selection
- Comparator threshold events
- Runtime power management
- Oversampling
- Averaging
- Multiple scan masks
- Multiple hardware triggers
- User-selectable external triggers

Comparator threshold events are intentionally kept for a separate project because ADS1115 uses the same `ALERT/RDY` pin for both:

```text
conversion-ready mode
comparator-event mode
```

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
- IIO user-space tools or a small binary-reading test program

Example analog inputs include:

- Joystick `VRx`
- Potentiometer output
- Analog temperature sensor
- Analog light sensor
- Other 0 V to 3.3 V signals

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
| `ALERT/RDY` | GPIO23 | Pin 16 |
| `A0` | Analog sensor output | Not applicable |

Important:

```text
All devices must share the same ground.
Do not apply a voltage higher than the ADS1115 supply voltage to AIN0.
```

---

## 6. ALERT/RDY Electrical Behavior

The ADS1115 `ALERT/RDY` output is:

```text
active low
open drain
```

The Device Tree overlay configures GPIO23 as:

```text
input
internal pull-up enabled
falling-edge interrupt
```

Conceptually:

```text
No conversion-ready event
    -> line pulled high

Conversion completes
    -> ADS1115 pulls line low
    -> falling-edge IRQ
```

For short learning-project wiring, the internal pull-up may be sufficient.

If interrupts are unreliable, add an external pull-up:

```text
4.7 kΩ to 10 kΩ
```

between:

```text
ALERT/RDY
3.3 V
```

---

## 7. Project Files

Recommended project structure:

```text
rpi_ads1115_iio_buffer/
├── rpi_ads1115_iio_buffer.c
├── rpi-ads1115-iio-buffer-overlay.dts
├── Makefile
├── README.md
└── docs/
    └── rpi_ads1115_iio_buffer_flow.png
```

| File | Description |
|---|---|
| `rpi_ads1115_iio_buffer.c` | IIO direct-mode, trigger, and buffer driver |
| `rpi-ads1115-iio-buffer-overlay.dts` | ADS1115 I2C and GPIO23 IRQ description |
| `Makefile` | Builds the kernel module and Device Tree overlay |
| `README.md` | This document |
| `docs/rpi_ads1115_iio_buffer_flow.png` | Architecture and triggered-buffer flow |

---

## 8. Build Outputs

Running:

```bash
make
```

creates:

```text
rpi_ads1115_iio_buffer.ko
rpi-ads1115-iio-buffer.dtbo
```

### Kernel module

```text
rpi_ads1115_iio_buffer.ko
```

Contains:

- I2C client driver
- IIO direct-mode support
- Hardware-backed IIO trigger
- GPIO IRQ handling
- Continuous-conversion configuration
- Triggered kfifo buffer
- Scan data and timestamp handling

### Device Tree overlay

```text
rpi-ads1115-iio-buffer.dtbo
```

Describes:

- I2C bus activation
- ADS1115 address `0x48`
- GPIO23 input and pull-up
- Falling-edge interrupt
- Driver-compatible string

---

## 9. Driver Architecture

The complete buffered-capture path is:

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
ALERT/RDY goes low
    |
    v
GPIO23 falling-edge IRQ
    |
    v
iio_trigger_generic_data_rdy_poll()
    |
    v
IIO hardware trigger
    |
    +-- Top half:
    |      iio_pollfunc_store_time()
    |      save timestamp
    |
    '-- Threaded bottom half:
           rpi_ads1115_trigger_handler()
           read conversion register
           push sample + timestamp
    |
    v
IIO kfifo buffer
    |
    v
/dev/iio:deviceX
```

The complete project flow is shown below:

![Raspberry Pi ADS1115 IIO Buffer Flow](docs/rpi_ads1115_iio_buffer_flow.png)

---

## 10. Direct Mode and Buffer Mode

This driver supports two operating modes.

### Direct mode

User space reads:

```text
in_voltage0_raw
```

The driver:

1. Claims direct mode.
2. Starts one single-shot conversion.
3. Waits 10 ms.
4. Reads one result.
5. Releases direct mode.

### Buffer mode

User space enables the IIO buffer.

The driver:

1. Configures ADS1115 continuous conversion.
2. Enables conversion-ready output.
3. Enables GPIO23 IRQ.
4. Captures every conversion through the IIO trigger.
5. Pushes binary samples into the kfifo buffer.

These modes must not reconfigure the ADS1115 at the same time.

---

## 11. Why Direct and Buffered Access Must Be Mutually Exclusive

A direct raw read changes the ADS1115 into:

```text
single-shot mode
comparator disabled
```

Buffered capture requires:

```text
continuous mode
conversion-ready output enabled
```

If a direct read occurred while the buffer was active, it could stop continuous sampling and break the trigger.

Therefore, the raw-read path uses:

```c
iio_device_claim_direct(indio_dev)
```

If the buffer currently owns the device, the direct read returns:

```text
-EBUSY
```

After the direct conversion completes, the driver calls:

```c
iio_device_release_direct(indio_dev)
```

---

## 12. Device Tree Overlay

The overlay contains two fragments.

### Fragment 0: GPIO23 configuration

```dts
fragment@0 {
    target = <&gpio>;

    __overlay__ {
        ads1115_alert_pins: ads1115_alert_pins {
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
| `brcm,pull = <2>` | Enable pull-up |

### Fragment 1: ADS1115 I2C client

```dts
ads1115_iio_buffer: ads1115-iio-buffer@48 {
    compatible = "zale,rpi-ads1115-iio-buffer";
    reg = <0x48>;
    status = "okay";

    pinctrl-names = "default";
    pinctrl-0 = <&ads1115_alert_pins>;

    interrupt-parent = <&gpio>;
    interrupts = <23 2>;
};
```

The interrupt flag:

```text
2 = IRQ_TYPE_EDGE_FALLING
```

---

## 13. Device Tree Matching

The overlay contains:

```dts
compatible = "zale,rpi-ads1115-iio-buffer";
```

The driver match table contains:

```c
static const struct of_device_id
rpi_ads1115_iio_buffer_of_match[] = {
    {
        .compatible = "zale,rpi-ads1115-iio-buffer",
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
rpi_ads1115_iio_buffer_probe()
```

---

## 14. I2C Address and IRQ

The ADS1115 address is:

```text
0x48
```

because:

```text
ADDR -> GND
```

The Device Tree interrupt property is converted by the kernel into:

```c
client->irq
```

The driver verifies:

```c
if (client->irq <= 0)
```

and fails probe if the `ALERT/RDY` IRQ is missing.

---

## 15. ADS1115 Registers

The driver uses:

| Register | Address | Purpose |
|---|---:|---|
| Conversion | `0x00` | Latest ADC sample |
| Configuration | `0x01` | Channel, mode, rate, comparator control |
| Low threshold | `0x02` | Conversion-ready mode setup |
| High threshold | `0x03` | Conversion-ready mode setup |

---

## 16. Direct-Mode Single-Shot Configuration

The direct read uses:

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

Flow:

```text
write 0xC383
wait 10 ms
read conversion register
```

---

## 17. Idle Configuration

When buffered capture is disabled, the driver writes:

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

This provides a known low-power idle state.

---

## 18. Continuous Conversion-Ready Configuration

Buffered capture uses:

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
| COMP_POL | Active low |
| COMP_LAT | Non-latching |
| COMP_QUE | Assert after one conversion |

This configuration continuously produces new AIN0 samples.

---

## 19. Enabling ADS1115 Conversion-Ready Mode

The ADS1115 uses the threshold-register most-significant bits to select conversion-ready behavior.

The driver writes:

```text
LO_THRESH = 0x0000
HI_THRESH = 0x8000
```

Required condition:

```text
HI_THRESH bit 15 = 1
LO_THRESH bit 15 = 0
```

Then it writes the continuous configuration.

Flow:

```text
Write low threshold
    |
    v
Write high threshold
    |
    v
Write continuous-conversion configuration
    |
    v
ALERT/RDY pulses for conversion completion
```

---

## 20. Sample Rate

The driver reports:

```text
128 Hz
```

through:

```text
in_voltage_sampling_frequency
```

At 128 samples per second:

```text
one conversion period
= 1 / 128 second
= 7.8125 ms
```

The physical trigger should therefore occur approximately 128 times per second while the buffer is active.

---

## 21. Scale

The fixed PGA range is:

```text
±4.096 V
```

The scale is:

```text
4096 mV / 32768 counts
= 0.125 mV/count
```

The driver returns:

```c
*val = 4096;
*val2 = 15;
return IIO_VAL_FRACTIONAL_LOG2;
```

Meaning:

```text
scale = 4096 / 2^15 mV/count
```

---

## 22. IIO Channel Table

The channel table contains:

```text
Channel 0: AIN0 voltage
Channel 1: software timestamp
```

The AIN0 channel supports:

```text
RAW
SCALE
SAMPLING_FREQUENCY
buffered scan data
```

The scan type is:

```text
signed
16 real bits
16 storage bits
CPU endianness
no shift
```

---

## 23. Scan Index

AIN0 uses:

```text
scan_index = 0
```

The software timestamp uses:

```text
scan_index = 1
```

The scan order is therefore:

```text
AIN0 sample
timestamp
```

The available scan mask is:

```text
BIT(0)
```

Meaning:

```text
AIN0 must be enabled in the scan
```

---

## 24. Buffered Scan Structure

The driver defines:

```c
struct rpi_ads1115_iio_buffer_scan {
    s16 sample;
    s64 timestamp __aligned(8);
};
```

Conceptual layout:

```text
bytes 0-1:
    16-bit ADC sample

bytes 2-7:
    alignment padding

bytes 8-15:
    64-bit timestamp
```

The timestamp is aligned to 8 bytes because the IIO core places timestamps at an aligned 64-bit location.

User-space binary readers must use the actual scan layout reported by:

```text
scan_elements/*_type
scan_elements/*_index
```

---

## 25. Why the Buffer Is Binary

The direct sysfs files return text.

The buffered device:

```text
/dev/iio:deviceX
```

returns packed binary scans.

Binary transfer is suitable for continuous sample streams because it is:

- More compact
- Faster
- Easier for fixed scan layouts
- Better suited to high-rate acquisition

Do not use `cat` and expect readable decimal numbers.

Use:

- `hexdump`
- `xxd`
- IIO tools
- A small C or Python reader

---

## 26. IIO Trigger Allocation

The driver allocates a trigger with:

```c
devm_iio_trigger_alloc(
    dev,
    "%s-conversion-ready",
    dev_name(dev)
);
```

A typical trigger name is:

```text
1-0048-conversion-ready
```

The trigger is associated with the IIO device through:

```c
iio_trigger_set_drvdata()
```

---

## 27. Trigger Operations

The trigger operations are:

```c
static const struct iio_trigger_ops rpi_ads1115_trigger_ops = {
    .set_trigger_state = rpi_ads1115_trigger_set_state,
    .validate_device = iio_trigger_validate_own_device,
};
```

### `set_trigger_state`

Enables or disables:

- ADS1115 continuous conversion
- Conversion-ready signaling
- GPIO23 physical IRQ

### `validate_device`

Ensures this trigger is used only with the IIO device that owns it.

---

## 28. Immutable Trigger

The driver calls:

```c
iio_trigger_set_immutable(indio_dev, ads->trigger);
```

This means the learning driver always uses its own ADS1115 conversion-ready trigger.

User space cannot replace it with an unrelated trigger.

This keeps the design simple and prevents invalid trigger combinations.

---

## 29. Physical IRQ Request

The driver requests:

```c
devm_request_irq(
    dev,
    client->irq,
    iio_trigger_generic_data_rdy_poll,
    IRQF_TRIGGER_FALLING | IRQF_NO_AUTOEN,
    dev_name(dev),
    ads->trigger
);
```

Important flags:

### `IRQF_TRIGGER_FALLING`

ADS1115 `ALERT/RDY` is active low.

A conversion-ready event is detected on the falling edge.

### `IRQF_NO_AUTOEN`

The IRQ remains disabled after registration.

It is enabled only when the IIO trigger becomes active.

This prevents interrupts before the buffer is ready.

---

## 30. Trigger Enable Flow

When the buffer activates the trigger:

```text
set_trigger_state(true)
    |
    v
Lock driver state
    |
    v
Program conversion-ready thresholds
    |
    v
Start continuous conversion
    |
    v
Set trigger_enabled = true
    |
    v
Unlock
    |
    v
enable_irq(GPIO23 IRQ)
```

The ADC is configured before the physical IRQ is enabled.

---

## 31. Trigger Disable Flow

When the buffer stops:

```text
set_trigger_state(false)
    |
    v
Set trigger_enabled = false
    |
    v
disable_irq(GPIO23 IRQ)
    |
    v
Wait for active IRQ handler to finish
    |
    v
Return ADS1115 to idle single-shot mode
```

The physical IRQ is stopped before the ADS1115 operating mode is changed.

---

## 32. Physical IRQ to IIO Trigger

When GPIO23 receives a falling edge, the handler is:

```c
iio_trigger_generic_data_rdy_poll()
```

This generic helper informs the IIO trigger core:

```text
New data is ready.
Run the poll functions attached to this trigger.
```

The physical IRQ handler does not perform I2C access.

That is important because I2C operations may sleep.

---

## 33. Poll-Function Top Half

The triggered buffer is configured with:

```c
iio_pollfunc_store_time
```

as its top half.

This helper stores a timestamp close to the physical trigger event.

The timestamp becomes available through:

```c
pollfunc->timestamp
```

in the threaded poll handler.

---

## 34. Poll-Function Thread

The threaded poll handler is:

```c
rpi_ads1115_trigger_handler()
```

It performs:

1. Lock ADS1115 register access.
2. Read the conversion register through I2C.
3. Unlock.
4. Store the sample in the scan structure.
5. Push sample and timestamp into the buffer.
6. Notify the trigger core that processing is complete.

Because this runs in threaded/process context, it can safely perform sleepable I2C operations.

---

## 35. Pushing a Sample into the Buffer

The driver calls:

```c
iio_push_to_buffers_with_timestamp(
    indio_dev,
    &scan,
    pollfunc->timestamp
);
```

This writes:

```text
AIN0 sample
timestamp
```

into the IIO kfifo buffer.

User space later reads the scan from:

```text
/dev/iio:deviceX
```

---

## 36. Why `iio_trigger_notify_done()` Is Required

Every trigger poll must end with:

```c
iio_trigger_notify_done(indio_dev->trig);
```

This tells the trigger core:

```text
The consumer finished processing this trigger event.
The trigger can continue normally.
```

If this call is missing, future trigger handling may stall.

The driver calls it even when:

- I2C reading fails
- Buffer pushing fails

---

## 37. Triggered-Buffer Setup

The driver calls:

```c
devm_iio_triggered_buffer_setup(
    dev,
    indio_dev,
    iio_pollfunc_store_time,
    rpi_ads1115_trigger_handler,
    NULL
);
```

This sets up:

- IIO kfifo buffer
- Poll-function structure
- Timestamp top half
- Threaded sample-reading bottom half
- Standard buffer sysfs files

---

## 38. IIO Device Registration

The driver configures:

```c
indio_dev->name = "rpi_ads1115_iio_buffer";
indio_dev->info = &rpi_ads1115_iio_buffer_info;
indio_dev->modes = INDIO_DIRECT_MODE;
indio_dev->channels = rpi_ads1115_iio_buffer_channels;
indio_dev->num_channels = ...;
indio_dev->available_scan_masks = ...;
```

The device is registered last with:

```c
devm_iio_device_register()
```

Registering last prevents user space from accessing a partially initialized device.

---

## 39. Probe Flow

The complete probe sequence is:

```text
rpi_ads1115_iio_buffer_probe()
    |
    |-- verify SMBus word-data support
    |-- verify Device Tree IRQ
    |
    |-- devm_iio_device_alloc()
    |-- initialize private data and mutex
    |-- i2c_set_clientdata()
    |
    |-- configure IIO channels and scan mask
    |-- put ADS1115 into idle state
    |
    |-- allocate IIO trigger
    |-- configure trigger operations
    |-- request GPIO23 IRQ disabled
    |-- register IIO trigger
    |-- make trigger immutable
    |
    |-- set up triggered buffer
    |-- register IIO device
    '-- probe complete
```

---

## 40. Device-Managed Cleanup

The driver uses device-managed APIs:

```c
devm_iio_device_alloc()
devm_request_irq()
devm_iio_trigger_alloc()
devm_iio_trigger_register()
devm_iio_triggered_buffer_setup()
devm_iio_device_register()
```

During removal, the IIO core disables an active buffer before releasing trigger and IRQ resources.

The remove callback mainly prints a log message.

---

## 41. Build Requirements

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

## 42. Build

Build the module and overlay:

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

Expected outputs:

```text
rpi_ads1115_iio_buffer.ko
rpi-ads1115-iio-buffer.dtbo
```

---

## 43. Makefile Design

The kernel module is declared with:

```make
obj-m := rpi_ads1115_iio_buffer.o
```

The overlay variables are:

```make
OVERLAY_SRC  := rpi-ads1115-iio-buffer-overlay.dts
OVERLAY_DTBO := rpi-ads1115-iio-buffer.dtbo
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
    -o rpi-ads1115-iio-buffer.dtbo \
    rpi-ads1115-iio-buffer-overlay.dts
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

Reboot if required.

---

## 45. Install the Device Tree Overlay

Copy the overlay:

```bash
sudo cp rpi-ads1115-iio-buffer.dtbo \
    /boot/firmware/overlays/
```

Add this line to:

```text
/boot/firmware/config.txt
```

```text
dtoverlay=rpi-ads1115-iio-buffer
```

Reboot:

```bash
sudo reboot
```

---

## 46. Verify the ADS1115

Run:

```bash
sudo i2cdetect -y 1
```

Expected address:

```text
48
```

If a driver already owns the address, the table may show:

```text
UU
```

at `0x48`.

---

## 47. Load the Driver

Run:

```bash
sudo insmod rpi_ads1115_iio_buffer.ko
```

Check:

```bash
lsmod | grep rpi_ads1115_iio_buffer
```

Check kernel logs:

```bash
dmesg | tail -n 60
```

Expected messages include:

```text
Raspberry Pi ADS1115 IIO buffer driver probe start
probe done: I2C address=0x48, IRQ=..., AIN0, +/-4.096V, 128 SPS
```

---

## 48. Find the IIO Device

List IIO devices:

```bash
for d in /sys/bus/iio/devices/iio:device*; do
    echo "$d: $(cat "$d/name" 2>/dev/null)"
done
```

Look for:

```text
rpi_ads1115_iio_buffer
```

Assume the result is:

```text
/sys/bus/iio/devices/iio:device0
```

Then the character device is:

```text
/dev/iio:device0
```

Replace `device0` with the actual number on your system.

---

## 49. Test Direct Mode

Read the raw value:

```bash
cat /sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
```

Read the scale:

```bash
cat /sys/bus/iio/devices/iio:deviceX/in_voltage0_scale
```

Read the sample rate:

```bash
cat \
/sys/bus/iio/devices/iio:deviceX/in_voltage_sampling_frequency
```

Expected sample rate:

```text
128
```

---

## 50. Inspect Scan Elements

Run:

```bash
ls -l \
/sys/bus/iio/devices/iio:deviceX/scan_elements/
```

Important files include:

```text
in_voltage0_en
in_voltage0_index
in_voltage0_type
in_timestamp_en
in_timestamp_index
in_timestamp_type
```

Read them:

```bash
cat \
/sys/bus/iio/devices/iio:deviceX/scan_elements/in_voltage0_type

cat \
/sys/bus/iio/devices/iio:deviceX/scan_elements/in_timestamp_type
```

These files describe the exact binary scan layout.

---

## 51. Check the Current Trigger

Read:

```bash
cat \
/sys/bus/iio/devices/iio:deviceX/trigger/current_trigger
```

Because the driver uses an immutable trigger, the expected value is similar to:

```text
1-0048-conversion-ready
```

---

## 52. Configure the Buffer

Set a buffer length:

```bash
echo 128 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/buffer/length
```

Enable AIN0:

```bash
echo 1 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/scan_elements/in_voltage0_en
```

Enable the timestamp:

```bash
echo 1 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/scan_elements/in_timestamp_en
```

Check configuration:

```bash
cat \
/sys/bus/iio/devices/iio:deviceX/scan_elements/in_voltage0_en

cat \
/sys/bus/iio/devices/iio:deviceX/scan_elements/in_timestamp_en

cat \
/sys/bus/iio/devices/iio:deviceX/buffer/length
```

---

## 53. Enable Buffered Capture

Enable the buffer:

```bash
echo 1 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/buffer/enable
```

This should cause:

```text
IIO trigger enabled
ADS1115 continuous conversion started
GPIO23 IRQ enabled
```

Check:

```bash
cat \
/sys/bus/iio/devices/iio:deviceX/buffer/enable
```

Expected:

```text
1
```

---

## 54. Read Buffered Data

The data is binary.

A simple raw inspection command is:

```bash
sudo timeout 2 \
    dd if=/dev/iio:deviceX bs=16 count=10 status=none \
    | hexdump -C
```

The assumed scan size is commonly 16 bytes for:

```text
2-byte sample
6-byte alignment padding
8-byte timestamp
```

Always verify the scan layout from the `scan_elements` files instead of assuming it blindly.

---

## 55. Why `cat /dev/iio:deviceX` Is Not Ideal

The IIO character device returns binary data.

Running:

```bash
cat /dev/iio:deviceX
```

may:

- Print unreadable characters
- Continue indefinitely
- Make terminal output confusing

Use:

- `dd`
- `hexdump`
- `xxd`
- A structured reader program

---

## 56. Direct Read While Buffer Is Active

While the buffer is enabled, try:

```bash
cat /sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
```

The read should fail with a busy error because:

```text
the IIO buffer owns the device
```

This prevents the direct read from switching ADS1115 out of continuous mode.

---

## 57. Disable Buffered Capture

Disable the buffer:

```bash
echo 0 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/buffer/enable
```

This should:

```text
disable GPIO23 IRQ
return ADS1115 to idle single-shot mode
stop buffered capture
```

After disabling the buffer, direct raw reads should work again.

---

## 58. Basic Test Sequence

A complete test sequence is:

```bash
DEV=/sys/bus/iio/devices/iio:deviceX

echo 0 | sudo tee "$DEV/buffer/enable"
echo 1 | sudo tee "$DEV/scan_elements/in_voltage0_en"
echo 1 | sudo tee "$DEV/scan_elements/in_timestamp_en"
echo 128 | sudo tee "$DEV/buffer/length"

echo 1 | sudo tee "$DEV/buffer/enable"

sudo timeout 2 \
    dd if=/dev/iio:deviceX bs=16 count=20 status=none \
    | hexdump -C

echo 0 | sudo tee "$DEV/buffer/enable"
```

Replace `deviceX` with the actual device number.

---

## 59. Watch Interrupt Activity

Check the IRQ number from:

```bash
dmesg | grep -i "ADS1115 IIO buffer"
```

Then inspect:

```bash
cat /proc/interrupts
```

Look for the driver or I2C device name.

While the buffer is enabled, the interrupt count should increase at approximately:

```text
128 interrupts per second
```

Actual observed timing may vary because of scheduling and measurement overhead.

---

## 60. Buffer Overrun Considerations

The hardware produces samples continuously at 128 SPS.

If user space does not read quickly enough, the kfifo buffer may fill.

A larger buffer length gives user space more time.

Example:

```bash
echo 1024 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/buffer/length
```

However, a larger buffer:

- Uses more kernel memory
- Adds more stored latency
- Does not fix an indefinitely slow reader

---

## 61. Unload the Driver

Disable the buffer first:

```bash
echo 0 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/buffer/enable
```

Then unload:

```bash
sudo rmmod rpi_ads1115_iio_buffer
```

Check:

```bash
lsmod | grep rpi_ads1115_iio_buffer
```

Check logs:

```bash
dmesg | tail
```

Expected:

```text
Raspberry Pi ADS1115 IIO buffer driver removed
```

---

## 62. Disable the Overlay

Remove or comment out:

```text
dtoverlay=rpi-ads1115-iio-buffer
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

## 63. Clean Build Output

Run:

```bash
make clean
```

This removes:

- `rpi_ads1115_iio_buffer.ko`
- Kernel module intermediate files
- `Module.symvers`
- `modules.order`
- `rpi-ads1115-iio-buffer.dtbo`

---

## 64. Makefile Targets

| Target | Description |
|---|---|
| `make` | Build the module and Device Tree overlay |
| `make all` | Build both outputs |
| `make modules` | Build only `rpi_ads1115_iio_buffer.ko` |
| `make dtbo` | Build only `rpi-ads1115-iio-buffer.dtbo` |
| `make clean` | Remove generated build files |

---

## 65. Important APIs

### `devm_iio_device_alloc()`

Allocates the IIO device and private data.

### `iio_priv()`

Returns the driver-private data associated with the IIO device.

### `devm_iio_trigger_alloc()`

Allocates a device-managed IIO trigger.

### `devm_iio_trigger_register()`

Registers the trigger with the IIO core.

### `iio_trigger_set_immutable()`

Makes the hardware trigger fixed for this IIO device.

### `devm_iio_triggered_buffer_setup()`

Creates the triggered kfifo buffer and poll functions.

### `iio_trigger_generic_data_rdy_poll()`

Converts a physical data-ready IRQ into an IIO trigger event.

### `iio_pollfunc_store_time()`

Stores the timestamp near the trigger event.

### `iio_push_to_buffers_with_timestamp()`

Pushes one scan and timestamp into the IIO buffer.

### `iio_trigger_notify_done()`

Marks one trigger poll as complete.

### `iio_device_claim_direct()`

Prevents direct mode from conflicting with active buffered capture.

### `iio_device_release_direct()`

Releases the direct-mode claim.

### `IRQF_NO_AUTOEN`

Requests the physical IRQ in a disabled state.

---

## 66. Common Problems

### 66.1 Kernel headers are missing

Check:

```bash
ls /lib/modules/$(uname -r)/build
```

### 66.2 `dtc` is missing

Install:

```bash
sudo apt install device-tree-compiler
```

### 66.3 ADS1115 address `0x48` is not detected

Check:

- ADS1115 power
- Shared ground
- SDA and SCL wiring
- `ADDR -> GND`
- I2C enabled

Run:

```bash
sudo i2cdetect -y 1
```

### 66.4 Probe reports missing ALERT/RDY IRQ

Check:

```dts
interrupt-parent = <&gpio>;
interrupts = <23 2>;
```

Also check:

```text
ALERT/RDY -> GPIO23 / physical pin 16
```

### 66.5 Trigger exists but no samples arrive

Possible causes:

- ALERT/RDY is not connected
- GPIO23 has no pull-up
- Open-drain line is floating
- Buffer is not enabled
- AIN0 scan element is disabled
- Physical IRQ does not increment
- ADS1115 conversion-ready mode was not configured

Try an external pull-up resistor.

### 66.6 Buffer enable fails

Check:

- `in_voltage0_en` is `1`
- The trigger exists
- The current trigger is assigned
- No other process owns the IIO buffer
- Kernel logs for trigger-state errors

### 66.7 Direct raw read returns busy

This is expected while the buffer is enabled.

Disable the buffer first:

```bash
echo 0 | sudo tee \
/sys/bus/iio/devices/iio:deviceX/buffer/enable
```

### 66.8 Binary samples look incorrect

Check:

- `scan_elements/in_voltage0_type`
- `scan_elements/in_timestamp_type`
- Scan alignment
- Host endianness
- Number of enabled channels
- Read block size

Do not assume a packed 10-byte scan.

The timestamp is aligned.

### 66.9 Timestamp values look incorrect

The timestamp is a 64-bit IIO timestamp.

Make sure user space reads it from the correct aligned offset and uses a signed or unsigned 64-bit type as appropriate.

### 66.10 Interrupt count does not increase

Check:

```bash
cat /proc/interrupts
```

Possible causes:

- Buffer not enabled
- IRQ remains disabled
- Wrong GPIO pin
- Wrong edge polarity
- Missing pull-up
- ALERT/RDY not configured for conversion-ready mode

### 66.11 Samples stop after one event

Check that the trigger handler always calls:

```c
iio_trigger_notify_done()
```

The supplied driver does this on both success and error paths.

### 66.12 Sample rate is not exactly 128 in user-space timing

The ADS1115 conversion rate is fixed at 128 SPS, but observed delivery can be affected by:

- IRQ latency
- Thread scheduling
- I2C transaction duration
- User-space read timing
- Buffering

---

## 67. Recommended Study Flow

1. Review the earlier direct-mode ADS1115 IIO driver.
2. Understand the difference between single-shot and continuous conversion.
3. Verify `ALERT/RDY` wiring and open-drain behavior.
4. Read the Device Tree GPIO23 IRQ configuration.
5. Study the conversion-ready threshold values.
6. Follow trigger allocation and registration.
7. Understand `IRQF_NO_AUTOEN`.
8. Follow `set_trigger_state(true)`.
9. Follow the physical IRQ into `iio_trigger_generic_data_rdy_poll()`.
10. Study the timestamp top half.
11. Study the threaded I2C sample read.
12. Study the scan structure and alignment.
13. Follow `iio_push_to_buffers_with_timestamp()`.
14. Confirm `iio_trigger_notify_done()` is always called.
15. Understand why direct reads return busy during buffer capture.
16. Configure scan elements and buffer length.
17. Read binary data from `/dev/iio:deviceX`.
18. Decode sample and timestamp fields.
19. Disable the buffer and verify direct reads again.
20. Unload and clean the project.

---

## 68. Possible Next Improvements

After understanding this driver, useful extensions include:

- Add AIN1, AIN2, and AIN3
- Add multiple scan masks
- Add differential channels
- Make sample rate configurable
- Make PGA configurable
- Add comparator threshold events
- Add runtime power management
- Add oversampling
- Add sample averaging
- Add a user-space binary capture application
- Add CSV export
- Add waveform plotting
- Add buffer-overrun statistics
- Add IIO event support in a separate driver
- Compare hardware trigger with software timer trigger
- Compare this learning driver with the upstream ADS1015/ADS1115 IIO driver

---

## 69. Key Takeaways

- ADS1115 runs continuously while the IIO buffer is active.
- `ALERT/RDY` signals each completed conversion.
- GPIO23 converts the hardware signal into a Linux IRQ.
- The physical IRQ feeds a hardware-backed IIO trigger.
- The top half stores a timestamp.
- The threaded poll function performs sleepable I2C access.
- Each scan contains one 16-bit sample and one aligned 64-bit timestamp.
- `iio_push_to_buffers_with_timestamp()` stores the scan in the kfifo.
- `/dev/iio:deviceX` returns binary buffered data.
- Direct raw reads use single-shot mode.
- Direct reads are blocked while buffered capture is active.
- `IRQF_NO_AUTOEN` prevents premature interrupts.
- Trigger enable starts continuous conversion and enables the IRQ.
- Trigger disable stops the IRQ and returns the ADS1115 to idle mode.
- `iio_trigger_notify_done()` is required after every trigger poll.
- The fixed sample rate is 128 SPS.
- The fixed scale is 0.125 mV per count.
