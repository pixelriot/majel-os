#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
umask 077
if [[ -f build/api/SHA256SUMS ]]; then (cd build/api && sha256sum --quiet -c SHA256SUMS); exit; fi
work=$(mktemp -d build/api-stage.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
podman run --rm --pull=missing --security-opt=no-new-privileges docker.io/library/alpine:3.23 sh -eu -c '
    mkdir -p /target/etc/apk/keys
    cp -L /usr/share/apk/keys/aarch64/*.rsa.pub /target/etc/apk/keys/
    cp /etc/apk/repositories /target/etc/apk/
    apk --root /target --arch aarch64 --initdb --no-cache --no-scripts add json-c-dev http-parser-dev >&2
    cd /target
    tar -cf - usr/include/json-c usr/include/http_parser.h usr/lib/libjson-c.so.* usr/lib/libhttp_parser.so.*
' > "$work/libs.tar"
mkdir "$work/api"
tar -xf "$work/libs.tar" -C "$work/api"
(cd "$work/api" && find usr -type f -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS)
mv -T "$work/api" build/api
