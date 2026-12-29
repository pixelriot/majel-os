# Recovery toybox. No radio changes, network scans or access to DATA or EFS.
set -u
echo '=== WLAN / Recovery ==='
uname -r
for path in /sys/class/net/wlan* /sys/class/ieee80211/phy* /sys/bus/platform/devices/*wlan*; do
    [ -d "$path" ] || continue
    echo "$path"
    for field in operstate flags; do
        [ ! -r "$path/$field" ] || echo "  $field=$(cat "$path/$field")"
    done
    for driver in "$path/device/driver" "$path/driver"; do
        [ ! -L "$driver" ] || echo "  driver=$(readlink "$driver")"
    done
done
[ -d /sys/class/net/wlan0 ] || echo 'wlan0 fehlt im Recovery'
for path in /sys/class/rfkill/rfkill*; do
    [ -r "$path/type" ] && [ "$(cat "$path/type")" = wlan ] || continue
    for field in name soft hard state; do
        [ ! -r "$path/$field" ] || echo "$path/$field=$(cat "$path/$field")"
    done
done
for path in /sys/bus/pci/devices/*; do
    [ -r "$path/vendor" ] && [ "$(cat "$path/vendor")" = 0x14e4 ] || continue
    echo "Broadcom PCI $path device=$(cat "$path/device") revision=$(cat "$path/revision" 2>/dev/null)"
done
for path in /sys/module/*dhd*/parameters /sys/module/*wifi*/parameters; do
    [ -d "$path" ] || continue
    echo "$path"
    for field in firmware_path nvram_path clm_path dhd_download_fw_on_driverload; do
        [ ! -r "$path/$field" ] || echo "  $field=$(cat "$path/$field")"
    done
done
# Extract only chip identifiers, never full kernel log lines.
echo '=== Chip IDs in WLAN log ==='
dmesg 2>/dev/null | grep -iE 'dhd|wlan|wifi|brcm' | grep -ioE 'bcm43[0-9]{2,3}|chip(id)?[ :=]+(0x)?43[0-9]{2,3}' | sort -u
echo '=== SYSTEM / Firmware ==='
base=''
mounted=0
cleanup() {
    if [ "$mounted" = 1 ]; then
        umount "$base" || { echo "WARN: umount $base fehlgeschlagen" >&2; return 1; }
        mounted=0
    fi
    if [ -n "$base" ]; then rmdir "$base" || return 1; base=''; fi
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
system=$(readlink -f /dev/block/platform/*/by-name/SYSTEM 2>/dev/null)
if [ "$system" != /dev/block/sda14 ] || [ ! -b "$system" ]; then
    echo 'Unerwartete SYSTEM-Partition. Kein Mount.' >&2
    exit 1
fi
# Match by block major:minor even if recovery used an alias.
devno=$(cat /sys/class/block/sda14/dev) || exit 1
case "$devno" in ''|*[!0-9:]*) exit 1;; esac
[ -r /proc/self/mountinfo ] || exit 1
if grep -qE "^[0-9]+ [0-9]+ $devno " /proc/self/mountinfo; then
    root=$(grep -E "^[0-9]+ [0-9]+ $devno / " /proc/self/mountinfo | head -n 1 | cut -d' ' -f5)
    case "$root" in /system|/system_root|/mnt/system) echo "SYSTEM bereits eingebunden $root";;
        *) echo 'Unbekannter SYSTEM-Mount. Abbruch.' >&2; exit 1;; esac
else
    base=$(mktemp -d /tmp/tp-wifi.XXXXXX) || exit 1
    mount -t ext4 -o ro,noload,nosuid,nodev,noexec "$system" "$base" || exit 1
    mounted=1
    root=$base
    echo 'SYSTEM temporär ro,noload'
fi
if [ "${1:-}" = save ]; then
    vendor=$root/system/vendor
    folder=$vendor/etc/wifi
    [ "$(readlink -f "$folder")" = "$folder" ] || exit 1
    echo '=== WLAN startup rules ==='
    for rc in "$vendor"/etc/init/*wifi*.rc "$root"/system/etc/init/*wifi*.rc; do
        [ -f "$rc" ] && [ ! -L "$rc" ] || continue
        case "$(readlink -f "$rc")" in "$root"/*) ;; *) continue;; esac
        echo "${rc#"$root"}"
        grep -iE 'bcmdhd|nvram|macloader|firmware_path|clm_path|/sys/module/dhd' "$rc" || :
    done
    echo '=== Firmware ==='
    for name in bcmdhd_sta.bin_c0_plus_blob bcmdhd_clm.blob nvram.txt_c0_plus nvram.txt_murata_c0_plus; do
        f=$folder/$name
        [ -f "$f" ] && [ ! -L "$f" ] && [ "$(stat -c %s "$f")" -le 1048576 ] || exit 1
        sum=$(sha256sum "$f") || exit 1
        echo "FILE $name ${sum%% *}"
        base64 "$f" || exit 1
        echo
        echo 'END FILE'
    done
    cleanup || exit 1
    trap - EXIT
    echo '=== End ==='
    exit 0
fi
# Camera files for the QR scan: names and sizes only, nothing is read or copied.
if [ "${1:-}" = camera ]; then
    echo '=== Camera firmware ==='
    for dir in "$root/vendor" "$root/system" "$root/system/vendor"; do
        folder=$dir/firmware
        [ -d "$folder" ] && [ ! -L "$dir" ] || continue
        case "$(readlink -f "$folder")" in "$root"/*) ;; *) continue;; esac
        for f in "$folder"/*; do
            case "${f##*/}" in *fimc_is_*|setfile_*|companion_*|*_setfile*) ;; *) continue;; esac
            [ -f "$f" ] && [ ! -L "$f" ] || continue
            echo "${f#"$root"} $(stat -c %s "$f") bytes"
        done
    done
    cleanup || exit 1
    trap - EXIT
    echo '=== End ==='
    exit 0
fi
# Report only paths and sizes. Never read credentials, MACs or calibration data.
for dir in "$root" "$root/system" "$root/vendor" "$root/system/vendor"; do
    [ -d "$dir" ] && [ ! -L "$dir" ] || continue
    for sub in etc/wifi etc/firmware firmware firmware/wlan lib/firmware bin hw bin/hw; do
        folder=$dir/$sub
        [ -d "$folder" ] || continue
        case "$(readlink -f "$folder")" in "$root"/*) ;; *) continue;; esac
        for f in "$folder"/* "$folder"/.clminfo; do
            case "${f##*/}" in
                *bcmdhd*|*4359*|nvram*|*clm*|fw_bcm*|wpa_supplicant|wpa_cli|iw|ip|dhcpcd|udhcpc|*wifi@*|*wifi-service*) ;;
                *) continue;;
            esac
            if [ -L "$f" ]; then echo "${f#"$root"} -> $(readlink "$f")"
            elif [ -f "$f" ]; then echo "${f#"$root"} $(stat -c %s "$f") bytes"
            fi
        done
    done
done
cleanup || exit 1
trap - EXIT
echo '=== End ==='
