#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p private/logs
umask 077
[[ $(adb -d get-state) == recovery && $(adb -d shell getprop ro.product.device | tr -d '\r') == hero2lte* ]] || { echo 'Recovery auf dem S7 Edge erforderlich.'; exit 1; }
file=/tmp/tp-probe-$$
trap 'adb -d shell "rm -f $file" >/dev/null || true' EXIT
{
    adb -d shell 'uname -r; ls -l /dev/graphics/fb0 /dev/fb0 2>/dev/null; cat /sys/class/graphics/fb0/{name,bits_per_pixel,virtual_size,stride} 2>/dev/null; cat /proc/fb; ls /sys/class/backlight; cat /proc/mounts | grep " /tmp " || true'
    adb -d push build/probe "$file"
    adb -d shell "chmod 700 $file && $file"
} 2>&1 | tee private/logs/display.txt
