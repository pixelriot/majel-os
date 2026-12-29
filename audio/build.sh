#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
for tool in probe record; do
clang --target=aarch64-linux-gnu -Os -Wall -Werror -ffreestanding -fno-stack-protector \
  -ffunction-sections -Wl,--gc-sections -static -nostdlib -fuse-ld="$lld" audio/"$tool".c -o build/audio-"$tool"
done
