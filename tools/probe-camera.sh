#!/usr/bin/env bash
# Read-only camera probe. Recovery on the S7 Edge, no boot image, no saved frame.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p private/logs
umask 077
mkdir -p build
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
clang --target=aarch64-linux-gnu -Os -ffunction-sections -Wl,--gc-sections -Wall -Werror \
    -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" \
    boot/camera_probe.c -o build/camera-probe
prop() { adb -d shell "$@" | tr -d '\r'; }
if [[ $(adb -d get-state) != recovery || $(prop getprop ro.product.device) != hero2lte* ||
      $(prop id -u) != 0 ]]; then
    echo 'Galaxy S7 Edge im Recovery-Hauptmenü mit Root-ADB erforderlich.' >&2
    exit 1
fi
file=/tmp/tp-camera-$$
report=$(mktemp private/logs/camera.txt.XXXXXX)
trap 'rm -f -- "$report"; adb -d shell "rm -f $file" >/dev/null || true' EXIT
adb -d push build/camera-probe "$file" >/dev/null
set +e
adb -d shell "chmod 700 $file && $file" | tr -d '\r' | tee "$report"
status=${PIPESTATUS[0]}
set -e
saved=0
if [[ -s $report ]]; then
    mv -f -- "$report" private/logs/camera.txt
    saved=1
fi
if [[ $saved -eq 0 || $status -ne 0 ]] || ! grep -qx '=== End ===' private/logs/camera.txt; then
    echo 'Sonde unvollständig. Teilbericht in private/logs/camera.txt.' >&2
    exit 1
fi
echo 'Bericht in private/logs/camera.txt gespeichert.'
