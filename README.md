# Raspberry Pi Linux Device Driver Examples

This repository contains a collection of Linux kernel driver examples developed for Raspberry Pi 5.

The projects begin with software-only kernel modules and gradually progress to character devices, sysfs, blocking I/O, polling, kernel timers, workqueues, platform drivers, GPIO interrupts, the Linux input subsystem, PWM, I2C client drivers, Industrial I/O direct mode, triggered buffers, threshold events, hardware monitoring, and finally an Entity Manager-style, configuration-driven OpenBMC thermal-management integration demo.

Each project is designed to demonstrate one or more Linux kernel concepts with readable source code, detailed comments, build instructions, test procedures, and a project-specific README.

---

## 1. Repository Purpose

The purpose of this repository is to provide a progressive learning path for Linux device driver development.

The examples are organized so that a beginner can start with a simple software-only character driver and gradually move toward real Raspberry Pi hardware drivers.

The repository covers:

- Out-of-tree Linux kernel module development
- Character devices
- Misc devices
- `read()`, `write()`, and `ioctl()`
- Sysfs and module parameters
- Blocking and non-blocking I/O
- Wait queues and `poll()`
- Kernel timers
- Workqueues and delayed work
- Kernel threads
- Completions
- Platform drivers
- Device Tree overlays
- GPIO descriptor APIs
- GPIO interrupts
- Software debounce
- Spinlocks
- Linux input devices
- Linux LED devices
- Linux PWM consumers and hardware brightness control
- I2C client drivers
- ADS1115 ADC access
- Industrial I/O direct mode
- IIO hardware triggers and triggered buffers
- IIO threshold events
- Hardware monitoring
- OpenBMC-style D-Bus sensor objects
- `sd-bus` service development
- Entity Manager-style JSON hardware configuration
- Configuration D-Bus object publication
- Dynamic Sensor object creation and removal
- Configuration hot reload with last-known-good fallback
- Configuration-driven warning and critical thresholds
- Event-driven thermal policy
- Threshold hysteresis and fail-safe handling
- systemd service dependency ordering and supervision
- Privileged temperature injection for repeatable validation

The examples are intended for learning and experimentation rather than direct production deployment.

---

## 2. Target Platform

The examples were developed and tested with:

- Raspberry Pi 5 Model B
- Raspberry Pi OS
- Linux kernel `6.18.34+rpt-rpi-2712`
- Native compilation on Raspberry Pi
- Out-of-tree kernel module builds
- Device Tree overlays compiled with `dtc`

Other Raspberry Pi boards and kernel versions may also work, but small GPIO, Device Tree, kernel API, or configuration changes may be required.

---

## 3. Repository Structure

The repository is divided into five main learning stages:

```text
Software-Only Driver Fundamentals
        |
        v
Kernel Execution and Synchronization
        |
        v
Platform, GPIO, IRQ, Input, LED, and PWM Drivers
        |
        v
I2C, ADS1115, IIO Buffer/Event, and Hwmon Drivers
        |
        v
Entity Manager-Style OpenBMC Thermal Management Integration
```

Most project directories contain:

```text
project_name/
├── driver_source.c
├── Makefile
├── README.md
├── Device Tree overlay source when required
├── user-space test program when required
└── docs/
    └── project_flow.png
```

---

## 4. Recommended Learning Roadmap

### Phase 1: Linux Driver Fundamentals

These projects introduce the basic communication path between user space and kernel space.

| Project | Main Topic | Typical User Interface |
|---|---|---|
| [`simple_rw`](simple_rw/) | Character device `read()` and `write()` | `/dev/...` |
| [`simple_sysfs`](simple_sysfs/) | Sysfs attributes | `/sys/class/...` |
| [`simple_param`](simple_param/) | Kernel module parameters | `/sys/module/.../parameters/` |
| [`simple_misc_rw`](simple_misc_rw/) | Misc device registration | `/dev/...` |
| [`simple_private`](simple_private/) | Per-open `file->private_data` | `/dev/...` |
| [`simple_ioctl`](simple_ioctl/) | IOCTL communication | `/dev/...` |
| [`simple_blocking`](simple_blocking/) | Blocking read and wait queues | `/dev/...` |
| [`simple_poll`](simple_poll/) | `poll()`, non-blocking I/O, and wait queues | `/dev/...` |

Recommended order:

```text
simple_rw
    |
    v
simple_sysfs
    |
    v
simple_param
    |
    v
simple_misc_rw
    |
    v
simple_private
    |
    v
simple_ioctl
    |
    v
simple_blocking
    |
    v
simple_poll
```

---

### Phase 2: Kernel Execution and Synchronization

These projects demonstrate asynchronous execution and synchronization mechanisms inside the kernel.

| Project | Main Topic |
|---|---|
| [`simple_timer`](simple_timer/) | Kernel timer |
| [`simple_workqueue`](simple_workqueue/) | Workqueue |
| [`simple_timer_wq`](simple_timer_wq/) | Timer plus workqueue |
| [`simple_delayed_work`](simple_delayed_work/) | Delayed work |
| [`simple_kthread`](simple_kthread/) | Kernel thread |
| [`simple_completion_wq`](simple_completion_wq/) | Completion plus workqueue |

Recommended order:

```text
simple_timer
    |
    v
simple_workqueue
    |
    v
simple_timer_wq
    |
    v
simple_delayed_work
    |
    v
simple_kthread
    |
    v
simple_completion_wq
```

Important execution-context differences:

| Mechanism | Execution Context | May Sleep? | Typical Use |
|---|---|---:|---|
| Timer callback | Atomic context | No | Schedule time-based kernel activity |
| Workqueue | Process context | Yes | Deferred operations that may sleep |
| Delayed work | Process context | Yes | Deferred work after a delay |
| Kernel thread | Dedicated task context | Yes | Long-running background processing |
| Completion | Synchronization primitive | Depends on caller | Wait for an operation to finish |

---

### Phase 3: Platform, GPIO, IRQ, Input, LED, and PWM Drivers

These projects move from software-only examples to real Raspberry Pi peripherals and then add hardware PWM brightness control.

| Project | Main Topic | Linux Subsystem |
|---|---|---|
| [`simple_sw_platform`](simple_sw_platform/) | Software-only platform driver | Platform bus |
| [`rpi_rgb_led`](rpi_rgb_led/) | GPIO-controlled RGB LED | LED subsystem |
| [`rpi_rgb_led_pwm`](rpi_rgb_led_pwm/) | RGB LED brightness with Raspberry Pi 5 RP1 PWM | PWM + LED subsystem |
| [`rpi_button_input`](rpi_button_input/) | GPIO button and interrupt | Input subsystem |
| [`rpi_button_input_delay_work`](rpi_button_input_delay_work/) | GPIO IRQ plus delayed-work debounce | Input subsystem |
| [`rpi_button_input_delay_work_spin`](rpi_button_input_delay_work_spin/) | Debounce plus spinlock-protected state | Input subsystem |
| [`rpi_btn_rgb_cycle`](rpi_btn_rgb_cycle/) | Button-controlled RGB color cycle | Platform/GPIO |

Recommended order:

```text
simple_sw_platform
    |
    v
rpi_rgb_led
    |
    v
rpi_rgb_led_pwm
    |
    v
rpi_button_input
    |
    v
rpi_button_input_delay_work
    |
    v
rpi_button_input_delay_work_spin
    |
    v
rpi_btn_rgb_cycle
```

The PWM project adds another important hardware-control path:

```text
LED brightness 0..255
        |
        v
Linux LED subsystem
        |
        v
PWM consumer API
        |
        v
RP1 PWM0 hardware
        |
        v
GPIO12 / GPIO13 / GPIO18
        |
        v
RGB LED brightness
```

The updated delayed-work button project uses the following names:

```text
Directory:
    rpi_button_input_delay_work/

Driver source:
    rpi_button_input_delay_work.c

Device Tree source:
    rpi-button-delay-work-overlay.dts

Kernel module:
    rpi_button_input_delay_work.ko

Device Tree binary:
    rpi-button-delay-work.dtbo

Platform driver name:
    rpi_button_input_delay_work

Device Tree compatible string:
    zale,rpi-button-input-delay-work
```

This naming avoids conflicts with the earlier `rpi_button_input` project.

---

### Phase 4: I2C, ADS1115, IIO, Events, Buffers, and Hwmon

These projects demonstrate how the same ADS1115 hardware can be exposed through different Linux subsystems and how a simple IIO direct-mode driver can be extended with hardware-triggered buffering and threshold events.

| Project | Main Topic | User-Space Interface |
|---|---|---|
| [`rpi_ads1115_joystick`](rpi_ads1115_joystick/) | ADS1115 joystick with custom sysfs | `/sys/bus/i2c/devices/...` |
| [`rpi_ads1115_joystick_input`](rpi_ads1115_joystick_input/) | Joystick through input subsystem | `/dev/input/eventX` |
| [`rpi_ads1115_joy_rgb_cycle`](rpi_ads1115_joy_rgb_cycle/) | Joystick-controlled RGB LED | Direct kernel GPIO control |
| [`rpi_ads1115_iio`](rpi_ads1115_iio/) | Simplified ADS1115 IIO direct mode | `/sys/bus/iio/devices/iio:deviceX/` |
| [`rpi_ads1115_iio_buffer`](rpi_ads1115_iio_buffer/) | ALERT/RDY hardware trigger and IIO kfifo buffer | `/dev/iio:deviceX` + IIO buffer sysfs |
| [`rpi_ads1115_iio_event`](rpi_ads1115_iio_event/) | Rising/falling threshold events with ADS1115 comparator | IIO `events/` sysfs + event monitor |
| [`rpi_ads1115_hwmon`](rpi_ads1115_hwmon/) | ADS1115 voltage through hwmon | `/sys/class/hwmon/hwmonX/` |

Recommended order:

```text
rpi_ads1115_joystick
    |
    v
rpi_ads1115_joystick_input
    |
    v
rpi_ads1115_joy_rgb_cycle
    |
    v
rpi_ads1115_iio
    |
    v
rpi_ads1115_iio_buffer
    |
    v
rpi_ads1115_iio_event
    |
    v
rpi_ads1115_hwmon
```

The three IIO projects form a useful progression:

```text
rpi_ads1115_iio
    |
    | On-demand single conversion
    | RAW + SCALE
    v
rpi_ads1115_iio_buffer
    |
    | Continuous conversion
    | ALERT/RDY -> GPIO23 IRQ
    | Hardware trigger -> timestamped kfifo scans
    v
rpi_ads1115_iio_event
    |
    | ADS1115 traditional comparator
    | Rising/falling threshold configuration
    | Timestamped IIO events
    v
Understand IIO direct data, streaming data, and event notification
```

The ADS1115 examples demonstrate an important Linux driver concept:

```text
One hardware device
        |
        +-- Custom sysfs interface
        |
        +-- Linux input subsystem
        |
        +-- IIO direct mode
        |
        +-- IIO triggered buffer
        |
        +-- IIO threshold events
        |
        '-- Hwmon subsystem
```

The most suitable subsystem depends on how user space is expected to consume the data: occasional reads, input events, continuous sample streams, threshold notifications, or hardware-monitoring values.

---

### Phase 5: Entity Manager-Style OpenBMC Thermal Management Integration

The final phase combines the earlier kernel-driver projects with an OpenBMC-style, configuration-driven system-management architecture.

| Project | Main Topic | Main Interfaces |
|---|---|---|
| [`rpi_openbmc_thermal_demo`](rpi_openbmc_thermal_demo/) | Entity Manager-style thermal sensor and LED policy demo | JSON + hwmon + system D-Bus + systemd + LED sysfs |

This project integrates:

- `rpi_ads1115_iio` as the ADS1115 ADC provider
- `rpi_ky013_hwmon` as the KY-013 temperature hwmon consumer
- `rpi_rgb_led_pwm` as the hardware status indicator
- Entity Manager-style JSON hardware configuration
- A Configuration Manager that publishes Configuration objects on D-Bus
- A Sensor Reactor that discovers Configuration objects and dynamically creates Sensor objects
- A separate alarm-driven thermal policy daemon
- systemd dependency ordering and supervision
- Warning and critical thresholds configured in JSON
- Threshold hysteresis
- Sensor availability and stale-publisher fail-safe behavior
- Privileged runtime temperature injection
- Automated configuration, threshold, dynamic-sensor, LED-state, and hysteresis tests

The architecture is:

```text
Entity Manager-Style JSON
        |
        v
Configuration Manager
        |
        v
Configuration D-Bus Objects
        |
        v
KY-013 Sensor Reactor <-----------------------------+
        |                                           |
        |                                           |
        |                              KY-013 NTC   |
        |                                  |        |
        |                                  v        |
        |                              ADS1115 AIN0 |
        |                                  |        |
        |                                  v        |
        |                           rpi_ads1115_iio  |
        |                                  |        |
        |                                  v        |
        |                           rpi_ky013_hwmon  |
        |                                  |        |
        +<-------------------------- temp1_input ---+
        |
        v
OpenBMC-Style Sensor Objects
        |
        +-- Sensor.Value
        +-- Availability
        +-- Warning Alarm
        '-- Critical Alarm
        |
        v
System D-Bus
        |
        v
Thermal LED Policy
        |
        +-- Normal   -> Green
        +-- Warning  -> Yellow
        +-- Critical -> Red
        '-- Fault    -> Blinking Blue
                 |
                 v
          rpi_rgb_led_pwm
                 |
                 v
              RGB LED
```

This architecture deliberately separates **hardware configuration**, **sensor creation**, and **thermal policy**.

---

#### Entity Manager-Style Configuration

The hardware configuration is stored as data instead of being compiled directly into the sensor service.

Default configuration file:

```text
entity-manager/configurations/rpi5_ky013_thermal_board.json
```

The JSON describes information such as:

```text
Sensor Name
Hwmon Driver Name
Hwmon Input
Power State
Minimum / Maximum Value
Warning Threshold
Critical Threshold
Hysteresis
```

The default KY-013 configuration includes:

```text
Name          : KY013 Ambient
HwmonName     : rpi_ky013_hwmon
Input         : temp1_input
WarningHigh   : 30 C
CriticalHigh  : 38 C
Hysteresis    : 2 C
MinValue      : -40 C
MaxValue      : 125 C
```

A JSON schema is also included:

```text
entity-manager/schemas/rpi_ky013.schema.json
```

The schema documents and validates the expected configuration structure.

---

#### Configuration Manager

The Configuration Manager reads and validates the JSON file and publishes each valid `RPiKY013` entry as a D-Bus Configuration object.

Configuration service:

```text
Service:
    xyz.openbmc_project.EntityManager.RPi

Root:
    /xyz/openbmc_project/inventory/system/board/rpi5_thermal

Configuration interface:
    xyz.openbmc_project.Configuration.RPiKY013
```

A default configuration object is published under:

```text
/xyz/openbmc_project/inventory/system/board/rpi5_thermal/KY013_Ambient
```

Properties include:

```text
Name
HwmonName
Input
WarningHigh
CriticalHigh
Hysteresis
MinValue
MaxValue
```

The service also provides:

```text
ListConfigurations()
ConfigurationsChanged
ObjectManager
```

This creates an Entity Manager-style separation:

```text
JSON Hardware Description
        |
        v
Configuration Manager
        |
        v
D-Bus Configuration Objects
```

---

#### Configuration Hot Reload

The Configuration Manager monitors the JSON configuration file.

When a valid configuration change is detected:

```text
JSON Modified
      |
      v
Configuration Manager Reload
      |
      v
Configuration Objects Rebuilt
      |
      v
ConfigurationsChanged Signal
      |
      v
Sensor Reactor Refresh
      |
      v
Sensor Objects Recreated
```

Invalid configuration updates are rejected and the **last known-good configuration remains active**.

This prevents a malformed runtime configuration from immediately removing the working sensor definition.

---

#### Dynamic Sensor Reactor

The Sensor Reactor no longer owns static sensor configuration.

Instead, it consumes Configuration objects from D-Bus and creates OpenBMC-style Sensor objects dynamically.

Conceptually:

```text
Configuration D-Bus Objects
        |
        v
Sensor Reactor
        |
        +-- Find hwmon device
        +-- Read configured input
        +-- Apply configured range
        +-- Apply warning threshold
        +-- Apply critical threshold
        +-- Apply hysteresis
        |
        v
Dynamic Sensor Object
```

Default Sensor:

```text
Service:
    xyz.openbmc_project.RPi.KY013Sensor

Object:
    /xyz/openbmc_project/sensors/temperature/KY013_Ambient
```

Published interfaces include:

| Interface | Purpose |
|---|---|
| `xyz.openbmc_project.Sensor.Value` | Temperature value, unit, minimum, and maximum |
| `xyz.openbmc_project.State.Decorator.Availability` | Sensor availability |
| `xyz.openbmc_project.Sensor.Threshold.Warning` | Warning threshold and alarm state |
| `xyz.openbmc_project.Sensor.Threshold.Critical` | Critical threshold and alarm state |
| `xyz.openbmc_project.RPi.Sensor.TestMode` | Runtime temperature injection |

A configuration can therefore create or remove Sensor objects without recompiling the sensor service.

---

#### Dynamic Sensor Creation

The repository includes a test that temporarily adds another `RPiKY013` entry to the JSON configuration.

For example:

```text
Existing JSON
    |
    +-- KY013 Ambient
    |
    +-- KY013 Test Channel
            |
            v
Configuration Manager
            |
            v
Two Configuration Objects
            |
            v
Sensor Reactor
            |
            v
Two Sensor Objects
```

The test verifies that the additional D-Bus Sensor appears dynamically.

This demonstrates an important OpenBMC design idea:

> Hardware inventory and sensor instantiation can be driven by configuration data instead of requiring a separate compiled sensor process for every device.

---

#### Configuration-Driven Thresholds

Warning and critical thresholds are owned by the configuration/sensor path instead of the thermal-policy daemon.

Default values are:

| Setting | Value |
|---|---:|
| Warning High | `30 C` |
| Critical High | `38 C` |
| Hysteresis | `2 C` |

The policy daemon consumes the published alarm states:

```text
WarningAlarmHigh
CriticalAlarmHigh
Available
```

rather than independently calculating the threshold from the temperature.

This prevents duplicated threshold logic between the Sensor and policy services.

A threshold update therefore follows this path:

```text
JSON WarningHigh Changed
        |
        v
Configuration Manager
        |
        v
ConfigurationsChanged
        |
        v
Sensor Reactor Rebuild
        |
        v
New WarningHigh Property
        |
        v
Thermal Policy Uses New Alarm State
```

No recompilation is required.

---

#### Thermal State Machine

The default behavior is:

| Temperature / Condition | Published State | RGB LED |
|---|---|---|
| Below `30 C` | No alarm | Green |
| At or above `30 C` | Warning high | Yellow |
| At or above `38 C` | Critical high | Red |
| Sensor unavailable or stale | Fault | Blinking blue |

The Sensor Reactor applies the configured hysteresis.

The thermal policy does not need to know the numerical warning and critical thresholds.

---

#### Runtime Temperature Injection

A privileged test tool can inject a temperature into the Sensor Reactor:

```text
thermal_test_ctl
        |
        v
Sensor Reactor
        |
        v
Sensor.Value + Threshold Alarms
        |
        v
System D-Bus
        |
        v
Thermal Policy
        |
        v
Physical RGB LED
```

Example:

```bash
sudo thermal_test_ctl status
sudo thermal_test_ctl set 25
sudo thermal_test_ctl set 32
sudo thermal_test_ctl set 40
sudo thermal_test_ctl clear
```

Injection exists only in RAM.

Restarting the Sensor Reactor restores normal hardware mode.

Because injection enters through the Sensor Reactor, the test still exercises the normal D-Bus publication, threshold alarm, policy, and LED-control path.

---

#### systemd Supervision

The updated demo installs three supervised services:

```text
rpi-entity-manager.service
        |
        v
rpi-ky013-sensor.service
        |
        v
rpi-thermal-led-policy.service
```

Their responsibilities are intentionally separated:

| Service | Responsibility |
|---|---|
| `rpi-entity-manager.service` | JSON validation and Configuration D-Bus publication |
| `rpi-ky013-sensor.service` | Configuration consumption, hwmon reading, and dynamic Sensor creation |
| `rpi-thermal-led-policy.service` | Alarm-state consumption and RGB LED policy |

This demonstrates a layered system-management architecture:

```text
Kernel Drivers
      |
      v
Linux IIO / hwmon / LED Interfaces
      |
      v
Configuration Manager
      |
      v
Configuration D-Bus Objects
      |
      v
Sensor Reactor
      |
      v
Sensor D-Bus Objects
      |
      v
Policy Daemon
      |
      v
systemd Supervision
```

---

#### Validation

The project now validates both the original thermal path and the new configuration-driven architecture.

Included validation areas are:

```text
JSON / Schema Validation
        |
        v
Configuration D-Bus Discovery
        |
        v
Dynamic Sensor Creation
        |
        v
Threshold Update
        |
        v
hwmon Temperature Read
        |
        v
Sensor.Value / Alarm Publication
        |
        v
Thermal Policy
        |
        v
Physical RGB LED
        |
        v
Hysteresis / Fail-Safe Validation
```

Important tests include:

```text
test_entity_manager_json.py
test_configuration_discovery.sh
test_dynamic_sensor_creation.sh
test_threshold_update.sh
test_led_states.sh
test_hysteresis.sh
test_threshold_logic.cpp
```

Two especially useful integration tests are:

```text
test_threshold_update.sh
```

which temporarily changes `WarningHigh` and verifies that the rebuilt Sensor publishes the new value, and:

```text
test_dynamic_sensor_creation.sh
```

which temporarily adds another JSON sensor entry and verifies that a second Sensor object appears without recompiling the project.

---

#### Important Scope Note

This is intentionally an **Entity Manager-style Raspberry Pi OS lab**.

It demonstrates OpenBMC design concepts including:

- Configuration-driven hardware description
- Configuration objects on D-Bus
- Separation between configuration publisher and Sensor Reactor
- Dynamic Sensor object creation
- OpenBMC-style Sensor interfaces
- Shared D-Bus state
- Alarm-driven policy
- Threshold ownership in the Sensor/configuration path
- systemd supervision
- Fail-safe behavior

It does **not** claim to run the complete OpenBMC software stack or the official implementations of:

- Entity Manager
- Object Mapper
- `dbus-sensors`
- phosphor-logging
- bmcweb
- Redfish
- Full OpenBMC Yocto image integration

The custom Configuration Manager and Sensor Reactor are teaching implementations of the Entity Manager/reactor pattern.

A future full OpenBMC project can reuse the hardware architecture while replacing these teaching components with the corresponding official OpenBMC services.

---

## 5. Linux Subsystems and Mechanisms Covered

| Subsystem or Mechanism | Example Projects |
|---|---|
| Character device | `simple_rw`, `simple_ioctl`, `simple_blocking`, `simple_poll` |
| Misc device | `simple_misc_rw`, `simple_private` |
| Sysfs | `simple_sysfs`, `simple_sw_platform`, ADS1115 examples |
| Module parameters | `simple_param` |
| Wait queue | `simple_blocking`, `simple_poll` |
| Polling interface | `simple_poll` |
| Kernel timer | `simple_timer`, `simple_timer_wq` |
| Workqueue | `simple_workqueue`, `simple_timer_wq`, `simple_completion_wq` |
| Delayed work | `simple_delayed_work`, `rpi_button_input_delay_work` |
| Kernel thread | `simple_kthread` |
| Completion | `simple_completion_wq` |
| Platform driver | `simple_sw_platform`, Raspberry Pi GPIO projects |
| Device Tree | Raspberry Pi GPIO and ADS1115 projects |
| GPIO descriptor API | RGB LED and button projects |
| GPIO interrupt | Button projects |
| Spinlock | `rpi_button_input_delay_work_spin` |
| Input subsystem | Button and joystick input projects |
| LED subsystem | `rpi_rgb_led`, `rpi_rgb_led_pwm` |
| PWM subsystem | `rpi_rgb_led_pwm` |
| I2C client driver | ADS1115 projects |
| Industrial I/O direct mode | `rpi_ads1115_iio`, `rpi_ads1115_iio_buffer`, `rpi_ads1115_iio_event` |
| IIO hardware trigger | `rpi_ads1115_iio_buffer` |
| IIO triggered buffer / kfifo | `rpi_ads1115_iio_buffer` |
| IIO threshold events | `rpi_ads1115_iio_event` |
| Threaded IRQ | `rpi_button_input`, `rpi_ads1115_iio_event` |
| Hardware monitoring | `rpi_ads1115_hwmon`, `rpi_openbmc_thermal_demo` |
| D-Bus configuration service | `rpi_openbmc_thermal_demo` |
| Entity Manager-style JSON configuration | `rpi_openbmc_thermal_demo` |
| D-Bus ObjectManager / configuration objects | `rpi_openbmc_thermal_demo` |
| Dynamic Sensor object creation | `rpi_openbmc_thermal_demo` |
| Configuration hot reload | `rpi_openbmc_thermal_demo` |
| D-Bus sensor service | `rpi_openbmc_thermal_demo` |
| `sd-bus` / `sd-event` | `rpi_openbmc_thermal_demo` |
| systemd supervision | `rpi_openbmc_thermal_demo` |
| Thermal policy / hysteresis | `rpi_openbmc_thermal_demo` |
| Fail-safe monitoring | `rpi_openbmc_thermal_demo` |

---

## 6. Hardware Requirements

### Base Platform

You need:

- Raspberry Pi 5 or another compatible Raspberry Pi
- Raspberry Pi OS
- Kernel headers matching the running kernel
- GNU Make
- GCC
- Device Tree Compiler
- Root privileges for loading kernel modules and overlays

### Optional Hardware

Depending on the project, you may also need:

- RGB LED module
- Push-button module
- ADS1115 analog-to-digital converter
- Analog joystick module
- Analog sensor, potentiometer, or other AIN0 test source
- KY-013 NTC temperature sensor module
- Jumper wires
- Breadboard when required by the selected hardware module

Raspberry Pi does not provide a built-in general-purpose analog-to-digital converter. The ADS1115 is therefore used to read analog joystick and sensor voltages. The IIO buffer and event projects additionally connect ADS1115 `ALERT/RDY` to GPIO23 for conversion-ready interrupts or comparator threshold events.

---

## 7. Install Build Dependencies

Update the package list:

```bash
sudo apt update
```

Install common build tools:

```bash
sudo apt install build-essential device-tree-compiler
```

Install matching Raspberry Pi kernel headers if they are not already present.

Verify the running kernel:

```bash
uname -r
```

Verify the kernel build directory:

```bash
ls /lib/modules/$(uname -r)/build
```

Verify the Device Tree Compiler:

```bash
dtc --version
```

Some projects require additional user-space test tools.

For input-device testing:

```bash
sudo apt install evtest
```

For ADS1115 and I2C testing:

```bash
sudo apt install i2c-tools
```

The IIO event project can also use `iio_event_monitor` from the Linux kernel `tools/iio/` utilities when it is not provided by the distribution.

For the OpenBMC-style thermal demo, install the D-Bus and systemd development dependencies:

```bash
sudo apt install cmake pkg-config libsystemd-dev libjson-c-dev dbus python3
```

---

## 8. Common Kernel Module Build Flow

Enter a project directory:

```bash
cd project_name
```

Build the project:

```bash
make
```

For a software-only driver, the main output is normally:

```text
driver_name.ko
```

Load the module:

```bash
sudo insmod driver_name.ko
```

Check the loaded module:

```bash
lsmod | grep driver_name
```

View recent kernel messages:

```bash
dmesg | tail -n 50
```

Watch kernel messages continuously:

```bash
sudo dmesg -w
```

Unload the module:

```bash
sudo rmmod driver_name
```

Clean generated build files:

```bash
make clean
```

The common out-of-tree build command used by the Makefiles is:

```bash
make -C /lib/modules/$(uname -r)/build M=$(pwd) modules
```

---

## 9. Device Tree Overlay Build Flow

Hardware projects normally build two files:

```text
driver_name.ko
overlay_name.dtbo
```

Build both outputs:

```bash
make
```

Build only the kernel module when supported:

```bash
make modules
```

Build only the Device Tree overlay when supported:

```bash
make dtbo
```

There are two common ways to load a Device Tree overlay.

---

## 10. Method 1: Temporary Runtime Overlay Loading

Runtime loading is convenient during driver development because it does not require copying the overlay to the boot overlay directory or rebooting the Raspberry Pi.

Build the overlay:

```bash
make dtbo
```

Load the generated `.dtbo` file directly from the current project directory:

```bash
sudo dtoverlay ./overlay_name.dtbo
```

For example:

```bash
sudo dtoverlay ./rpi-button-delay-work.dtbo
```

This method directly loads the file specified in the command.

It does not require:

```bash
sudo cp overlay_name.dtbo /boot/firmware/overlays/
```

List runtime-loaded overlays:

```bash
sudo dtoverlay -l
```

Load the corresponding kernel module:

```bash
sudo insmod driver_name.ko
```

For the updated delayed-work button project:

```bash
sudo dtoverlay ./rpi-button-delay-work.dtbo
sudo insmod rpi_button_input_delay_work.ko
```

Before removing the overlay, first stop user-space programs that are using the device.

Then unload the kernel module:

```bash
sudo rmmod driver_name
```

Remove the most recently loaded overlay:

```bash
sudo dtoverlay -r
```

You may also remove an overlay using the identifier shown by:

```bash
sudo dtoverlay -l
```

Example:

```bash
sudo dtoverlay -r 0
```

Runtime-loaded overlays are temporary and normally disappear after reboot.

Not every overlay or bound driver can be safely removed at runtime. Always unload the corresponding driver before attempting to remove its overlay.

---

## 11. Method 2: Persistent Boot-Time Overlay Loading

Boot-time loading is appropriate when the hardware should be created automatically whenever the Raspberry Pi starts.

Build the overlay:

```bash
make dtbo
```

Copy the generated `.dtbo` file to the Raspberry Pi overlay directory:

```bash
sudo cp overlay_name.dtbo /boot/firmware/overlays/
```

Edit the boot configuration:

```bash
sudo nano /boot/firmware/config.txt
```

Add:

```text
dtoverlay=overlay_name
```

Do not include the `.dtbo` extension in `config.txt`.

For the updated delayed-work button project:

```bash
sudo cp rpi-button-delay-work.dtbo /boot/firmware/overlays/
```

Add:

```text
dtoverlay=rpi-button-delay-work
```

Reboot:

```bash
sudo reboot
```

After reboot, load the kernel module:

```bash
sudo insmod rpi_button_input_delay_work.ko
```

The boot-time method differs from the runtime method:

| Runtime Loading | Boot-Time Loading |
|---|---|
| Loads a `.dtbo` file directly | Loads an installed overlay by name |
| No copy required | Copies the file to `/boot/firmware/overlays/` |
| No reboot required | Reboot required |
| Temporary | Persistent across reboots |
| Best for development | Best for regular use |

---

## 12. Loading an Installed Overlay by Name at Runtime

A third command form is also possible after the overlay has been copied to the standard overlay directory.

Install the overlay:

```bash
sudo cp overlay_name.dtbo /boot/firmware/overlays/
```

Then load it by name:

```bash
sudo dtoverlay overlay_name
```

For example:

```bash
sudo cp rpi-button-delay-work.dtbo /boot/firmware/overlays/
sudo dtoverlay rpi-button-delay-work
```

The distinction is:

```text
sudo dtoverlay ./overlay_name.dtbo
    -> Load a specific file from the current directory.

sudo dtoverlay overlay_name
    -> Search for an installed overlay by name.
```

For normal development, direct runtime loading from the build directory is usually the fastest workflow.

---

## 13. Verify Device Tree and Driver Binding

After loading an overlay, check kernel messages:

```bash
dmesg | tail -n 50
```

Check platform devices:

```bash
ls /sys/bus/platform/devices/
```

Check I2C devices:

```bash
ls /sys/bus/i2c/devices/
```

Check input devices:

```bash
cat /proc/bus/input/devices
```

Check IIO devices:

```bash
ls /sys/bus/iio/devices/
```

Check hwmon devices:

```bash
ls /sys/class/hwmon/
```

The exact path depends on the project and subsystem.

Refer to the README inside each project directory for the expected device name and test procedure.

---

## 14. Device Tree Matching

A Device Tree platform or I2C device binds to a driver through a matching `compatible` string.

Example Device Tree node:

```dts
compatible = "vendor,device-name";
```

Example driver match table:

```c
static const struct of_device_id device_of_match[] = {
    {
        .compatible = "vendor,device-name",
    },
    {
        /* sentinel */
    }
};
```

Matching flow:

```text
Device Tree compatible string
        |
        v
Driver of_match_table
        |
        v
Linux calls probe()
```

The strings must match exactly.

For the updated delayed-work button driver:

```text
Device Tree:
    compatible = "zale,rpi-button-input-delay-work";

Driver:
    .compatible = "zale,rpi-button-input-delay-work"
```

---

## 15. Common GPIO Property Naming Rule

The GPIO descriptor API derives the Device Tree property name from the connection name.

Driver:

```c
devm_gpiod_get(dev, "button", GPIOD_IN);
```

Expected Device Tree property:

```dts
button-gpios = <...>;
```

Naming relationship:

```text
Connection name:
    "button"

Device Tree property:
    button-gpios
```

The same rule applies to names such as:

```text
red       -> red-gpios
green     -> green-gpios
blue      -> blue-gpios
reset     -> reset-gpios
```

---

## 16. Common Test Tools

### Kernel Messages

```bash
sudo dmesg -w
```

### Input Devices

```bash
sudo evtest
```

### Sysfs

```bash
find /sys -name "*device_name*" 2>/dev/null
```

### Character Devices

```bash
ls -l /dev/
```

### I2C Devices

```bash
ls /sys/bus/i2c/devices/
```

Optional I2C utilities:

```bash
sudo apt install i2c-tools
```

Example:

```bash
sudo i2cdetect -y 1
```

### IIO Devices

```bash
ls /sys/bus/iio/devices/
```

Find IIO device names:

```bash
for d in /sys/bus/iio/devices/iio:device*; do
    echo "$d: $(cat "$d/name" 2>/dev/null)"
done
```

For direct-mode data:

```bash
cat /sys/bus/iio/devices/iio:deviceX/in_voltage0_raw
cat /sys/bus/iio/devices/iio:deviceX/in_voltage0_scale
```

For triggered-buffer projects, inspect:

```text
/sys/bus/iio/devices/iio:deviceX/scan_elements/
/sys/bus/iio/devices/iio:deviceX/buffer/
/sys/bus/iio/devices/iio:deviceX/trigger/current_trigger
/dev/iio:deviceX
```

For threshold-event projects, inspect:

```text
/sys/bus/iio/devices/iio:deviceX/events/
```

and use an IIO event-monitor tool such as:

```bash
sudo iio_event_monitor rpi_ads1115_iio_event
```

### PWM / LED Devices

```bash
ls /sys/class/leds/
```

The PWM RGB project creates:

```text
rpi_rgb_pwm:red
rpi_rgb_pwm:green
rpi_rgb_pwm:blue
```

### Hwmon Devices

```bash
ls /sys/class/hwmon/
```

### OpenBMC-Style D-Bus Demo

Check the system bus:

```bash
systemctl is-active dbus
busctl --system list | head
```

Inspect the Entity Manager-style Configuration service:

```bash
busctl --system tree xyz.openbmc_project.EntityManager.RPi
busctl --system introspect \
    xyz.openbmc_project.EntityManager.RPi \
    /xyz/openbmc_project/inventory/system/board/rpi5_thermal/KY013_Ambient
```

Read a configuration-owned threshold:

```bash
busctl --system get-property \
    xyz.openbmc_project.EntityManager.RPi \
    /xyz/openbmc_project/inventory/system/board/rpi5_thermal/KY013_Ambient \
    xyz.openbmc_project.Configuration.RPiKY013 WarningHigh
```

Inspect the dynamically created Sensor object:

```bash
busctl --system tree xyz.openbmc_project.RPi.KY013Sensor
busctl --system introspect \
    xyz.openbmc_project.RPi.KY013Sensor \
    /xyz/openbmc_project/sensors/temperature/KY013_Ambient
```

Read the published temperature:

```bash
busctl --system get-property \
    xyz.openbmc_project.RPi.KY013Sensor \
    /xyz/openbmc_project/sensors/temperature/KY013_Ambient \
    xyz.openbmc_project.Sensor.Value Value
```

Check all supervised services:

```bash
systemctl status rpi-entity-manager.service --no-pager
systemctl status rpi-ky013-sensor.service --no-pager
systemctl status rpi-thermal-led-policy.service --no-pager
```

Follow configuration and Sensor recreation:

```bash
journalctl -f \
    -u rpi-entity-manager.service \
    -u rpi-ky013-sensor.service
```

---

## 17. Important Safety Notes

### Raspberry Pi GPIO Voltage

Raspberry Pi GPIO uses 3.3 V logic.

Do not directly apply 5 V to a Raspberry Pi GPIO pin.

### Kernel Module Stability

A kernel driver runs in kernel space.

A serious programming error may:

- Freeze the system
- Trigger a kernel warning
- Cause a kernel panic
- Corrupt kernel memory
- Require a reboot

Test new code carefully and keep another terminal available for logs and recovery.

### Driver Removal

Before unloading a driver:

1. Stop user-space programs using the device.
2. Close open device files.
3. Stop tools such as `evtest`.
4. Unload the kernel module.
5. Remove the runtime overlay only after the driver is detached.

---

## 18. Notes and Limitations

These drivers are educational examples.

They intentionally keep the code small and readable so that the main Linux driver concepts remain visible.

Production drivers may additionally require:

- Complete hardware configuration support
- Runtime power management
- System suspend and resume support
- Clock and regulator management
- Device Tree binding schemas
- Multi-device support
- Extensive error recovery
- Concurrency and stress testing
- Security review
- Kernel coding-style validation
- Upstream subsystem review
- Long-term kernel API compatibility

The ADS1115 examples are intended to demonstrate driver architecture and subsystem integration. They are not intended to replace the official in-kernel ADS1115 driver for production use.

The `rpi_openbmc_thermal_demo` is an Entity Manager-style OpenBMC architecture demonstration on Raspberry Pi OS, not a complete OpenBMC distribution. Its Configuration Manager and Sensor Reactor are teaching implementations of the Entity Manager/reactor pattern rather than the official OpenBMC Entity Manager or `dbus-sensors`. Production BMC software would normally require the full OpenBMC service ecosystem, security policy, inventory associations, Object Mapper integration, persistent logging, Redfish/bmcweb integration, broader fault handling, and image-level Yocto integration.

---

## 19. Build Output and Git

Kernel module builds generate many temporary files, including:

```text
*.o
*.ko
*.mod
*.mod.c
*.cmd
Module.symvers
modules.order
.dtbo
```

These generated files should normally not be committed to Git.

A root `.gitignore` is recommended.

Example:

```gitignore
*.o
*.ko
*.mod
*.mod.c
*.mod.o
*.cmd
*.dtbo

Module.symvers
modules.order

.tmp_versions/
.cache.mk
```

---

## 20. Suggested Study Method

For each project:

1. Read the project README.
2. Study the architecture flow diagram.
3. Read the Device Tree overlay first when hardware is involved.
4. Compare the Device Tree `compatible` string with the driver match table.
5. Follow the driver's `probe()` or module initialization flow.
6. Build the project.
7. Load the overlay when required.
8. Load the kernel module.
9. Watch `dmesg`.
10. Test the user-space interface.
11. Unload the module.
12. Remove the runtime overlay when applicable.
13. Modify one behavior and test again.

Useful experiments include:

- Change a module parameter.
- Change a sysfs value.
- Change a debounce interval.
- Change a GPIO pin.
- Change a reported input key.
- Add a new ioctl command.
- Add another sysfs attribute.
- Add a second button or LED.
- Compare custom sysfs, input, IIO direct mode, IIO buffer, IIO events, LED/PWM, and hwmon interfaces.
- Follow the Entity Manager-style path from JSON configuration to Configuration objects, dynamic Sensor objects, and thermal policy.
- Modify a valid JSON threshold and verify that the Configuration Manager and Sensor Reactor update the Sensor without recompilation.
- Add a second JSON Sensor entry and verify dynamic D-Bus Sensor creation.
- Inject reproducible temperatures and verify threshold, hysteresis, fail-safe, and physical LED behavior.

---

## 21. Key Takeaways

- Linux drivers should use the subsystem that best matches the hardware purpose.
- Device Tree describes hardware; the driver implements behavior.
- The Device Tree `compatible` string connects a device node to a driver.
- Out-of-tree modules are built against the currently running kernel headers.
- Runtime overlay loading is useful for rapid driver development.
- Boot-time overlay loading is useful for persistent hardware configuration.
- Direct runtime loading with `sudo dtoverlay ./name.dtbo` does not require copying the file.
- Loading an overlay by name requires it to be available in the standard overlay directory.
- GPIO descriptor APIs handle GPIO ownership, direction, and active polarity.
- Hard IRQ handlers should remain short.
- Workqueues and delayed work move slower processing into process context.
- The Linux input subsystem creates `/dev/input/eventX`.
- The LED subsystem can be combined with the PWM consumer API for standard 0-to-255 brightness control.
- IIO direct mode is appropriate for on-demand ADC reads.
- IIO triggered buffers provide timestamped continuous sample streams through `/dev/iio:deviceX`.
- IIO events provide threshold notifications without requiring a continuous user-space sample stream.
- ADS1115 `ALERT/RDY` can be used either as conversion-ready signaling or comparator-event signaling depending on the project.
- IIO and hwmon provide standardized interfaces for sensor and measurement devices.
- Kernel drivers can be composed with D-Bus services and policy daemons to build higher-level system-management functions.
- Entity Manager-style JSON moves hardware identity, hwmon binding, thresholds, ranges, and hysteresis out of compiled policy code.
- The Configuration Manager publishes configuration as discoverable D-Bus objects rather than directly creating hardware Sensor behavior.
- The Sensor Reactor consumes Configuration objects and dynamically creates or removes OpenBMC-style Sensor objects.
- Valid JSON updates can change thresholds or add Sensor objects without recompiling the project.
- Invalid configuration reloads are rejected while the last known-good configuration remains active.
- Threshold ownership belongs to the configuration/Sensor path; the thermal policy consumes alarm states instead of duplicating numeric threshold logic.
- D-Bus `PropertiesChanged` events support event-driven policy updates instead of continuous user-space polling.
- Hysteresis prevents state chatter near thermal thresholds, while stale/unavailable sensor detection provides a fail-safe fault state.
- Runtime temperature injection enables reproducible end-to-end validation without bypassing the real D-Bus and LED-control path.
- The Entity Manager-style demo is a learning bridge toward full OpenBMC, not a replacement for the official Entity Manager, `dbus-sensors`, Object Mapper, bmcweb, Redfish, or complete OpenBMC image.
- Individual project READMEs contain exact build, installation, and test steps.

---

## 22. License

This repository is intended to use the GNU General Public License version 2.0.

See the root `LICENSE` file for the complete license text.
