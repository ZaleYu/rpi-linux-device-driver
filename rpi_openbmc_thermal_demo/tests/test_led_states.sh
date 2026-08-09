#!/usr/bin/env bash
set -euo pipefail

ctl=${CTL:-thermal_test_ctl}
red=/sys/class/leds/rpi_rgb_pwm:red/brightness
green=/sys/class/leds/rpi_rgb_pwm:green/brightness
blue=/sys/class/leds/rpi_rgb_pwm:blue/brightness

if [[ ${EUID} -ne 0 ]]; then
    echo "Run with sudo so temperature injection is authorized." >&2
    exit 1
fi

for path in "$red" "$green" "$blue"; do
    [[ -r $path ]] || { echo "Missing LED sysfs path: $path" >&2; exit 1; }
done

cleanup() {
    "$ctl" clear >/dev/null 2>&1 || true
}
trap cleanup EXIT

expect_led() {
    local temperature=$1 expected_r=$2 expected_g=$3 expected_b=$4 label=$5
    "$ctl" set "$temperature"
    sleep 2
    local actual_r actual_g actual_b
    actual_r=$(<"$red")
    actual_g=$(<"$green")
    actual_b=$(<"$blue")
    if [[ $actual_r != "$expected_r" || $actual_g != "$expected_g" ||
          $actual_b != "$expected_b" ]]; then
        echo "FAIL $label: expected $expected_r/$expected_g/$expected_b, got $actual_r/$actual_g/$actual_b" >&2
        exit 1
    fi
    echo "PASS $label: $actual_r/$actual_g/$actual_b"
}

expect_led 25 0 255 0 NORMAL
expect_led 32 255 255 0 WARNING
expect_led 40 255 0 0 CRITICAL

echo "All injected-temperature LED tests passed."
