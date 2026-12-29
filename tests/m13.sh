#!/usr/bin/env bash
# M13-C: start and POWER. Synthetic data and simulated system calls only: no
# device, nothing restarts or switches off.
# The four groups share no output and run at the same time:
#   init     PID 1 (boot/init.c) on the host with a simulated kernel: every end
#            of the service, busy storage, refused power off, late display
#   service  exit codes and crash of the ARM64 service as a real process, and
#            that no signed USB command leads to them (tests/m13_service.py)
#   flow     touch -> service -> exit code on ARM64 under QEMU (tests/m13_flow.py)
#   start    unusable model never leads to OPENAI, PIN while loading, refused or
#            late confirmation (tests/m13_start.py)
# Needs cc, clang, qemu-aarch64-static, magick, build/wpa, build/screen-sysroot.
# Outputs only under build/m13.
set -euo pipefail
cd "$(dirname "$0")/.."
out=build/m13
mkdir -p "$out/init"
cc -O1 -Wall -Werror -ffreestanding -fno-stack-protector -c tests/m13_init.c -o "$out/init/init.o"
cc -O1 -Wall -Wextra -Werror tests/m13_init_calls.c "$out/init/init.o" -o "$out/init/init"
init() {
    for scenario in volume-or-usb restart poweroff crash killed no-service odd-code busy-short busy-long unused \
                    refused-off refused-restart refused-crash late-display no-display small-display rgb565; do
        (cd "$out/init" && timeout 20 ./init "$scenario") || return 1
    done
    echo 'PID 1: wishes once and after the unmount, crash and busy storage lead to recovery, a refusal back to MAJEL PASS'
}
declare -A job
start() { local name=$1; shift; "$@" > "$out/$name.log" 2>&1 & job[$name]=$!; }
start init init
start service python3 tests/m13_service.py
start flow python3 tests/m13_flow.py
start start python3 tests/m13_start.py
failed=0
for name in init service flow start; do
    wait "${job[$name]}" || { failed=1; echo "$name FAIL"; }
    cat "$out/$name.log"
done
((!failed)) || exit 1
args=()
for screen in settings power confirm-restart confirm-off closing busy pin-while-loading offline-while-loading model-damaged profile-damaged refused empty; do
    args+=(-size 1440x2560 -depth 8 "rgba:$out/flow/$screen.rgba")
done
magick -size 1440x2560 -depth 8 "rgba:$out/init/first.rgba" "${args[@]}" -resize 288x -bordercolor '#172128' -border 4 miff:- |
    magick montage - -tile 7x -geometry +0+0 -background '#172128' "$out/screens.png"
rm -f "$out"/flow/*.rgba "$out"/init/*.rgba
echo 'M13 PASS'
