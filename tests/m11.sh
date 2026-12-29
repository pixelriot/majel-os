#!/usr/bin/env bash
# M11: settings and microphone, slim footer, Parakeet as second local engine.
# Synthetic data and test keys only: no device, no network of the service, no
# microphone. The four groups share no output and run at the same time:
#   flow     touch -> service -> display on ARM64 with a simulated clock and
#            sound card, every microphone opening counted (tests/m11_flow.py)
#   engine   signed upload, selection and every refusal of both engines over
#            a PTY, ARM64 service (tests/m11_engine.py)
#   limits   both sandboxes on this kernel (tests/m11_sandbox.sh)
#   real     the pinned ARM64 Parakeet in its sandbox under QEMU, about 40 s.
#            Skip with --quick.
# Needs podman (limits, real), qemu-aarch64-static, clang, build/wpa,
# build/screen-sysroot and the M09d candidate under build/stt/parakeet.
# Logs, screens and binaries only under build/m11.
set -euo pipefail
cd "$(dirname "$0")/.."
for tool in clang cc qemu-aarch64-static podman unshare magick python3; do
    command -v "$tool" >/dev/null || { echo "missing: $tool"; exit 1; }
done
[[ -f build/stt/parakeet/majel-parakeet ]] || { echo 'missing: M09d candidate under build/stt/parakeet'; exit 1; }
out=build/m11
mkdir -p "$out"
python3 stt/manifest.py --check
python3 stt/manifest_parakeet.py --check
sha256sum --quiet -c tests/stt_m09d.sha256
echo 'Whisper unchanged, Parakeet pinned to the M09d candidate PASS'
declare -A job
start() { local name=$1; shift; "$@" > "$out/$name.log" 2>&1 & job[$name]=$!; }
start flow python3 tests/m11_flow.py
start engine python3 tests/m11_engine.py --arm
start limits bash tests/m11_sandbox.sh
names=(flow engine limits)
if [[ ${1:-} != --quick ]]; then start real bash tests/m11_sandbox.sh --real; names+=(real); fi
failed=0
for name in "${names[@]}"; do
    wait "${job[$name]}" || { failed=1; echo "$name FAIL"; }
    cat "$out/$name.log"
done
((!failed)) || exit 1
args=()
for screen in settings-auto auto-blocked listening text-only auto-paused parakeet-loading; do
    args+=(-size 1440x2560 -depth 8 "rgba:$out/flow/$screen.rgba")
done
magick "${args[@]}" -resize 288x -bordercolor '#172128' -border 4 +append "$out/screens.png"
rm -f "$out"/flow/*.rgba
[[ ${1:-} != --quick ]] || echo 'Real ARM64 inference skipped (--quick)'
echo 'M11 PASS'
