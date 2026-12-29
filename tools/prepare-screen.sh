#!/usr/bin/env bash
# Build headers and startup objects only. Use the already verified runtime libraries.
set -euo pipefail
cd "$(dirname "$0")/.."
umask 077
mkdir -p build
if [[ -f build/screen-sysroot/usr/include/openssl/ssl.h && -f build/screen-sysroot/usr/lib/Scrt1.o ]]; then exit 0; fi
work=$(mktemp -d build/screen-stage.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
podman run --rm --pull=missing --security-opt=no-new-privileges docker.io/library/alpine:3.23 sh -eu -c '
    mkdir -p /target/etc/apk/keys
    cp -L /usr/share/apk/keys/aarch64/*.rsa.pub /target/etc/apk/keys/
    cp /etc/apk/repositories /target/etc/apk/
    apk --root /target --arch aarch64 --initdb --no-cache --no-scripts add musl-dev openssl-dev >&2
    cd /target
    tar -cf - usr/include usr/lib/Scrt1.o usr/lib/crti.o usr/lib/crtn.o
' > "$work/headers.tar"
mkdir "$work/sysroot"
tar -xf "$work/headers.tar" -C "$work/sysroot"
mv -T "$work/sysroot" build/screen-sysroot
