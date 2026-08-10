# Raspberry Pi OpenBMC-Style Thermal Demo

This project demonstrates an **Entity Manager-style, configuration-driven
thermal pipeline** on Raspberry Pi 5 and Raspberry Pi OS. A JSON hardware
description is published as D-Bus Configuration objects; a separate Sensor
Reactor consumes those objects and dynamically creates OpenBMC-style Sensor
objects; an independent policy daemon consumes the Sensor alarm properties and
controls a PWM RGB LED.

Raspberry Pi OS does not contain the complete OpenBMC stack. This lab therefore
implements a small compatible teaching model of the Entity Manager/reactor
pattern rather than claiming to run the official Entity Manager, Object Mapper,
`dbus-sensors`, bmcweb, or Redfish.

## Architecture

```mermaid
flowchart TD
    J["Entity Manager-style JSON"] --> CM["Configuration Manager"]
    CM --> CO["Configuration D-Bus objects"]
    CO --> SR["KY-013 Sensor Reactor"]
    H["KY-013 → ADS1115 → IIO → hwmon"] --> SR
    T["thermal_test_ctl"] -->|"Injected value"| SR
    SR --> SO["Sensor.Value + Threshold alarms"]
    SO --> P["Thermal LED policy"]
    P --> L["PWM RGB LED"]
```

Responsibility is deliberately separated:

| Component | Responsibility |
|---|---|
| JSON | Hardware identity, hwmon binding, range, thresholds, hysteresis |
| Configuration Manager | Validate JSON and publish Configuration objects |
| Sensor Reactor | Read hwmon, calculate alarms, create/remove Sensor objects |
| Thermal policy | Consume availability/alarm state and drive the LED |
| systemd | Start in dependency order, supervise, and restart services |

![workflow](docs/workflow.png)

## D-Bus model

Configuration service:

```text
Service:    xyz.openbmc_project.EntityManager.RPi
Root:       /xyz/openbmc_project/inventory/system/board/rpi5_thermal
Interface:  xyz.openbmc_project.Configuration.RPiKY013
```

Default Sensor:

```text
Service:    xyz.openbmc_project.RPi.KY013Sensor
Object:     /xyz/openbmc_project/sensors/temperature/KY013_Ambient
Interfaces:
  xyz.openbmc_project.Sensor.Value
  xyz.openbmc_project.State.Decorator.Availability
  xyz.openbmc_project.Sensor.Threshold.Warning
  xyz.openbmc_project.Sensor.Threshold.Critical
  xyz.openbmc_project.RPi.Sensor.TestMode
```

Changing a valid JSON file causes the Configuration Manager to emit
`ConfigurationsChanged`. The Reactor removes its current dynamic objects,
reads the new configuration list, and creates the requested Sensor objects.
Invalid JSON is rejected and the last known-good configuration remains active.

## Repository layout

```text
rpi_openbmc_thermal_demo/
├── configuration-manager/   JSON → Configuration D-Bus objects
├── entity-manager/
│   ├── configurations/      Board JSON
│   └── schemas/             Documentation/validation schema
├── sensor-reactor/          Configuration → dynamic Sensor objects
├── thermal-policy/          Alarm consumer and RGB LED control
├── tools/                   Runtime temperature injection/status tool
├── kernel/                  KY-013 hwmon consumer and combined DT overlay
├── config/                  Policy-only configuration
├── dbus/                    System bus permissions
├── systemd/                 Three supervised services
├── scripts/                 Install/uninstall helpers
└── tests/                   Unit and hardware-in-the-loop tests
```

Place the directory beside the existing providers:

```text
rpi-linux-device-driver/
├── rpi_ads1115_iio/
├── rpi_rgb_led_pwm/
└── rpi_openbmc_thermal_demo/
```

Only one driver may bind ADS1115 address `0x48`. Disable other ADS1115 demo
overlays while using this project.

## 1. Install dependencies

```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config libsystemd-dev \
    libjson-c-dev device-tree-compiler raspberrypi-kernel-headers dbus python3
```

## 2. Build and install kernel components

```bash
cd ~/Documents/rpi-linux-device-driver/rpi_ads1115_iio
make clean && make

cd ../rpi_rgb_led_pwm
make clean && make

cd ../rpi_openbmc_thermal_demo/kernel
make clean && make

cd ..
sudo ./scripts/install_kernel.sh
```

Add the following to `/boot/firmware/config.txt` and reboot:

```ini
dtoverlay=rpi-ky013-ads1115
dtoverlay=rpi-rgb-led-pwm
```

Do not also enable `dtoverlay=rpi-ads1115-iio` or another overlay creating an
I2C device at `0x48`.

Validate hardware before installing userspace:

```bash
lsmod | grep -E 'rpi_ads1115_iio|rpi_ky013_hwmon|rpi_rgb_led_pwm'
for h in /sys/class/hwmon/hwmon*; do
    if [ "$(cat "$h/name" 2>/dev/null)" = rpi_ky013_hwmon ]; then
        echo "KY-013 path: $h"
        cat "$h/temp1_input"
    fi
done
```

## 3. Build, test, and install userspace

```bash
cd ~/Documents/rpi-linux-device-driver/rpi_openbmc_thermal_demo
chmod +x scripts/*.sh tests/*.sh
make test
sudo ./scripts/install.sh
```

The installer starts services in this order:

```text
rpi-entity-manager.service
        ↓
rpi-ky013-sensor.service
        ↓
rpi-thermal-led-policy.service
```

Inspect them with:

```bash
systemctl status rpi-entity-manager.service --no-pager
systemctl status rpi-ky013-sensor.service --no-pager
systemctl status rpi-thermal-led-policy.service --no-pager
journalctl -b -u rpi-entity-manager.service \
    -u rpi-ky013-sensor.service \
    -u rpi-thermal-led-policy.service --no-pager
```

## 4. Inspect Configuration and Sensor objects

```bash
busctl --system tree xyz.openbmc_project.EntityManager.RPi
busctl --system introspect \
  xyz.openbmc_project.EntityManager.RPi \
  /xyz/openbmc_project/inventory/system/board/rpi5_thermal/KY013_Ambient

busctl --system tree xyz.openbmc_project.RPi.KY013Sensor
busctl --system introspect \
  xyz.openbmc_project.RPi.KY013Sensor \
  /xyz/openbmc_project/sensors/temperature/KY013_Ambient
```

Read the configuration-owned threshold and the resulting alarm:

```bash
busctl --system get-property \
  xyz.openbmc_project.EntityManager.RPi \
  /xyz/openbmc_project/inventory/system/board/rpi5_thermal/KY013_Ambient \
  xyz.openbmc_project.Configuration.RPiKY013 WarningHigh

busctl --system get-property \
  xyz.openbmc_project.RPi.KY013Sensor \
  /xyz/openbmc_project/sensors/temperature/KY013_Ambient \
  xyz.openbmc_project.Sensor.Threshold.Warning WarningAlarmHigh
```

## 5. Reproducible injection and LED behavior

Injection requires root and exists only in RAM. Restarting the Reactor restores
hardware mode.

```bash
sudo thermal_test_ctl status
sudo thermal_test_ctl set 25
sudo thermal_test_ctl set 32
sudo thermal_test_ctl set 40
sudo thermal_test_ctl clear
```

Default behavior:

| Temperature/state | Published alarm | LED |
|---|---|---|
| Below `30 C` | No alarm | Green |
| At/above `30 C` | Warning high | Yellow |
| At/above `38 C` | Critical high | Red |
| Missing/stale Sensor | Unavailable | Blinking blue |

The Reactor applies `2 C` hysteresis from JSON. The policy does not know the
numerical thresholds and cannot disagree with the Sensor's alarm state.

## 6. Dynamic configuration tests

Run the installed-system tests as root:

```bash
sudo ./tests/test_configuration_discovery.sh
sudo ./tests/test_led_states.sh
sudo ./tests/test_hysteresis.sh
sudo ./tests/test_threshold_update.sh
sudo ./tests/test_dynamic_sensor_creation.sh
```

`test_threshold_update.sh` temporarily changes `WarningHigh` to `31.5 C` and
checks the rebuilt Sensor property. `test_dynamic_sensor_creation.sh`
temporarily adds a second JSON entry and verifies that a second D-Bus Sensor
appears without recompiling. Both scripts restore the original JSON with a
trap.

To experiment manually, edit:

```text
/etc/rpi-openbmc-thermal-demo/entity-manager/rpi5_ky013_thermal_board.json
```

Then watch the changes:

```bash
journalctl -f -u rpi-entity-manager.service -u rpi-ky013-sensor.service
busctl --system tree xyz.openbmc_project.RPi.KY013Sensor
```

## Important scope statement

This is an **Entity Manager-style Raspberry Pi OS lab**. It accurately teaches
the following OpenBMC design ideas:

- Hardware configuration is data rather than compiled policy.
- Configuration publishers and hardware reactors have separate roles.
- Sensor consumers use shared D-Bus state rather than direct C++ calls.
- Threshold ownership belongs to the Sensor/configuration path.
- Service loss and stale data lead to a fail-safe action.

It does not claim source compatibility with every official Entity Manager JSON
schema or replace a full OpenBMC image. A future full-OpenBMC project can reuse
the hardware concepts while replacing the teaching Configuration Manager and
Reactor with official Entity Manager, `dbus-sensors`, Object Mapper, bmcweb,
Redfish, Inventory associations, and phosphor-logging.

## Resume description

> Upgraded a Raspberry Pi 5 OpenBMC-style thermal demo from static settings to
> an Entity Manager-style, configuration-driven architecture. Implemented JSON
> hardware configuration publication, dynamic D-Bus Sensor creation, hwmon
> discovery, warning/critical alarms with hysteresis, alarm-driven PWM RGB LED
> policy, fail-safe stale-publisher handling, systemd supervision, and
> reproducible hardware-in-the-loop tests for threshold updates and dynamic
> Sensor addition.
