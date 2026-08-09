#!/usr/bin/env bash
set -euo pipefail

ctl=${CTL:-thermal_test_ctl}
red=/sys/class/leds/rpi_rgb_pwm:red/brightness
green=/sys/class/leds/rpi_rgb_pwm:green/brightness

if [[ ${EUID} -ne 0 ]]; then
    echo "Run with sudo." >&2
    exit 1
fi
trap '"$ctl" clear >/dev/null 2>&1 || true' EXIT

check_rg() {
    local r=$1 g=$2 label=$3
    sleep 2
    [[ $(<"$red") == "$r" && $(<"$green") == "$g" ]] || {
        echo "FAIL: $label" >&2
        exit 1
    }
    echo "PASS: $label"
}

"$ctl" set 32
check_rg 255 255 "entered WARNING"
"$ctl" set 29
check_rg 255 255 "remained WARNING inside 2 C hysteresis"
"$ctl" set 27.9
check_rg 0 255 "returned to NORMAL below 28 C"
"$ctl" set 40
check_rg 255 0 "entered CRITICAL"
"$ctl" set 37
check_rg 255 0 "remained CRITICAL inside hysteresis"
"$ctl" set 35.9
check_rg 255 255 "returned to WARNING below 36 C"

echo "Hysteresis tests passed."
