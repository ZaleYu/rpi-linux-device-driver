#!/usr/bin/env bash
set -euo pipefail

service=xyz.openbmc_project.EntityManager.RPi
root=/xyz/openbmc_project/inventory/system/board/rpi5_thermal
interface=xyz.openbmc_project.RPi.Configuration.Manager

busctl --system call "$service" "$root" "$interface" \
    ListConfigurations | grep -q 'KY013 Ambient'
busctl --system introspect "$service" \
    "$root/KY013_Ambient" | grep -q 'WarningHigh'

echo "PASS: Configuration D-Bus object is discoverable."
