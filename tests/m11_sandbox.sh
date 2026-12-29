#!/usr/bin/env bash
# M11: both workers in the production sandbox (boot/lab_stt_spawn.h).
#   (default)  limits and isolation of both boxes on this kernel, x86-64, as
#              root of a user namespace (podman unshare). Only here address
#              space and seccomp are really enforced: qemu-user does neither.
#   --real     the pinned ARM64 Parakeet candidate transcribes one synthetic
#              clip from /run/stt-b in an ARM64 container (M09d path). Times
#              under QEMU say nothing about the device.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/m11
work=$(mktemp -d build/m11/sandbox.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
if [[ ${1:-} != --real ]]; then
    test "$(grep -c '0xc00000b7u' boot/lab_stt_spawn.h)" = 1
    sed 's/0xc00000b7u/0xc000003eu/' boot/lab_stt_spawn.h > "$work/lab_stt_spawn.h"
    cc -O2 -Wall -Werror -static -I"$work" tests/m11_limits.c -o "$work/limits"
    podman unshare unshare -m bash -euc '
        mount -t tmpfs -o mode=755 m11 /run
        mkdir -m 0711 /run/stt /run/stt-b /run/stt-c
        printf WHISPER > /run/stt/model; printf PARAKEET > /run/stt-b/model; printf TINYASR > /run/stt-c/model
        chmod 0444 /run/stt/model /run/stt-b/model /run/stt-c/model
        install -m 0555 "$0/limits" /run/stt/engine; install -m 0555 "$0/limits" /run/stt-b/engine; install -m 0555 "$0/limits" /run/stt-c/engine
        for box in 0 1 2 3 -1; do "$0/limits" $box > "$0/box$box"; done' "$PWD/$work"
    same() { grep -qxF -- "$2" "$work/box$1" || { echo "box $1: missing '$2'"; cat "$work/box$1"; exit 1; }; }
    for box in 0 1 2; do
        same $box 'ARGV 3 /model 4 ENV 0 FDS 3'
        same $box 'ID 65533 65533 65533 GROUPS 0 NNP 1 SECCOMP 2'
        same $box 'SOCKET -1 13 PTRACE -1 13 UNSHARE -1 13'
        same $box 'CREATE -1 13 WRITE -1 13 OTHER -1 2 DEV -1 2'
        same $box 'STATUS 0'
    done
    same 0 'MODEL WHISPER'; same 1 'MODEL PARAKEET'; same 2 'MODEL TINYASR'
    same 0 'LIMITS AS 768 CPU 120 FSIZE 0 CORE 0 NOFILE 8 NPROC 16'
    same 1 'LIMITS AS 1536 CPU 120 FSIZE 0 CORE 0 NOFILE 8 NPROC 16'
    same 2 'LIMITS AS 256 CPU 120 FSIZE 0 CORE 0 NOFILE 8 NPROC 16'
    same 0 'MAPS 700 1 1000 0 1400 0 1600 0'
    same 1 'MAPS 700 1 1000 1 1400 1 1600 0'
    same 2 'MAPS 700 0 1000 0 1400 0 1600 0'
    same 3 REFUSED; same -1 REFUSED
    echo 'Whisper 768 MiB, Parakeet 1536 MiB, tinyasr 256 MiB, otherwise the same isolation, no other box PASS'
    exit
fi
sha256sum --quiet -c tests/stt_m09d.sha256
mkdir -p "$work/boot" "$work/tests"
cp boot/lab_stt_spawn.h "$work/boot/"; cp tests/stt_sandbox.c "$work/tests/"
cp build/stt/speech/koeln-thorsten-high.wav "$work/clip.wav"
podman run --rm --pull=missing --arch arm64 --cap-add=SYS_ADMIN --cap-add=SYS_CHROOT \
    -v "$PWD/$work:/work:Z" -v "$PWD/build/stt/parakeet:/candidate:ro" --security-opt label=disable docker.io/library/alpine:3.23 sh -eu -c '
    apk add --no-cache gcc musl-dev >/dev/null
    cd /work
    gcc -O2 -Wall -Werror -static tests/stt_sandbox.c -o sandbox
    mkdir -p /run/stt-b && chmod 0711 /run/stt-b
    install -m 0444 /candidate/parakeet-tdt-0.6b-v3-Q4_K_M.gguf /run/stt-b/model
    install -m 0555 /candidate/majel-parakeet /run/stt-b/engine
    ./sandbox clip.wav 1 > engine.txt || true'
cat "$work/engine.txt"
grep -q '^AI TEXT GRÜßE AUS KÖLN' "$work/engine.txt"
grep -q '^STT TIME [0-9]* [0-9]*$' "$work/engine.txt"
grep -qx 'EXIT 0' "$work/engine.txt"
echo 'Pinned ARM64 Parakeet inside its own box: synthetic clip transcribed PASS'

# The pinned tinyasr in its own box, same container setup.
python3 stt/manifest_tinyasr.py --check
podman run --rm --pull=missing --arch arm64 --cap-add=SYS_ADMIN --cap-add=SYS_CHROOT \
    -v "$PWD/$work:/work:Z" -v "$PWD/build/stt/tinyasr:/candidate:ro" --security-opt label=disable docker.io/library/alpine:3.23 sh -eu -c '
    cd /work
    mkdir -p /run/stt-c && chmod 0711 /run/stt-c
    install -m 0444 /candidate/fr-de.tzf /run/stt-c/model
    install -m 0555 /candidate/majel-tinyasr /run/stt-c/engine
    ./sandbox clip.wav 2 > tiny.txt || true'
cat "$work/tiny.txt"
grep -q '^AI TEXT GR[^ ]* AUS K' "$work/tiny.txt"
grep -qx 'EXIT 0' "$work/tiny.txt"
echo 'Pinned ARM64 tinyasr inside its own box: synthetic clip transcribed PASS'
