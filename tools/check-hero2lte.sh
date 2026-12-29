#!/usr/bin/env bash
# Run on the USB host. Only read selected, non-unique device properties.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p private/logs
umask 077
if [[ ${1:-} == --setup ]]; then
    omarchy pkg add android-tools android-udev heimdall pmbootstrap
    sudo udevadm control --reload-rules
    sudo udevadm trigger --action=add --subsystem-match=usb --attr-match=idVendor=04e8
fi
command -v adb >/dev/null || { echo "ADB fehlt. Auf dem Host mit --setup starten."; exit 1; }
echo "Galaxy entsperren und USB-Debugging für diesen Rechner bestätigen."
adb start-server
if ! timeout 60 adb -d wait-for-device; then
    echo "Keine eindeutige USB-Verbindung. Kabel neu stecken und USB-Debugging prüfen."
    adb devices | awk 'NR>1 && NF {print "ADB-Status:",$2}'
    exit 1
fi
getprop() { adb -d shell getprop "$1" | tr -d '\r'; }
model=$(getprop ro.product.model)
device=$(getprop ro.product.device)
if [[ $model != SM-G935F || $device != hero2lte* ]]; then
    echo "Unerwartetes Gerät: $model / $device. Bitte prüfen."
    exit 1
fi
report=$(mktemp private/logs/hero2lte.XXXXXX)
trap 'rm -f "$report"' EXIT
{
    echo "Modell: $model / $device"
    for key in ro.product.cpu.abi ro.board.platform ro.build.version.release ro.build.version.security_patch ro.bootloader ro.boot.verifiedbootstate ro.boot.flash.locked sys.oem_unlock_allowed; do
        value=$(getprop "$key")
        echo "$key=${value:-unbekannt}"
    done
    adb -d shell uname -r
    adb -d shell dumpsys battery | grep -E '^[[:space:]]*(level|temperature|health):' || true
    adb -d shell 'ls -l /dev/block/platform/*/by-name/ 2>/dev/null' | grep -E ' (BOOT|RECOVERY|SYSTEM|USERDATA|EFS) -> ' || true
} > "$report"
mv "$report" private/logs/hero2lte.txt
cat private/logs/hero2lte.txt
echo "Diagnose in private/logs/hero2lte.txt gespeichert."
