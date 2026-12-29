#!/usr/bin/env bash
# /sbin/lab-camera: the capture chain of boot/camera_probe2.c for the service.
#   bash boot/build-camera.sh [output] [extra options]
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-build/lab-camera}; shift || true
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
clang --target=aarch64-linux-gnu -O2 -ffunction-sections -Wl,--gc-sections -Wall -Werror -Wno-unused-function -Wno-unused-but-set-global \
    -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" -DLAB_CAMERA "$@" \
    -DNDEBUG -fno-math-errno -Ithird_party/quirc -Iboot -nostdlibinc -isystem build/screen-sysroot/usr/include \
    boot/camera_probe2.c third_party/quirc/{decode,identify,quirc,version_db}.c -o "$out"
