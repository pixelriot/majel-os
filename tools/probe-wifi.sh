#!/usr/bin/env bash
# Host wrapper. The diagnostic runs from stdin, without pushing executables.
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
report=$(mktemp private/logs/wifi.txt.XXXXXX)
trap 'rm -f -- "$report"' EXIT
adb -d shell sh -s < wifi/inspect.sh | tr -d '\r' | tee "$report"
grep -qx '=== End ===' "$report" || { echo 'Diagnose unvollständig.' >&2; exit 1; }
mv -f -- "$report" private/logs/wifi.txt
echo 'Bericht in private/logs/wifi.txt gespeichert.'
