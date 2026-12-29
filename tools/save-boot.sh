#!/usr/bin/env bash
# Read only BOOT and RECOVERY from the SM-G935F. Never write to the phone.
set -euo pipefail
cd "$(dirname "$0")/.."
umask 077
fail() { echo "$*" >&2; exit 1; }
read_remote() { adb -d shell "$@" | tr -d '\r'; }
[[ $(adb -d get-state) == recovery ]] || fail "Recovery mit ADB erforderlich. Im Hauptmenü bleiben."
[[ $(read_remote getprop ro.product.device) == hero2lte* ]] || fail "Falsches Gerät."
[[ $(read_remote id -u) == 0 ]] || fail "Recovery-ADB hat keine Root-Rechte. Ausgabe bitte melden."
mkdir -p backups
dir=$(mktemp -d backups/hero2lte-XXXXXXXX)
echo "Ziel: $dir"
for name in BOOT RECOVERY; do
    case "$name" in BOOT) node=sda5 ;; RECOVERY) node=sda6 ;; esac
    path=$(read_remote "readlink -f /dev/block/platform/*/by-name/$name")
    [[ $path == "/dev/block/$node" ]] || fail "Unerwarteter Pfad für $name: $path"
    sectors=$(read_remote cat "/sys/class/block/$node/size")
    [[ $sectors =~ ^[1-9][0-9]{0,5}$ ]] && (( sectors <= 262144 )) || fail "Größe unplausibel: $sectors"
    file="$dir/$name.img"
    adb -d exec-out cat "$path" > "$file.part"
    [[ $(stat -c %s "$file.part") == $(( sectors * 512 )) ]] || fail "$name unvollständig."
    [[ $(head -c 8 "$file.part") == 'ANDROID!' ]] || fail "Unerwarteter Header in $name."
    digest=$(read_remote sha256sum "$path")
    [[ ${digest%% *} == "$(sha256sum "$file.part" | cut -d' ' -f1)" ]] || fail "Prüfsumme für $name nicht bestätigt."
    mv "$file.part" "$file"
    echo "$name gesichert und geprüft ($((sectors / 2)) KiB)"
done
(cd "$dir" && sha256sum BOOT.img RECOVERY.img > SHA256SUMS)
