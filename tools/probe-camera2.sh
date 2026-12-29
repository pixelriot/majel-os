#!/usr/bin/env bash
# Second camera probe. Recovery on the S7 Edge, no boot image, nothing stored.
# Default is stage 1 on the front sensor. Stages 4 to 11 load the camera firmware
# from SYSTEM. Rear loads its companion chip first. Stage 11 takes
# pictures, looks for a QR code in RAM and prints only brightness and the result.
#   ./tools/probe-camera2.sh --build
#   WATCH_MS=20000 ./tools/probe-camera2.sh 11 rear    a shorter look
#   ./tools/probe-camera2.sh [stufe] [front|rear]
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p private/logs
umask 077
mkdir -p build
lld=$(command -v ld.lld || true)
if [[ -z $lld ]]; then
    lld=$(find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit 2>/dev/null || true)
fi
if [[ -z $lld ]]; then
    echo 'ld.lld fehlt' >&2
    exit 1
fi
clang --target=aarch64-linux-gnu -O2 -ffunction-sections -Wl,--gc-sections -Wall -Werror \
    -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" \
    -DNDEBUG ${PROBE_FLAGS:-} -DWATCH_MS=${WATCH_MS:-240000} -fno-math-errno -Ithird_party/quirc -Iboot -nostdlibinc -isystem build/screen-sysroot/usr/include \
    boot/camera_probe2.c third_party/quirc/{decode,identify,quirc,version_db}.c -o build/camera-probe2
if [[ ${1:-} == --build ]]; then
    echo "nur gebaut: build/camera-probe2"
    exit 0
fi
stage=${1:-1}
cam=${2:-front}
prop() { adb -d shell "$@" | tr -d '\r'; }
if [[ $(adb -d get-state) != recovery || $(prop getprop ro.product.device) != hero2lte* ||
      $(prop id -u) != 0 ]]; then
    echo 'Galaxy S7 Edge im Recovery-Hauptmenü mit Root-ADB erforderlich.' >&2
    exit 1
fi
if [[ $stage =~ ^([4-9]|1[01])$ && $(prop 'readlink -f /dev/block/platform/*/by-name/SYSTEM') != /dev/block/sda14 ]]; then
    echo 'Unerwartete SYSTEM-Partition. Kein Mount.' >&2
    exit 1
fi
if [[ $stage =~ ^([4-9]|1[01])$ ]] && prop 'cat /proc/mounts' | grep -qE '^[^ ]+ /(data|system) '; then
    echo 'DATA oder SYSTEM ist eingebunden. Im Recovery-Menü aushängen.' >&2
    exit 1
fi
file=/tmp/tp-camera2-$$
report=$(mktemp private/logs/camera2.txt.XXXXXX)
trap 'rm -f -- "$report"; adb -d shell "rm -f $file" >/dev/null || true' EXIT
adb -d push build/camera-probe2 "$file" >/dev/null
set +e
adb -d shell "chmod 700 $file && $file $stage $cam" | sed -u 's/\r$//' | tee "$report"
status=${PIPESTATUS[0]}
set -e
saved=0
if [[ -s $report ]]; then
    mv -f -- "$report" private/logs/camera2.txt
    saved=1
fi
if [[ $saved -eq 0 || $status -ne 0 ]] || ! grep -qx '=== End ===' private/logs/camera2.txt; then
    echo 'Sonde unvollständig. Teilbericht in private/logs/camera2.txt, falls vorhanden.' >&2
    exit 1
fi
echo 'Bericht in private/logs/camera2.txt gespeichert.'
