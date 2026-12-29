#!/usr/bin/env bash
# Lists names and sizes of the camera files on SYSTEM. Read-only mount, nothing copied.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p private/logs
umask 077
prop() { adb -d shell "$@" | tr -d '\r'; }
if [[ $(adb -d get-state) != recovery || $(prop getprop ro.product.device) != hero2lte* ||
      $(prop id -u) != 0 ]]; then
    echo 'Galaxy S7 Edge im Recovery-Hauptmenü mit Root-ADB erforderlich.' >&2
    exit 1
fi
report=$(mktemp private/logs/camera-firmware.txt.XXXXXX)
trap 'rm -f -- "$report"' EXIT
adb -d shell sh -s camera < wifi/inspect.sh | tr -d '\r' | tee "$report"
grep -qx '=== End ===' "$report" || { echo 'Diagnose unvollständig.' >&2; exit 1; }
mv -f -- "$report" private/logs/camera-firmware.txt
echo 'Bericht in private/logs/camera-firmware.txt gespeichert.'
