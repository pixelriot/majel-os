#!/usr/bin/env bash
# M14: dialogue and logbook. Synthetic data only, no device, no network, no key.
set -euo pipefail
cd "$(dirname "$0")/.."
out=build/m14
rm -rf "$out/run"; mkdir -p "$out/inc" "$out/run"
printf '%s' "$(python3 -c "print(','.join(['0']*32))")" > "$out/inc/lab-key.inc"
cc -g -Wall -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -DLAB_TEST -I"$out/inc" -Iboot tests/m14_logbook.c -lcrypto -o "$out/logbook"
(cd "$out/run" && ASAN_OPTIONS=detect_leaks=0 ../logbook)
python3 tests/m14_api.py
python3 - <<'PY'
import sys
sys.path.insert(0,'tests')
import m11_flow
m11_flow.main(['logbook'],m11_flow.ROOT/'build/m14/flow',(),'M14 logbook from touch to display')
PY
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
clang --target=aarch64-linux-gnu -Os -Wall -Werror -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/m14_screens.c -o "$out/screens-test"
qemu-aarch64-static "$out/screens-test" > "$out/screens.rgba"
magick -size 1440x10240 -depth 8 rgba:"$out/screens.rgba" -crop 1440x2560 +repage -resize 480x +append "$out/screens.png"
rm "$out/screens.rgba"
echo 'M14 PASS'
