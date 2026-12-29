#!/usr/bin/env bash
# Download the pinned whisper.cpp model and, for the synthetic tests only,
# three German Piper voices with CC0 datasets. Every file is checked against SHA-256.
# Usage: bash stt/fetch.sh [model|voice|candidates|all]   (default: model)
set -euo pipefail
cd "$(dirname "$0")/.."
umask 022
HF=https://huggingface.co
# name  sha256  url   (repository ggerganov/whisper.cpp, revision main, MIT)
MODEL=(ggml-base-q5_1.bin 422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898
       "$HF/ggerganov/whisper.cpp/resolve/main/ggml-base-q5_1.bin")
CANDIDATES=(
    "ggml-tiny-q5_1.bin 818710568da3ca15689e31a743197b520007872ff9576237bda97bd1b469c3d7 $HF/ggerganov/whisper.cpp/resolve/main/ggml-tiny-q5_1.bin"
    "ggml-tiny-q8_0.bin c2085835d3f50733e2ff6e4b41ae8a2b8d8110461e18821b09a15c40c42d1cca $HF/ggerganov/whisper.cpp/resolve/main/ggml-tiny-q8_0.bin"
    "ggml-base-q8_0.bin c577b9a86e7e048a0b7eada054f4dd79a56bbfa911fbdacf900ac5b567cbb7d9 $HF/ggerganov/whisper.cpp/resolve/main/ggml-base-q8_0.bin"
)
# Thorsten (medium, high) and Kerstin, CC0 datasets (rhasspy/piper-voices). Test input only, never on the device.
VOICE=(
    "de_DE-thorsten-medium.onnx fd270eb3d1ebf91d763f8a0f949b1b1bebdfefaea18c3aaf8577dd34536e064f $HF/rhasspy/piper-voices/resolve/main/de/de_DE/thorsten/medium/de_DE-thorsten-medium.onnx"
    "de_DE-thorsten-medium.onnx.json e5bb7410dcbbcc0be6f4544f6bc66612b315ab5cb3099ec44bb46d860bc7cca9 $HF/rhasspy/piper-voices/resolve/main/de/de_DE/thorsten/medium/de_DE-thorsten-medium.onnx.json"
    "de_DE-thorsten-high.onnx 9df1c43c61149ef9b39e618e2b861fbe41e1fcea9390b2dac62e8761573ea4f1 $HF/rhasspy/piper-voices/resolve/main/de/de_DE/thorsten/high/de_DE-thorsten-high.onnx"
    "de_DE-thorsten-high.onnx.json 6de734444e4c3f9e33b7ebe2746dbc19b71e85f613e79c65acf623200b99a76a $HF/rhasspy/piper-voices/resolve/main/de/de_DE/thorsten/high/de_DE-thorsten-high.onnx.json"
    "de_DE-kerstin-low.onnx d352a7641892cebf2903859af94e9ba81a141110215fe3943bcda7f7da401b7a $HF/rhasspy/piper-voices/resolve/main/de/de_DE/kerstin/low/de_DE-kerstin-low.onnx"
    "de_DE-kerstin-low.onnx.json 56e708556b7b9b7a53c4f8957e021421e69f11a600962bba554cffbe72cf2d47 $HF/rhasspy/piper-voices/resolve/main/de/de_DE/kerstin/low/de_DE-kerstin-low.onnx.json"
)
get(){ # dir name sha url
    local path=$1/$2
    mkdir -p "$1"
    if [[ ! -f $path ]] || ! echo "$3  $path" | sha256sum --quiet -c 2>/dev/null; then
        curl -fsSL -o "$path.part" "$4"
        echo "$3  $path.part" | sha256sum --quiet -c
        mv "$path.part" "$path"
    fi
    echo "OK $path"
}
what=${1:-model}
if [[ $what == model || $what == all || $what == candidates ]]; then get build/stt "${MODEL[@]}"; fi
if [[ $what == candidates || $what == all ]]; then
    for line in "${CANDIDATES[@]}"; do set -- $line; get build/stt/candidates "$1" "$2" "$3"; done
fi
if [[ $what == voice || $what == all ]]; then
    for line in "${VOICE[@]}"; do set -- $line; get build/stt/voice "$1" "$2" "$3"; done
    if [[ ! -x build/tts-venv/bin/python ]]; then
        uv venv -q build/tts-venv --python 3.12
        VIRTUAL_ENV=build/tts-venv uv pip install -q 'piper-tts==1.9.2'
    fi
fi
