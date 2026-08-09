#!/usr/bin/env bash
set -euo pipefail

if [[ ${EUID} -ne 0 ]]; then
    echo "Run this uninstaller with sudo." >&2
    exit 1
fi

systemctl disable --now rpi-thermal-led-policy.service 2>/dev/null || true
systemctl disable --now rpi-ky013-sensor.service 2>/dev/null || true

files=(
    /usr/local/bin/ky013_sensor_service
    /usr/local/bin/thermal_led_policy
    /usr/local/bin/thermal_test_ctl
    /etc/systemd/system/rpi-ky013-sensor.service
    /etc/systemd/system/rpi-thermal-led-policy.service
    /etc/dbus-1/system.d/xyz.openbmc_project.RPi.KY013Sensor.conf
    /etc/rpi-openbmc-thermal-demo/thermal-policy.conf
)

for file in "${files[@]}"; do
    rm -f -- "${file}"
done

systemctl daemon-reload
systemctl reload dbus.service
echo "Thermal demo user-space services removed. Kernel modules were not removed."
