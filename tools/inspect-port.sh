#!/usr/bin/env bash
# Run from the USB host. Optional recovery reboot, no flashing.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p private/logs
umask 077
prop() { adb -d shell getprop "$1" | tr -d '\r'; }
if [[ ${1:-} == --recovery ]]; then
    [[ $(prop ro.product.model) == SM-G935F && $(prop ro.product.device) == hero2lte* ]] ||
        { echo 'SM-G935F nicht eindeutig erkannt.'; exit 1; }
    for key in ro.build.display.id ro.lineage.version ro.modversion; do
        echo "$key=$(prop "$key")"
    done | tee private/logs/rom.txt
    echo "Neustart ins Recovery. Dort bitte nichts ändern."
    adb -d reboot recovery
fi
if [[ ! -d pmaports/.git ]]; then
    git clone --depth 1 https://gitlab.postmarketos.org/postmarketOS/pmaports.git pmaports ||
        echo "Download fehlgeschlagen. Für einen erneuten Versuch ./tools/inspect-port.sh ohne Argument starten."
fi
if [[ -d pmaports/.git ]]; then
    (
        cd pmaports
        git log -1 --format='%H %cs'
        git ls-files | grep -Ei 'hero2lte|universal8890|exynos8890' ||
            echo "Keine passenden Dateinamen im aktuellen Zweig."
    ) | tee private/logs/port.txt
fi
if [[ ${1:-} == --recovery ]]; then
    if timeout 60 adb -d wait-for-recovery; then
        for key in ro.twrp.version ro.build.display.id ro.product.device; do
            echo "$key=$(prop "$key")"
        done | tee private/logs/recovery.txt
    else
        echo "Recovery über ADB nicht erreichbar. Bitte Titel und Version vom Display ablesen."
    fi
fi
