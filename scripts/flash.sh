#!/bin/bash
# usage: scripts/flash.sh [file.uf2]   (default: build/pico_jjy.uf2)
# Reboot to BOOTSEL and load run as two separate picotool processes on purpose.
set -e
uf2=${1:-$(dirname "$0")/../build/pico_jjy.uf2}
[ -f "$uf2" ] || { echo "no such file: $uf2" >&2; exit 1; }
picotool info >/dev/null 2>&1 || picotool reboot -f -u || true
for _ in $(seq 20); do picotool info >/dev/null 2>&1 && break; sleep 0.5; done
picotool load -x "$uf2"
