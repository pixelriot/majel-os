#!/usr/bin/env bash
# M09 local transcription. Synthetic data only, no device, no network calls
# from the service. With --real also the real ARM64 engine and model under
# QEMU (needs bash stt/build.sh, bash stt/fetch.sh model and voice).
set -euo pipefail
cd "$(dirname "$0")/.."
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
clang --target=aarch64-linux-gnu -Os -Wall -Werror -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/stt_screens.c -o build/stt-screens-test
qemu-aarch64-static build/stt-screens-test > build/stt-screens.rgba
test "$(stat -c %s build/stt-screens.rgba)" = 88473600
magick -size 1440x2560 -depth 8 rgba:build/stt-screens.rgba -resize 310x +append build/stt-screens.png
echo 'LOCAL selector, offline home states, local recording, transcript and listening screens PASS'
python3 tests/lab_local.py
python3 tests/lab_local.py --arm
if [[ ${1:-} == --real ]]; then
    for f in build/stt/majel-stt build/stt/ggml-base-q5_1.bin build/stt/voice/de_DE-thorsten-medium.onnx build/stt/voice/de_DE-thorsten-high.onnx build/stt/voice/de_DE-kerstin-low.onnx build/tts-venv/bin/python; do
        [[ -e $f ]] || { echo "FEHLT: $f (bash stt/build.sh; bash stt/fetch.sh all)"; exit 1; }
    done
    python3 stt/manifest.py --check
    [[ -f build/stt/speech/sentences.json ]] || python3 tests/stt_speech.py build/stt/speech
    python3 tests/stt_engine.py
    python3 tests/lab_local.py --real
fi
