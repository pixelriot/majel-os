#!/usr/bin/env bash
# M12: Parakeet at start, measurements, thread comparison, feedback, questions
# back. Synthetic data and own test keys only: no device, no network of the
# service, no microphone. The groups share no output and run at the same time:
#   flow     touch -> service -> display on ARM64, simulated clock and sound
#            card (tests/m12_flow.py with tests/m12_flow.h)
#   engine   start, failures, PIN, threads, status, questions back over a PTY,
#            ARM64 service (tests/m12_engine.py)
#   prompt   what the model is told and how it may answer (tests/m12_prompt.py)
#   lead     switch-on sound of the microphone against early words, real
#            voice_trim() on the host (tests/trim_lead.py)
#   sandbox  threads and unchanged limits on this kernel, real x86 worker
#            (tests/m12_sandbox.sh)
# Needs podman, qemu-aarch64-static, clang, magick, build/wpa,
# build/screen-sysroot, the M09d candidate and its x86 build. The measurement
# series are separate: tests/m12_bench.py and tests/m12_trim.py; the sandbox
# group uses their longest clip.
# Logs, screens and binaries only under build/m12.
set -euo pipefail
cd "$(dirname "$0")/.."
for tool in clang cc qemu-aarch64-static podman unshare magick python3; do
    command -v "$tool" >/dev/null || { echo "missing: $tool"; exit 1; }
done
[[ -f build/stt/parakeet/majel-parakeet-x86 ]] || { echo 'missing: x86 build of the M09d candidate'; exit 1; }
compgen -G 'build/m12/clips/*.full.wav' >/dev/null || python3 tests/m12_bench.py clips
out=build/m12
mkdir -p "$out"
python3 stt/manifest.py --check
python3 stt/manifest_parakeet.py --check
sha256sum --quiet -c tests/stt_m09d.sha256
echo 'Workers, models and reference data unchanged PASS'
declare -A job
start() { local name=$1; shift; "$@" > "$out/$name.log" 2>&1 & job[$name]=$!; }
start flow python3 tests/m12_flow.py
start engine python3 tests/m12_engine.py --arm
start prompt python3 tests/m12_prompt.py
start lead python3 tests/trim_lead.py
start sandbox bash tests/m12_sandbox.sh
failed=0
for name in flow engine prompt lead sandbox; do
    wait "${job[$name]}" || { failed=1; echo "$name FAIL"; }
    cat "$out/$name.log"
done
((!failed)) || exit 1
args=()
for screen in start-loading start-damaged transcribing-seconds time-limit; do
    args+=(-size 1440x2560 -depth 8 "rgba:$out/flow/$screen.rgba")
done
magick "${args[@]}" -resize 288x -bordercolor '#172128' -border 4 +append "$out/screens.png"
rm -f "$out"/flow/*.rgba
echo 'M12 PASS'
