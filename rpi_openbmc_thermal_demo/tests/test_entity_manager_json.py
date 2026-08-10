#!/usr/bin/env python3
import json
import sys


def fail(message: str) -> None:
    raise SystemExit(f"FAIL: {message}")


if len(sys.argv) != 2:
    fail("usage: test_entity_manager_json.py CONFIG.json")

with open(sys.argv[1], encoding="utf-8") as stream:
    document = json.load(stream)

if document.get("Probe") != "TRUE":
    fail("the Raspberry Pi OS lab must use Probe=TRUE")

sensors = [item for item in document.get("Exposes", [])
           if item.get("Type") == "RPiKY013"]
if not sensors:
    fail("no RPiKY013 sensor is exposed")

names = set()
for sensor in sensors:
    name = sensor.get("Name")
    if not isinstance(name, str) or not name:
        fail("every sensor requires a non-empty Name")
    if name in names:
        fail(f"duplicate Name: {name}")
    names.add(name)
    if not sensor.get("HwmonName") or not sensor.get("Input"):
        fail(f"{name}: HwmonName and Input are required")
    thresholds = sensor.get("Thresholds", [])
    values = {entry.get("Severity"): entry.get("Value")
              for entry in thresholds}
    if 0 not in values or 1 not in values:
        fail(f"{name}: warning severity 0 and critical severity 1 are required")
    if not values[0] < values[1]:
        fail(f"{name}: warning threshold must be below critical")
    if sensor.get("Hysteresis", 0) < 0:
        fail(f"{name}: Hysteresis must not be negative")

print(f"Entity Manager JSON test passed ({len(sensors)} sensor(s))")
