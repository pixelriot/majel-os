#!/usr/bin/env bash
# Install only the ARM64 BusyBox executable into the private staging directory.
set -euo pipefail
cd "$(dirname "$0")/.."
umask 077
(cd build/wpa && sha256sum --quiet -c SHA256SUMS)
work=$(mktemp -d build/dhcp-stage.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
podman run --rm --pull=missing --security-opt=no-new-privileges docker.io/library/alpine:3.23 sh -eu -c '
    mkdir -p /target/etc/apk/keys
    cp -L /usr/share/apk/keys/aarch64/*.rsa.pub /target/etc/apk/keys/
    cp /etc/apk/repositories /target/etc/apk/
    apk --root /target --arch aarch64 --initdb --no-cache --no-scripts add busybox >&2
    cat /target/bin/busybox
' > "$work/busybox"
chmod 700 "$work/busybox"
qemu-aarch64-static -L build/wpa "$work/busybox" --list > "$work/list"
for app in udhcpc ifconfig sh; do grep -qx "$app" "$work/list"; done
(cd "$work"; sha256sum busybox > SHA256SUMS)
if [[ -d build/dhcp ]]; then
    cmp "$work/SHA256SUMS" build/dhcp/SHA256SUMS
    (cd build/dhcp && sha256sum --quiet -c SHA256SUMS)
else
    mv -T "$work" build/dhcp
fi
echo 'ARM64 udhcpc und ifconfig unter QEMU verfügbar.'
