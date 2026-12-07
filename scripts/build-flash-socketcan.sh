#!/usr/bin/env bash
# Run on Linux/Raspberry Pi with an already configured real can0 interface.
set -euo pipefail
cd "$(dirname "$0")/.."
channel="${1:-can0}"
display="${2:-1}"
key="${3:-provisioning/display-1/device.json}"
cmake -S . -B build-can -G Ninja -DVEGA_CAN=ON
cmake --build build-can --target sharp_lcd
.venv/bin/python tools/vega_flash.py --backend socketcan --channel "$channel" --display "$display" --key "$key" --firmware build-can/sharp_lcd.bin
