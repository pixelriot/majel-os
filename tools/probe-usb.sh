#!/usr/bin/env bash
# Read only USB gadget metadata. Do not change recovery's ADB transport.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p private/logs
umask 077
[[ $(adb -d get-state) == recovery && $(adb -d shell getprop ro.product.device | tr -d '\r') == hero2lte* ]] || { echo 'Recovery auf dem S7 Edge erforderlich.'; exit 1; }
{
    echo '--- Galaxy / Recovery ---'
    adb -d shell '
        for g in /sys/class/android_usb/android0 /sys/devices/virtual/android_usb/android0; do
            [ -d "$g" ] || continue
            ls -1 "$g"
            for f in enable functions state idVendor idProduct f_acm/instances; do
                if [ -r "$g/$f" ]; then echo "$f=$(cat "$g/$f")"; fi
            done
            for f in "$g"/f_*acm*; do [ ! -d "$f" ] || ls -l "$f"/; done
            break
        done
        ls -l /dev/ttyGS* /sys/class/tty/ttyGS* 2>/dev/null || true
        for f in /init*.rc; do
            grep -E "android_usb/android0/(functions|f_acm)|ttyGS[0-9]" "$f" 2>/dev/null || true
        done
    '
    echo '--- USB / Host ---'
    for d in /sys/bus/usb/devices/*; do
        [[ -r $d/idVendor && $(<"$d/idVendor") == 04e8 ]] || continue
        echo "Samsung ${d##*/} 04e8:$(<"$d/idProduct")"
        for i in "$d":*; do
            [[ -r $i/bInterfaceClass ]] || continue
            driver=none
            if [[ -L $i/driver ]]; then driver=$(basename "$(readlink "$i/driver")"); fi
            echo "Interface $(<"$i/bInterfaceClass")/$(<"$i/bInterfaceSubClass") driver=$driver"
        done
    done
    for t in /dev/ttyACM*; do
        [[ -c $t ]] || continue
        ls -l "$t"
        if [[ -r $t && -w $t ]]; then echo 'Zugriff möglich'; else echo 'Zugriff eingeschränkt'; fi
    done
} 2>&1 | tee private/logs/usb.txt
