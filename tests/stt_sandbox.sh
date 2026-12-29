#!/usr/bin/env bash
# M09: the production sandbox of the local worker as root in an ARM64 Alpine
# container (podman, user namespace). First a probe stands in for the engine
# and reports what it reaches, then the real engine transcribes one clip.
# Needs build/stt/majel-stt, the pinned model and build/stt/speech (tests/stt_speech.py).
# M09b: STT_ENGINE and STT_MODEL select another worker with the same contract,
# e.g. STT_ENGINE=build/stt/parakeet/majel-parakeet
#      STT_MODEL=build/stt/parakeet/parakeet-tdt-0.6b-v3-Q4_K_M.gguf
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d build/stt-sandbox.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/boot" "$work/tests"
cp boot/lab_stt_spawn.h "$work/boot/"
cp tests/stt_sandbox.c tests/stt_probe.c "$work/tests/"
engine=${STT_ENGINE:-build/stt/majel-stt}
model=${STT_MODEL:-build/stt/ggml-base-q5_1.bin}
cp "$engine" "$work/majel-stt"
cp "$model" "$work/model.bin"
cp build/stt/speech/ram-thorsten-medium.wav "$work/ram.wav"
podman run --rm --pull=missing --arch arm64 --cap-add=SYS_ADMIN --cap-add=SYS_CHROOT \
    -v "$PWD/$work:/work:Z" docker.io/library/alpine:3.23 sh -eu -c '
    apk add --no-cache gcc musl-dev >/dev/null
    cd /work
    gcc -O2 -Wall -Werror -static tests/stt_sandbox.c -o sandbox
    gcc -O2 -Wall -Werror -static tests/stt_probe.c -o probe
    mkdir -p /run/stt && chmod 0711 /run/stt
    install -m 0444 model.bin /run/stt/model
    install -m 0555 probe /run/stt/engine
    ./sandbox --bpf > bpf.txt || true
    ./sandbox ram.wav > probe.txt || true
    install -m 0555 majel-stt /run/stt/engine
    ./sandbox ram.wav > engine.txt || true
'
cat "$work/bpf.txt"
grep -q '^BPF OK' "$work/bpf.txt"
echo 'Seccomp program: network, ptrace, mount, setns, unshare refused, other architectures killed PASS'
cat "$work/probe.txt"
p=$work/probe.txt
grep -qx 'ARGV 3 /model 4' "$p"
grep -qx 'ENV 0' "$p"
grep -qx 'ID 65533 65533 65533 65533 GROUPS 0' "$p"
grep -qx 'FDS 0 1 2' "$p"
if grep -qx 'SECCOMP KERNEL' "$p"; then
    grep -qx 'SOCKET_INET -1 13' "$p"
    grep -qx 'SOCKET_UNIX -1 13' "$p"
    grep -qx 'PTRACE -1 13' "$p"
    grep -qx 'AS 805306368' "$p"
    grep -qx 'FSIZE 0' "$p"
    seccomp='seccomp active, 768 MB address space'
else
    # qemu-user: filter not applicable, the network namespace alone must hold.
    grep -qx 'SECCOMP QEMU' "$p"
    grep -Eqx 'CONNECT -1 (101|99|19)' "$p"
    # qemu-user also ignores RLIMIT_AS for its guest; file limit see stt_sandbox.c.
    grep -qx 'FSIZE 1048576' "$p"
    seccomp='seccomp checked by BPF interpreter (qemu-user), empty network namespace'
fi
grep -qx 'DEV -1 2' "$p"
grep -qx 'BLOCK -1 2' "$p"
grep -qx 'SYS -1 2' "$p"
grep -qx 'CREATE -1 13' "$p"
grep -qx 'MODEL_WRITE -1 13' "$p"
grep -qx 'MODEL_READ 1 0' "$p"
grep -qx 'ROOT' "$p"                 # /run/stt is 0711: no listing
grep -qx "STDIN $(stat -c %s build/stt/speech/ram-thorsten-medium.wav)" "$p"
grep -qx 'EXIT 0' "$p"
echo "Sandbox: UID 65533, no groups, only stdin/stdout/stderr, no network, no devices, read-only model, $seccomp PASS"
cat "$work/engine.txt"
# STT_EXPECT: expected start of AI TEXT; empty accepts any transcript (M09b:
# another engine is checked for the sandbox here, its accuracy elsewhere).
expect=${STT_EXPECT-ZEIG MIR DEN RAM}
grep -q "^AI TEXT $expect" "$work/engine.txt"
grep -qx 'EXIT 0' "$work/engine.txt"
echo 'Real engine inside the production sandbox PASS'
