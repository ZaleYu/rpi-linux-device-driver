#!/usr/bin/env bash
set -euo pipefail

config=/etc/rpi-openbmc-thermal-demo/entity-manager/rpi5_ky013_thermal_board.json
sensor_service=xyz.openbmc_project.RPi.KY013Sensor
new_object=/xyz/openbmc_project/sensors/temperature/KY013_Test_Channel
backup=$(mktemp)
cp -- "$config" "$backup"

cleanup() {
    cp -- "$backup" "$config"
    rm -f -- "$backup"
    sleep 4
}
trap cleanup EXIT

python3 - "$config" <<'PY'
import json
import sys

path = sys.argv[1]
with open(path, encoding="utf-8") as stream:
    document = json.load(stream)
clone = dict(document["Exposes"][0])
clone["Name"] = "KY013 Test Channel"
clone["Input"] = "temp2_input"
document["Exposes"].append(clone)
with open(path, "w", encoding="utf-8") as stream:
    json.dump(document, stream, indent=2)
    stream.write("\n")
PY

sleep 4
busctl --system introspect "$sensor_service" "$new_object" \
    | grep -q 'xyz.openbmc_project.Sensor.Value'
echo "PASS: JSON addition dynamically created a second Sensor object."
