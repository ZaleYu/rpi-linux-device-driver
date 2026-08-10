#!/usr/bin/env bash
set -euo pipefail

config=/etc/rpi-openbmc-thermal-demo/entity-manager/rpi5_ky013_thermal_board.json
object=/xyz/openbmc_project/sensors/temperature/KY013_Ambient
service=xyz.openbmc_project.RPi.KY013Sensor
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
for threshold in document["Exposes"][0]["Thresholds"]:
    if threshold["Severity"] == 0:
        threshold["Value"] = 31.5
with open(path, "w", encoding="utf-8") as stream:
    json.dump(document, stream, indent=2)
    stream.write("\n")
PY

sleep 4
value=$(busctl --system get-property "$service" "$object" \
    xyz.openbmc_project.Sensor.Threshold.Warning WarningHigh | awk '{print $2}')
[[ $value == 31.5 ]] || { echo "FAIL: expected 31.5, got $value" >&2; exit 1; }
echo "PASS: threshold JSON update rebuilt the Sensor with WarningHigh=31.5."
