#!/usr/bin/env bash
# Build the local speech worker (M09) as a static ARM64 musl binary.
# Native build inside Alpine aarch64 under qemu-user (podman --arch arm64).
# Output: build/stt/majel-stt and build/stt/SHA256SUMS. No device access.
# --host: development copy for the host in build/stt/x86 (not for the device).
set -euo pipefail
cd "$(dirname "$0")/.."
umask 022
WHISPER_VERSION=1.9.6
WHISPER_COMMIT=96ec4d9823e9d0211944172da35f9f29134af990
WHISPER_SHA256=7ab15dc88022d2425ad94dcffd8abbf1b6d7018089b4e48d6b40780738e0b445
ALPINE=docker.io/library/alpine:3.23
out=build/stt
mkdir -p "$out/src"
tarball=$out/src/whisper.cpp-$WHISPER_VERSION.tar.gz
if [[ ! -f $tarball ]]; then
    curl -fsSL -o "$tarball.part" "https://github.com/ggml-org/whisper.cpp/archive/refs/tags/v$WHISPER_VERSION.tar.gz"
    mv "$tarball.part" "$tarball"
fi
echo "$WHISPER_SHA256  $tarball" | sha256sum --quiet -c
if [[ ${1:-} == --host ]]; then
    # Development only: the same worker for the host, for quick accuracy checks
    # (tests/stt_engine.py --x86). Never goes to the device.
    host=$out/x86
    mkdir -p "$host"
    [[ -d $host/whisper.cpp-$WHISPER_VERSION ]] || tar -xzf "$tarball" -C "$host"
    src=$host/whisper.cpp-$WHISPER_VERSION
    if [[ ! -f $host/b/src/libwhisper.a ]]; then
        cmake -S "$src" -B "$host/b" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DGGML_OPENMP=OFF \
            -DWHISPER_BUILD_EXAMPLES=OFF -DWHISPER_BUILD_TESTS=OFF -DWHISPER_BUILD_SERVER=OFF >/dev/null
        cmake --build "$host/b" -j"$(nproc)" >/dev/null
    fi
    cc -O2 -Wall -Werror -I"$src/include" -I"$src/ggml/include" stt/worker.c -o "$host/majel-stt-x86" \
        "$host/b/src/libwhisper.a" "$host/b/ggml/src/libggml.a" "$host/b/ggml/src/libggml-cpu.a" \
        "$host/b/ggml/src/libggml-base.a" -lstdc++ -lm -lpthread
    echo "$host/majel-stt-x86"
    exit 0
fi
# Persistent: the libraries are built once (about 17 minutes under emulation).
# STT_CACHE=<dir> builds from scratch elsewhere, for example to check that two
# clean builds give the same SHA-256.
cache=${STT_CACHE:-$out/arm-build}
mkdir -p "$cache/majel/stt" "$cache/majel/boot"
cp stt/worker.c "$cache/majel/stt/"
cp boot/glyphs.h "$cache/majel/boot/"
cp "$tarball" "$cache/whisper.tar.gz"
podman run --rm --pull=missing --arch arm64 --security-opt=no-new-privileges \
    -e SOURCE_DATE_EPOCH=1766275200 -v "$PWD/$cache:/work:Z" "$ALPINE" sh -eu -c '
    apk add --no-cache build-base cmake >/dev/null
    apk info -v 2>/dev/null | grep -E "^(gcc|musl|musl-dev|g\+\+|libstdc\+\+-dev|binutils|cmake)-[0-9]" | sort > /work/toolchain.txt
    cd /work
    src=/work/whisper.cpp-'"$WHISPER_VERSION"'
    [ -d "$src" ] || tar -xzf whisper.tar.gz
    map="-ffile-prefix-map=$src=whisper.cpp -ffile-prefix-map=/work/majel=majel"
    if [ ! -f b/src/libwhisper.a ]; then
        cmake -S "$src" -B b -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
            -DGGML_NATIVE=OFF -DGGML_CPU_ARM_ARCH=armv8-a -DGGML_OPENMP=OFF -DGGML_CCACHE=OFF \
            -DWHISPER_BUILD_EXAMPLES=OFF -DWHISPER_BUILD_TESTS=OFF -DWHISPER_BUILD_SERVER=OFF \
            -DCMAKE_C_FLAGS="$map" -DCMAKE_CXX_FLAGS="$map" >/dev/null
        cmake --build b -j"$(nproc)" >/dev/null
    fi
    gcc -O2 -Wall -Werror -static -march=armv8-a $map -I"$src/include" -I"$src/ggml/include" \
        majel/stt/worker.c -o majel-stt \
        b/src/libwhisper.a b/ggml/src/libggml.a b/ggml/src/libggml-cpu.a b/ggml/src/libggml-base.a \
        -lstdc++ -lm -lpthread
    strip majel-stt
'
install -m 0755 "$cache/majel-stt" "$out/majel-stt"
cp "$cache/toolchain.txt" "$out/toolchain.txt"
(cd "$out" && sha256sum majel-stt > SHA256SUMS)
cat "$out/SHA256SUMS"
stat -c '%s bytes' "$out/majel-stt"
