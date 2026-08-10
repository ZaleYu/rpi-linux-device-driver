#!/usr/bin/env bash
set -euo pipefail

if [[ ${EUID} -ne 0 ]]; then
    echo "Run this uninstaller with sudo." >&2
    exit 1
fi

systemctl disable --now rpi-thermal-led-policy.service 2>/dev/null || true
systemctl disable --now rpi-ky013-sensor.service 2>/dev/null || true
systemctl disable --now rpi-entity-manager.service 2>/dev/null || true

files=(
    /usr/local/bin/ky013_sensor_reactor
    /usr/local/bin/rpi_configuration_manager
    /usr/local/bin/thermal_led_policy
    /usr/local/bin/thermal_test_ctl
    /etc/systemd/system/rpi-ky013-sensor.service
    /etc/systemd/system/rpi-entity-manager.service
    /etc/systemd/system/rpi-thermal-led-policy.service
    /etc/dbus-1/system.d/xyz.openbmc_project.RPi.ThermalDemo.conf
    /etc/rpi-openbmc-thermal-demo/thermal-policy.conf
    /etc/rpi-openbmc-thermal-demo/entity-manager/rpi5_ky013_thermal_board.json
)

for file in "${files[@]}"; do
    rm -f -- "${file}"
done

systemctl daemon-reload
systemctl reload dbus.service
echo "Thermal demo user-space services removed. Kernel modules were not removed."
