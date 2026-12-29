#!/usr/bin/env bash
# Third local engine: tinyasr as a static ARM64 musl binary, and its model.
# Sources come from one fixed commit, every file is checked against
# stt/tinyasr/upstream.sha256. The library is cross-built in a fixed Rust image
# without network, the worker linked in Alpine aarch64 under qemu-user.
# Output: build/stt/tinyasr/{majel-tinyasr,fr-de.tzf} and SHA256SUMS.
# --host: development copy for the host (majel-tinyasr-x86).
set -euo pipefail
cd "$(dirname "$0")/.."
umask 022
COMMIT=c2e03f26442ab2e4b9e14c3919a85eede2f86d84
RUST=docker.io/library/rust@sha256:70509d3a25850783bcb068ad253beecda2c08c9f9cedfcb7a7afa584d70d96e0
ALPINE=docker.io/library/alpine:3.23
out=$PWD/build/stt/tinyasr
up=$out/upstream
mkdir -p "$up"
while read -r _ name; do
    [[ -f $up/$name ]] && continue
    mkdir -p "$(dirname "$up/$name")"
    curl -fsSL "https://raw.githubusercontent.com/dkaraush/tinyasr/$COMMIT/$name" -o "$up/$name.part"
    mv "$up/$name.part" "$up/$name"
done < stt/tinyasr/upstream.sha256
(cd "$up" && sha256sum --quiet -c "$OLDPWD/stt/tinyasr/upstream.sha256")
for f in fr-de.tzf silero_vad.onnx; do gunzip -kfn "$up/models/$f.gz"; done
arch=arm64 target=aarch64-unknown-linux-musl name=majel-tinyasr march=-march=armv8-a
if [[ ${1:-} == --host ]]; then arch=amd64 target=x86_64-unknown-linux-musl name=majel-tinyasr-x86 march=; fi
podman build -q --arch amd64 -t majel-rust - >/dev/null <<DOCKER
FROM $RUST
RUN rustup target add aarch64-unknown-linux-musl
DOCKER
work=$out/work-$arch
rm -rf "$work"
mkdir -p "$work/majel/stt" "$work/majel/boot"
cp -r stt/tinyasr "$work/crate"
cp stt/tinyasr.c stt/text.h "$work/majel/stt/"
cp boot/glyphs.h "$work/majel/boot/"
podman run --rm --arch amd64 --network none --security-opt=no-new-privileges --security-opt label=disable \
    -v "$up:/upstream:ro" -v "$work:/work" -w /work/crate majel-rust \
    cargo build --release --quiet --offline --target "$target" --target-dir /work/t
cp "$work/t/$target/release/libmajel_tinyasr.a" "$work/"
podman run --rm --pull=missing --arch "$arch" --security-opt=no-new-privileges --security-opt label=disable \
    -v "$work:/work" "$ALPINE" sh -eu -c '
    apk add --no-cache gcc musl-dev >/dev/null
    apk info -v 2>/dev/null | grep -E "^(gcc|musl|musl-dev|binutils)-[0-9]" | sort > /work/toolchain.txt
    cd /work
    gcc -O2 -Wall -Werror -static '"$march"' -ffile-prefix-map=/work/majel=majel majel/stt/tinyasr.c libmajel_tinyasr.a -o worker -lgcc_eh -lm -lpthread
    strip worker'
install -m 0755 "$work/worker" "$out/$name"
install -m 0644 "$up/models/fr-de.tzf" "$out/fr-de.tzf"
if [[ $arch == arm64 ]]; then
    cp "$work/toolchain.txt" "$out/"
    (cd "$out" && sha256sum majel-tinyasr fr-de.tzf | tee SHA256SUMS)
fi
stat -c '%s bytes %n' "$out/$name"
