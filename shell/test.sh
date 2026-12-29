#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
./shell/build.sh
node shell/check.js
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
clang --target=aarch64-linux-gnu -Os -Wall -Werror -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" shell/arm.c -o build/shell/check-arm
cd build/shell
qemu-aarch64-static ./check-arm >arm.rgba
cmp arm.rgba home.rgba
echo 'ARM + WASM desktop pixels PASS'
magick -size 1440x2560 -depth 8 rgba:home.rgba rgba:demo-start.rgba rgba:demo-battery.rgba rgba:demo-large.rgba rgba:demo-home.rgba rgba:demo-again.rgba -resize 265x -bordercolor '#172128' -border 6 +append ../../shell/preview.png
