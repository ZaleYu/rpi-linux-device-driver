#!/usr/bin/env bash
set -euo pipefail

if [[ ${EUID} -ne 0 ]]; then
    echo "Run this installer with sudo." >&2
    exit 1
fi

project_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build_dir="${project_dir}/build"

cmake -S "${project_dir}" -B "${build_dir}" -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX=/usr/local
cmake --build "${build_dir}" --parallel
ctest --test-dir "${build_dir}" --output-on-failure
cmake --install "${build_dir}"

systemctl daemon-reload
systemctl reload dbus.service
systemctl enable --now rpi-entity-manager.service
systemctl enable --now rpi-ky013-sensor.service
systemctl enable --now rpi-thermal-led-policy.service

echo "Installed and started configuration, sensor reactor, and policy services."
echo "Run: sudo thermal_test_ctl status"
