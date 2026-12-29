#!/usr/bin/env bash
# M09d: Parakeet candidate prepared for the device comparison. Synthetic data
# only, no device, no network calls from the workers. Prerequisites as in
# tests/stt_m09b.sh (models, host copies, ARM64 builds, clips).
#   1 incomplete output (repetition, truncated) never shown: stub test
#   2 bench cache keys and time limits: fake worker test
#   3 address space: upper bound must be a complete transcript before any
#     minimum is reported; native RLIMIT_AS, qemu -R and physical memory apart
#   4 hashes, 10 s clip, 768 vs 1536 MiB, regression against M09b
# --arm adds the real ARM64 binary under qemu-user (slow).
set -euo pipefail
cd "$(dirname "$0")/.."
python3 stt/manifest.py --check
sha256sum -c tests/stt_m09d.sha256
echo 'Pinned model, ARM64 candidate, installed engine and sentence set PASS'
python3 tests/stt_m09d_stub.py --old --real
python3 tests/stt_m09d_cache.py
[[ -f build/stt-m09d/long10-thorsten-high.wav ]] || python3 tests/stt_m09d_clip.py
# Not fitting 768 MiB is a finding; an incomplete upper bound fails (exit 1).
python3 tests/stt_limits.py base,parakeet --limits 768,1536 --bisect
python3 tests/stt_limits.py base,parakeet --limits 768,1536 --bisect --clip build/stt-m09d/long10-thorsten-high.wav
# Gate: an upper bound without a complete transcript reports no minimum (exit 1).
cp build/stt-m09d/long10-thorsten-high.wav build/stt-m09d/gate-long10.wav
cp build/stt-m09d/long10-thorsten-high.json build/stt-m09d/gate-long10.json
if python3 tests/stt_limits.py parakeet --upper 512 --bisect --repeat 1 --clip build/stt-m09d/gate-long10.wav; then
    echo 'incomplete upper bound accepted FAIL'; exit 1
fi
grep -q '"min_mib": null' build/stt-m09d/limits-native-rlimit-as-gate-long10-parakeet.json
echo 'No minimum without a complete transcript at the upper bound PASS'
python3 tests/stt_bench.py --arch host --engines base,parakeet --reference --fail-on-regression
if [[ ${1:-} == --arm ]]; then
    python3 tests/stt_limits.py --arm parakeet --limits 768,1536 --bisect
    python3 tests/stt_limits.py --arm parakeet --limits 768,1536 --bisect --clip build/stt-m09d/long10-thorsten-high.wav
    python3 tests/stt_limits.py --arm base --limits 768,1536 --clip build/stt-m09d/long10-thorsten-high.wav
    python3 tests/stt_bench.py --arch arm --engines parakeet --voices thorsten-high --conditions clean --reference
    python3 tests/stt_bench.py --arch arm --engines parakeet --voices kerstin-low --conditions room,cut --sets new --reference
fi
echo 'M09d PASS'
