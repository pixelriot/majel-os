#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=build/screen-sysroot
lib=$root/usr/lib
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
name=screen
sources=(wifi/screen.c boot/screen_render.c)
if [[ ${1:-} == --internet ]]; then name=internet; sources=(wifi/internet.c); fi
opts=()
extra=()
if [[ ${1:-} == --api || ${1:-} == --api-test || ${1:-} == --api-app ]]; then
    (cd build/api && sha256sum --quiet -c SHA256SUMS)
    name=api-client; sources=(wifi/internet.c)
    if [[ $1 == --api-test ]]; then name=api-test; sources=(tests/api.c); fi
    # M19-A: the same client that can also ask for a program. Belongs to --lab-app.
    if [[ $1 == --api-app ]]; then name=api-app-client; opts+=(-DGALAXY_APP); fi
    opts+=(-DGALAXY_HTTPS -DGALAXY_API -Ibuild/api/usr/include)
    extra=(build/api/usr/lib/libjson-c.so.5 build/api/usr/lib/libhttp_parser.so.2.9)
fi
if [[ ${1:-} == --lab ]]; then name=lab; sources=(boot/lab.c boot/lab_display.c); opts+=(-Ibuild); fi
if [[ ${1:-} == --lab-app ]]; then name=lab-app; sources=(boot/lab.c boot/lab_display.c boot/surface.c); opts+=(-Ibuild -DLAB_APP); fi
if [[ ${1:-} == --https ]]; then name=https; sources=(wifi/internet.c); opts+=(-DGALAXY_HTTPS); fi
if [[ ${1:-} == --lab-test ]]; then name=lab-test; sources=(boot/lab.c); opts+=(-I"$2" -DLAB_TEST -DLAB_QEMU); fi
if [[ ${1:-} == --fixture ]]; then name=screen-fixture; opts+=(-DSCREEN_FIXTURE); fi
(cd build/wpa && sha256sum --quiet -c SHA256SUMS)
clang --target=aarch64-linux-musl --sysroot="$root" -Os -Wall -Werror -fPIE -pie -ffunction-sections -fdata-sections -Wl,--gc-sections,-z,now,-z,relro \
    -nostdlib -fuse-ld="$lld" -Wl,--dynamic-linker=/lib/ld-musl-aarch64.so.1 "${opts[@]}" \
    "$lib/Scrt1.o" "$lib/crti.o" "${sources[@]}" "${extra[@]}" build/wpa/lib/{libssl.so.3,libcrypto.so.3,libc.musl-aarch64.so.1} "$lib/crtn.o" -o "build/$name"
