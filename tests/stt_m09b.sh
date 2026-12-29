#!/usr/bin/env bash
# M09b: Whisper Base/Small and Parakeet TDT 0.6B v3 compared on the same
# synthetic clips. Synthetic data only, no device, no network calls from the
# workers. Prerequisites:
#   bash stt/build.sh --host; bash stt/build-parakeet.sh --host     (host copies)
#   bash stt/build.sh; bash stt/build-parakeet.sh                    (ARM64, --arm)
#   bash stt/fetch.sh all; bash stt/fetch-m09b.sh                    (models, voices)
# --arm additionally: real ARM64 inference under QEMU on a subset, the
# address space check of the device binaries and Parakeet in the sandbox.
# Since M09d the bench and limit results go to build/stt-m09d/ with hash-bound
# cache keys; the M09b results build/stt-bench-*.jsonl stay as a reference.
set -euo pipefail
cd "$(dirname "$0")/.."
# The installed engine and the active manifest stay untouched.
python3 stt/manifest.py --check
python3 - <<'PY'
import re
w=open('stt/worker.c').read();t=open('stt/text.h').read()
funcs=re.findall(r'^static [^\n]*\{\n.*?^\}\n',t,re.S|re.M)
assert len(funcs)>=12,len(funcs)
missing=[f.split('(')[0] for f in funcs if f not in w]
assert not missing,missing
print(f'stt/text.h: {len(funcs)} functions identical to stt/worker.c PASS')
PY
sha256sum -c --quiet <<'SUM'
7344660ae5012664bf28f49b7050f791d9c2919c77fdcfce433fdf0d6e1c7865  tests/stt_sentences_m09b.json
SUM
echo 'Sentence set unchanged since it was fixed PASS'
[[ -f build/stt/speech-m09b/clips.json ]] || python3 tests/stt_speech_m09b.py
python3 tests/stt_bench.py --arch host --engines base,small,parakeet,parakeet-q8
python3 tests/stt_limits.py --bisect
if [[ ${1:-} == --arm ]]; then
    python3 tests/stt_limits.py --arm base,small,parakeet
    python3 tests/stt_bench.py --arch arm --engines base,small,parakeet --voices thorsten-high --conditions clean
    python3 tests/stt_bench.py --arch arm --engines base,parakeet --voices kerstin-low --conditions room,cut --sets new
    STT_EXPECT= STT_ENGINE=build/stt/parakeet/majel-parakeet STT_MODEL=build/stt/parakeet/parakeet-tdt-0.6b-v3-Q4_K_M.gguf \
        bash tests/stt_sandbox.sh
fi
