#!/usr/bin/env bash
# M09b comparison models, test only (never installed, not in stt/manifest.h).
# Every file is checked against SHA-256. Usage: bash stt/fetch-m09b.sh
#   ggml-small-q5_1.bin                 Whisper Small Q5_1, ggerganov/whisper.cpp, MIT
#   parakeet-tdt-0.6b-v3-Q4_K_M.gguf    NVIDIA Parakeet TDT 0.6B v3, GGUF by
#   parakeet-tdt-0.6b-v3-Q8_0.gguf      handy-computer/parakeet-tdt-0.6b-v3-gguf,
#                                       revision d8d8c32, model CC-BY-4.0 (NVIDIA)
set -euo pipefail
cd "$(dirname "$0")/.."
umask 022
HF=https://huggingface.co
PK=$HF/handy-computer/parakeet-tdt-0.6b-v3-gguf/resolve/d8d8c32cb2017c57e5307767343e97870f8a7f53
FILES=(
    "build/stt/candidates ggml-small-q5_1.bin ae85e4a935d7a567bd102fe55afc16bb595bdb618e11b2fc7591bc08120411bb $HF/ggerganov/whisper.cpp/resolve/main/ggml-small-q5_1.bin"
    "build/stt/parakeet parakeet-tdt-0.6b-v3-Q4_K_M.gguf b68557be1e3c40207fd7c4bd9d63f1d3316b963f15325bfb0cc16a8bb0ffd181 $PK/parakeet-tdt-0.6b-v3-Q4_K_M.gguf"
    "build/stt/parakeet parakeet-tdt-0.6b-v3-Q8_0.gguf 5859f77944efcd8eafa23a6350731960b2b55b2203df51f319665c807d802cc7 $PK/parakeet-tdt-0.6b-v3-Q8_0.gguf"
)
for line in "${FILES[@]}"; do
    set -- $line
    mkdir -p "$1"
    path=$1/$2
    if [[ ! -f $path ]] || ! echo "$3  $path" | sha256sum --quiet -c 2>/dev/null; then
        curl -fsSL -o "$path.part" "$4"
        echo "$3  $path.part" | sha256sum --quiet -c
        mv "$path.part" "$path"
    fi
    echo "OK $path"
done
