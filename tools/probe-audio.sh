#!/usr/bin/env bash
# No PCM streams, no mixer writes, no flashing.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p private/logs
umask 077
[[ $(adb -d get-state) == recovery && $(adb -d shell getprop ro.product.device | tr -d '\r') == hero2lte* && $(adb -d shell id -u | tr -d '\r') == 0 ]] || {
    echo 'Bitte das Galaxy S7 Edge im Recovery-Hauptmenü mit Root-ADB anschließen.'
    exit 1
}
[ -x build/audio-probe ] || bash audio/build.sh
file=/tmp/tp-audio-$$
trap 'adb -d shell "rm -f $file" >/dev/null || true' EXIT
adb -d push build/audio-probe "$file"
adb -d shell sh -s -- "$file" < audio/inspect.sh > private/logs/audio.txt 2>&1 || {
    tail -10 private/logs/audio.txt
    exit 1
}
grep -E '^(===| *[0-9]+ +\[|[0-9]+-[0-9]+:|Card |Controls:|Probe status|SYSTEM |WARN:|/dev/snd/control.*errno=|list errno=|--- .*mixer.*xml)' private/logs/audio.txt | head -40 || true
grep -q '^=== End ===' private/logs/audio.txt || { echo 'Diagnose unvollständig.'; exit 1; }
echo 'Bericht in private/logs/audio.txt gespeichert.'
