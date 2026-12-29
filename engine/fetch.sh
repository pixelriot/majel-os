#!/usr/bin/env bash
# Once, with network: Lua 5.4.8, and headers, musl and libgcc for aarch64 from Alpine 3.23.
# Nothing from the project is sent. build.sh needs no network afterwards.
set -euo pipefail
cd "$(dirname "$0")/.."
S=build/m18/sysroot; mkdir -p build/m18 build/apps-lab/src
lua=build/apps-lab/src/lua-5.4.8.tar.gz
[ -e "$lua" ] || curl -sSf --max-time 60 -o "$lua" https://www.lua.org/ftp/lua-5.4.8.tar.gz
echo "4f18ddae154e793e46eeab727c59ef1c0c0c2b744e7b94219710d76f530629ae  $lua" | sha256sum --quiet -c -
if [ ! -d "$S" ]; then
    work=$(mktemp -d build/m18/fetch.XXXXXXXX); trap 'rm -rf -- "$work"' EXIT
    podman run --rm --pull=never --security-opt=no-new-privileges docker.io/library/alpine:3.23 sh -eu -c '
        mkdir -p /target/etc/apk/keys
        cp -L /usr/share/apk/keys/aarch64/*.rsa.pub /target/etc/apk/keys/
        cp /etc/apk/repositories /target/etc/apk/
        apk --root /target --arch aarch64 --initdb --no-cache --no-scripts add musl-dev gcc >&2
        cd /target
        mkdir out; cp -r usr/include out/include
        cp usr/lib/libc.a usr/lib/crt1.o usr/lib/crti.o usr/lib/crtn.o out/
        cp usr/lib/gcc/aarch64-alpine-linux-musl/*/libgcc.a usr/lib/gcc/aarch64-alpine-linux-musl/*/crtbeginT.o usr/lib/gcc/aarch64-alpine-linux-musl/*/crtend.o out/
        apk --root /target info -v 2>/dev/null | grep -E "^(musl|musl-dev|gcc|linux-headers)-[0-9]" | sort > out/packages.txt
        tar -C out -cf - .' > "$work/sysroot.tar"
    mkdir "$work/s"; tar -xf "$work/sysroot.tar" -C "$work/s"
    mv -T "$work/s" "$S"
fi
[ -e engine/toolchain.sha256 ] || (cd "$S" && sha256sum libc.a libgcc.a crt1.o crti.o crtn.o crtbeginT.o crtend.o packages.txt) > engine/toolchain.sha256
(cd "$S" && sha256sum --quiet -c ../../../engine/toolchain.sha256)
cat "$S/packages.txt"
