#!/usr/bin/env bash
# Build the ARM64 client bundle without installing host packages or touching the Galaxy.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p private/logs
umask 077
mkdir -p build
work=$(mktemp -d build/wpa-stage.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
echo 'Alpine Linux / ARM64 – WLAN-Client und Bibliotheken laden ...'
podman run --rm --pull=missing --security-opt=no-new-privileges docker.io/library/alpine:3.23 sh -eu -c '
    mkdir -p /target/etc/apk/keys
    # /etc/apk/keys follows the container CPU. Copy real ARM64 keys, not symlinks.
    cp -L /usr/share/apk/keys/aarch64/*.rsa.pub /target/etc/apk/keys/
    cp /etc/apk/repositories /target/etc/apk/
    apk --root /target --arch aarch64 --initdb --no-cache --no-scripts add wpa_supplicant >&2
    cd /target
    set -- lib usr
    if [ -d sbin ]; then set -- "$@" sbin; fi
    tar -cf - "$@"
' > "$work/files.tar"
python3 wifi/bundle.py "$work/files.tar" "$work/client" | tee "$work/report"
mv "$work/report" private/logs/wpa-client.txt
python3 - "$work/client" <<'PY'
from pathlib import Path
import sys
src=Path(sys.argv[1])
dest=Path('build/wpa')
if dest.exists():
    if (dest/'SHA256SUMS').read_bytes()!=(src/'SHA256SUMS').read_bytes():
        raise SystemExit('Abweichender Client in build/wpa. Vorhandene Dateien bleiben erhalten.')
    import subprocess
    subprocess.run(['sha256sum','-c','--quiet','SHA256SUMS'],cwd=dest,check=True)
else:
    src.rename(dest)
PY
echo 'ARM64-Client geprüft. Bericht in private/logs/wpa-client.txt. Kein Flash und keine Verbindung.'
