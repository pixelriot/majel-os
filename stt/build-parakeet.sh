#!/usr/bin/env bash
# M09b: comparison worker for Parakeet TDT 0.6B v3 (stt/parakeet.c) with
# transcribe.cpp, as a static ARM64 musl binary. Native build inside Alpine
# aarch64 under qemu-user (podman --arch arm64), like stt/build.sh.
# Test only: never installed, not in stt/manifest.h.
# Output: build/stt/parakeet/majel-parakeet and SHA256SUMS.
# --host: development copy for the host (build/stt/parakeet/majel-parakeet-x86).
set -euo pipefail
cd "$(dirname "$0")/.."
umask 022
TRANSCRIBE_VERSION=0.6.0
TRANSCRIBE_COMMIT=fcdf11ce393741db1bf7a84c9d3b6d74c6684866
TRANSCRIBE_SHA256=2549f11a50447b95db742844b0c1f7c9eb4a9fa9408aa23ff800e34aa7a1a8a2
ALPINE=docker.io/library/alpine:3.23
out=build/stt/parakeet
mkdir -p "$out" build/stt/tsrc
tarball=build/stt/tsrc/transcribe.cpp-$TRANSCRIBE_VERSION.tar.gz
if [[ ! -f $tarball ]]; then
    curl -fsSL -o "$tarball.part" "https://github.com/handy-computer/transcribe.cpp/archive/$TRANSCRIBE_COMMIT.tar.gz"
    mv "$tarball.part" "$tarball"
fi
echo "$TRANSCRIBE_SHA256  $tarball" | sha256sum --quiet -c
opts=(-DCMAKE_BUILD_TYPE=Release -DTRANSCRIBE_BUILD_TESTS=OFF -DTRANSCRIBE_BUILD_EXAMPLES=OFF
      -DTRANSCRIBE_INSTALL=OFF -DTRANSCRIBE_USE_OPENMP=OFF -DTRANSCRIBE_BUILD_SHARED=OFF)
libs=(src/libtranscribe.a ggml/src/libggml.a ggml/src/libggml-cpu.a ggml/src/libggml-base.a)
if [[ ${1:-} == --host ]]; then
    host=build/stt/tsrc/host
    mkdir -p "$host"
    [[ -d $host/src ]] || { tar -xzf "$tarball" -C "$host"; mv "$host/transcribe.cpp-$TRANSCRIBE_COMMIT" "$host/src"; }
    if [[ ! -f $host/b/src/libtranscribe.a ]]; then
        cmake -S "$host/src" -B "$host/b" "${opts[@]}" >/dev/null
        cmake --build "$host/b" -j"$(nproc)" >/dev/null
    fi
    cc -O2 -Wall -Werror -I"$host/src/include" stt/parakeet.c -o "$out/majel-parakeet-x86" \
        "${libs[@]/#/$host/b/}" -lstdc++ -lm -lpthread
    echo "$out/majel-parakeet-x86"
    exit 0
fi
cache=${STT_CACHE:-build/stt/tsrc/arm-build}   # libraries: long under emulation
mkdir -p "$cache/majel/stt" "$cache/majel/boot"
cp stt/parakeet.c stt/text.h "$cache/majel/stt/"
cp boot/glyphs.h "$cache/majel/boot/"
cp "$tarball" "$cache/transcribe.tar.gz"
podman run --rm --pull=missing --arch arm64 --security-opt=no-new-privileges \
    -e SOURCE_DATE_EPOCH=1766275200 -v "$PWD/$cache:/work:Z" "$ALPINE" sh -eu -c '
    apk add --no-cache build-base cmake linux-headers >/dev/null
    apk info -v 2>/dev/null | grep -E "^(gcc|musl|musl-dev|g\+\+|libstdc\+\+-dev|binutils|cmake)-[0-9]" | sort > /work/toolchain.txt
    cd /work
    src=/work/src
    [ -d "$src" ] || { tar -xzf transcribe.tar.gz; mv transcribe.cpp-'"$TRANSCRIBE_COMMIT"' src; }
    map="-ffile-prefix-map=$src=transcribe.cpp -ffile-prefix-map=/work/majel=majel"
    if [ ! -f b/src/libtranscribe.a ]; then
        cmake -S "$src" -B b '"${opts[*]}"' -DGGML_NATIVE=OFF -DGGML_CPU_ARM_ARCH=armv8-a -DGGML_CCACHE=OFF \
            -DCMAKE_C_FLAGS="$map" -DCMAKE_CXX_FLAGS="$map" >/dev/null
        cmake --build b -j"$(nproc)" >/dev/null
    fi
    gcc -O2 -Wall -Werror -static -march=armv8-a $map -I"$src/include" majel/stt/parakeet.c -o majel-parakeet \
        '"${libs[*]/#/b/}"' -lstdc++ -lm -lpthread
    strip majel-parakeet
'
install -m 0755 "$cache/majel-parakeet" "$out/majel-parakeet"
cp "$cache/toolchain.txt" "$out/toolchain.txt"
(cd "$out" && sha256sum majel-parakeet > SHA256SUMS)
cat "$out/SHA256SUMS"
stat -c '%s bytes' "$out/majel-parakeet"
