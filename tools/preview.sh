#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p private/logs
umask 077
[[ $(adb -d get-state) == recovery && $(adb -d shell getprop ro.product.device | tr -d '\r') == hero2lte* ]] || { echo 'Recovery auf dem S7 Edge erforderlich.'; exit 1; }
file=/tmp/tp-preview-$$
trap 'adb -d shell "rm -f $file" >/dev/null || true' EXIT
{
    adb -d shell 'for f in /sys/class/input/event*/device/name; do echo "$f"; cat "$f"; done; cat /sys/class/power_supply/battery/capacity /sys/class/power_supply/battery/temp 2>/dev/null || true'
    adb -d push build/preview "$file"
    adb -d shell "chmod 700 $file"
    echo "20 Sekunden Vorschau. Nur bei VOL+ im Display die Lautstärketasten verwenden. Kein Touch."
    rc=0
    adb -d shell "$file" || rc=$?
    echo "Displaytest: Status $rc"
    case $rc in
        0) echo "Bildwechsel angefordert und ursprünglichen Puffer wieder ausgewählt." ;;
        1) echo "Framebuffer nicht verfügbar." ;;
        2) echo "Unerwartete Bildschirmparameter." ;;
        3) echo "Bildwechsel abgelehnt." ;;
        4) echo "Rückwechsel abgelehnt." ;;
        5) echo "Monotone Uhr nicht verfügbar." ;;
    esac
    adb -d shell 'cat /sys/class/graphics/fb0/pan /sys/class/backlight/panel/brightness 2>/dev/null || true'
    exit "$rc"
} 2>&1 | tee private/logs/preview.txt
