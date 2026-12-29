#!/usr/bin/env bash
# Builds the ARM64 runtime for generated programs, build/m18/engine. No network.
# Run engine/fetch.sh once before. boot/build.py pins the checksum of the result.
set -euo pipefail
cd "$(dirname "$0")/.."
B=build/m18; S=$B/sysroot; lua=build/apps-lab/src/lua-5.4.8.tar.gz
[[ -d $S && -e $lua ]] || { echo "Toolchain or Lua missing. Once with network: bash engine/fetch.sh" >&2; exit 1; }
(cd "$S" && sha256sum --quiet -c ../../../engine/toolchain.sha256)
echo "4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae  $lua" | sha256sum --quiet -c -
work=$(mktemp -d "$B/engine-stage.XXXXXXXX"); trap 'rm -rf -- "$work"' EXIT
tar xzf "$lua" -C "$work" --strip-components=1; L=$work/src
# The same font as the rest of the display.
sed -n '/^static const unsigned char font/,/^};/p' boot/console.h | sed '1d;$d' > "$work/font.inc"
grep -q "\['A'\]" "$work/font.inc"
core=$(ls "$L"/*.c | grep -vE '/(lua|luac|linit|liolib|loslib|loadlib|ldblib|lcorolib)\.c$' | sort)
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
clang --target=aarch64-linux-musl -march=armv8-a -static -nostdlib -nostdlibinc -isystem "$S/include" \
    -fstack-protector-strong -ffunction-sections -fdata-sections -fuse-ld="$lld" -Wl,--gc-sections,-z,noexecstack,-z,relro,-s,--build-id=none \
    "$S/crt1.o" "$S/crti.o" "$S/crtbeginT.o" -O2 -Wall -ffp-contract=off -DLUA_USE_POSIX "-I$L" "-I$work" engine/engine.c $core \
    -Wl,--start-group "$S/libc.a" "$S/libgcc.a" -Wl,--end-group "$S/crtend.o" "$S/crtn.o" -o "$work/engine"
mv "$work/engine" "$B/engine"
(cd "$B" && sha256sum engine | tee engine.sha256)
