# Raspberry Pi OpenBMC-Style Thermal Demo

This project demonstrates an event-driven thermal-management pipeline on a
Raspberry Pi 5 running Raspberry Pi OS. It combines existing custom ADS1115 IIO
and PWM RGB LED drivers with a new KY-013 hwmon consumer, OpenBMC-style D-Bus
sensor objects, a separate LED policy daemon, systemd supervision, and
privileged runtime temperature injection.

The project is intentionally described as **OpenBMC-style**. Raspberry Pi OS
provides systemd, system D-Bus, `sd-bus`, hwmon, IIO, and LED sysfs, but it does
not provide the complete OpenBMC stack such as Entity Manager, Object Mapper,
phosphor-logging, bmcweb, or Redfish integration.

## Architecture

```mermaid
flowchart TD
    A["KY-013 NTC"] --> B["ADS1115 AIN0"]
    B --> C["rpi_ads1115_iio"]
    C --> D["rpi_ky013_hwmon"]
    D --> E["temp1_input"]
    T["thermal_test_ctl"] -->|"Injected temperature"| F["Sensor Service"]
    E -->|"Hardware temperature"| F
    F -->|"Sensor.Value + PropertiesChanged"| G["System D-Bus"]
    G --> H["Thermal Policy Service"]
    H --> I["rpi_rgb_led_pwm"]
    I --> J["RGB LED"]
```

Hardware and injected temperatures share the same path after the Sensor
Service. Injection therefore validates D-Bus publication, threshold handling,
hysteresis, policy subscription, and physical LED control; it does not bypass
the policy daemon.

![workflow](docs/workflow.png)

## Expected repository layout

Place this directory beside the two existing driver projects:

```text
rpi-linux-device-driver/
├── rpi_ads1115_iio/
├── rpi_rgb_led_pwm/
└── rpi_openbmc_thermal_demo/
```

Only `rpi_ads1115_iio` may bind ADS1115 address `0x48`. Do not simultaneously
enable the ADS1115 hwmon, buffer, event, joystick, or combined demo drivers.

## Hardware

ADS1115 connections:

| ADS1115 | Raspberry Pi 5 |
|---|---|
| VDD | 3.3 V |
| GND | GND |
| SDA | GPIO2 / pin 3 |
| SCL | GPIO3 / pin 5 |
| ADDR | GND (`0x48`) |
| AIN0 | KY-013 analog output |

The supplied RGB overlay follows the existing `rpi_rgb_led_pwm` project:
red=GPIO12, green=GPIO13, blue=GPIO18. The overlay assumes a common-cathode
module and one current-limiting resistor per color.

## 1. Install build dependencies

```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config libsystemd-dev \
    device-tree-compiler raspberrypi-kernel-headers dbus
```

Confirm D-Bus before building:

```bash
systemctl is-active dbus
busctl --system list | head
```

## 2. Build and install the kernel components

```bash
cd ~/Documents/rpi-linux-device-driver/rpi_ads1115_iio
make clean && make

cd ../rpi_rgb_led_pwm
make clean && make

cd ../rpi_openbmc_thermal_demo/kernel
make clean && make
```

The new combined overlay creates both the ADS1115 IIO provider and KY-013
hwmon consumer. It replaces the original ADS1115-only overlay.

```bash
cd ..
sudo ./scripts/install_kernel.sh
sudo nano /boot/firmware/config.txt
```

Add exactly these demo overlays:

```ini
dtoverlay=rpi-ky013-ads1115
dtoverlay=rpi-rgb-led-pwm
```

Remove or comment out `dtoverlay=rpi-ads1115-iio` and any other overlay that
creates an I2C device at `0x48`, then reboot:

```bash
sudo reboot
```

## 3. Validate drivers before installing services

```bash
lsmod | grep -E 'rpi_ads1115_iio|rpi_ky013_hwmon|rpi_rgb_led_pwm'
sudo dmesg | grep -Ei 'ads1115|ky013|rgb|hwmon|iio'
sudo i2cdetect -y 1
```

Address `0x48` should appear as `UU`. Find and read the hwmon sensor without
assuming a fixed `hwmonX` number:

```bash
for h in /sys/class/hwmon/hwmon*; do
    if [ "$(cat "$h/name" 2>/dev/null)" = rpi_ky013_hwmon ]; then
        echo "KY-013 path: $h"
        cat "$h/temp1_input"
    fi
done
```

`28625` means `28.625 degrees C`.

Manually verify the RGB LED:

```bash
echo 0   | sudo tee /sys/class/leds/rpi_rgb_pwm:red/brightness
echo 255 | sudo tee /sys/class/leds/rpi_rgb_pwm:green/brightness
echo 0   | sudo tee /sys/class/leds/rpi_rgb_pwm:blue/brightness
```

Do not continue until both the hwmon temperature and LED sysfs tests work.

## 4. Build and install the services

```bash
cd ~/Documents/rpi-linux-device-driver/rpi_openbmc_thermal_demo
chmod +x scripts/*.sh tests/*.sh
sudo ./scripts/install.sh
```

The installer builds three programs, runs the threshold unit test, installs the
D-Bus policy and systemd units, and starts both services.

```bash
systemctl status rpi-ky013-sensor.service --no-pager
systemctl status rpi-thermal-led-policy.service --no-pager
journalctl -b -u rpi-ky013-sensor.service \
    -u rpi-thermal-led-policy.service --no-pager
```

## 5. Inspect the OpenBMC-style D-Bus object

```bash
busctl --system tree xyz.openbmc_project.RPi.KY013Sensor
busctl --system introspect \
    xyz.openbmc_project.RPi.KY013Sensor \
    /xyz/openbmc_project/sensors/temperature/KY013_Ambient
busctl --system get-property \
    xyz.openbmc_project.RPi.KY013Sensor \
    /xyz/openbmc_project/sensors/temperature/KY013_Ambient \
    xyz.openbmc_project.Sensor.Value Value
```

The object publishes:

| Interface | Important members |
|---|---|
| `xyz.openbmc_project.Sensor.Value` | `Value`, `Unit`, `MinValue`, `MaxValue` |
| `xyz.openbmc_project.State.Decorator.Availability` | `Available` |
| `xyz.openbmc_project.Sensor.Threshold.Warning` | `WarningHigh`, `WarningAlarmHigh` |
| `xyz.openbmc_project.Sensor.Threshold.Critical` | `CriticalHigh`, `CriticalAlarmHigh` |
| `xyz.openbmc_project.RPi.Sensor.TestMode` | `SimulationActive`, `InjectedTemperature`, injection methods |

Monitor events while warming the NTC by hand:

```bash
busctl --system monitor xyz.openbmc_project.RPi.KY013Sensor
```

## 6. Inject reproducible test temperatures

Injection requires root and is stored only in RAM. A service restart always
returns to hardware mode.

```bash
sudo thermal_test_ctl status
sudo thermal_test_ctl set 25
sudo thermal_test_ctl set 32
sudo thermal_test_ctl set 40
sudo thermal_test_ctl clear
```

With the default configuration:

| Injected temperature | State | LED |
|---:|---|---|
| `25 C` | Normal | Green |
| `32 C` | Warning | Yellow |
| `40 C` | Critical | Red |
| Sensor unavailable/stale | Fault | Blinking blue |

The same operation can be invoked directly with `busctl`:

```bash
sudo busctl --system call \
  xyz.openbmc_project.RPi.KY013Sensor \
  /xyz/openbmc_project/sensors/temperature/KY013_Ambient \
  xyz.openbmc_project.RPi.Sensor.TestMode InjectTemperature d 40.0
```

Return to hardware mode:

```bash
sudo busctl --system call \
  xyz.openbmc_project.RPi.KY013Sensor \
  /xyz/openbmc_project/sensors/temperature/KY013_Ambient \
  xyz.openbmc_project.RPi.Sensor.TestMode ClearInjection
```

## 7. Automated end-to-end tests

```bash
sudo ./tests/test_led_states.sh
sudo ./tests/test_hysteresis.sh
```

`test_led_states.sh` checks green/yellow/red output. `test_hysteresis.sh`
verifies that the LED does not chatter near the 30 and 38 degree thresholds.
Both scripts use a cleanup trap to restore hardware mode.

Test fail-safe behavior separately:

```bash
sudo systemctl stop rpi-ky013-sensor.service
# The policy enters FAULT and flashes blue.
sudo systemctl start rpi-ky013-sensor.service
# The policy reconnects and resumes hardware temperature control.
```

## Threshold configuration

Edit `/etc/rpi-openbmc-thermal-demo/thermal-policy.conf`:

```ini
[Threshold]
Warm=30.0
Critical=38.0
Hysteresis=2.0
```

Restart both services after changing thresholds:

```bash
sudo systemctl restart rpi-ky013-sensor.service \
    rpi-thermal-led-policy.service
```

## Temperature conversion and calibration limits

The nominal module values are `R25=10 kOhm`, `Beta=3950 K`, a `10 kOhm`
series resistor, and a `3.3 V` supply. The driver computes:

```text
ADS1115 raw -> voltage -> NTC resistance -> lookup/interpolation -> millidegrees C
```

The resistance table is precomputed from the Beta equation because floating
point and `log()` cannot be used in kernel code. This establishes a valid
nominal conversion, but it does not guarantee actual sensor accuracy. Verify
the physical module against a reliable thermometer at approximately room,
cool, and warm temperatures before claiming a measured error specification.
Clone-module component values, NTC tolerance, supply voltage, ADS1115 error,
self-heating, and divider orientation can all affect the result.

## Resume description

> Developed an OpenBMC-style thermal management demo on Raspberry Pi 5,
> integrating a custom ADS1115 IIO provider, KY-013 hwmon consumer, OpenBMC-style
> D-Bus sensor and threshold interfaces, event-driven thermal policy with
> hysteresis and fail-safe handling, PWM RGB status indication, systemd
> supervision, and privileged temperature injection for reproducible
> hardware-in-the-loop validation.

## Files

```text
rpi_openbmc_thermal_demo/
├── kernel/                 KY-013 hwmon consumer and combined DT overlay
├── sensor-service/         D-Bus sensor publisher and injection endpoint
├── thermal-policy/         D-Bus subscriber and RGB LED state machine
├── tools/                  thermal_test_ctl
├── config/                 thresholds, timeout, and LED paths
├── dbus/                   system-bus ownership and method policy
├── systemd/                supervised services
├── scripts/                installation and removal
├── tests/                  unit, LED, and hysteresis tests
├── CMakeLists.txt
└── Makefile
```
