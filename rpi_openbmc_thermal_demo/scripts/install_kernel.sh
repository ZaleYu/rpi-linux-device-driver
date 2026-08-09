#!/usr/bin/env bash
set -euo pipefail

if [[ ${EUID} -ne 0 ]]; then
    echo "Run this installer with sudo." >&2
    exit 1
fi

project_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
repo_dir=$(cd "${project_dir}/.." && pwd)
kernel_release=$(uname -r)
module_dir="/lib/modules/${kernel_release}/extra"
overlay_dir=/boot/firmware/overlays

required=(
    "${repo_dir}/rpi_ads1115_iio/rpi_ads1115_iio.ko"
    "${project_dir}/kernel/rpi_ky013_hwmon.ko"
    "${repo_dir}/rpi_rgb_led_pwm/rpi_rgb_led_pwm.ko"
    "${project_dir}/kernel/rpi-ky013-ads1115.dtbo"
    "${repo_dir}/rpi_rgb_led_pwm/rpi-rgb-led-pwm.dtbo"
)

for file in "${required[@]}"; do
    if [[ ! -f $file ]]; then
        echo "Missing build output: $file" >&2
        echo "Build rpi_ads1115_iio, rpi_rgb_led_pwm, and this project's kernel directory first." >&2
        exit 1
    fi
done

install -d -m 0755 "${module_dir}"
install -m 0644 "${required[0]}" "${module_dir}/"
install -m 0644 "${required[1]}" "${module_dir}/"
install -m 0644 "${required[2]}" "${module_dir}/"
install -m 0644 "${required[3]}" "${overlay_dir}/"
install -m 0644 "${required[4]}" "${overlay_dir}/"
depmod -a

echo "Kernel modules and overlays installed."
echo "Add these lines to /boot/firmware/config.txt, then reboot:"
echo "dtoverlay=rpi-ky013-ads1115"
echo "dtoverlay=rpi-rgb-led-pwm"
echo "Do not also enable dtoverlay=rpi-ads1115-iio."
