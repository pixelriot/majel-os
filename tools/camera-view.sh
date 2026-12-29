#!/usr/bin/env bash
# Viewfinder for probe-camera2.sh stage 11: test code and live picture on this computer.
# The picture goes through a pipe and is never written to a file.
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $(adb -d get-state) == recovery ]] || { echo 'Galaxy ist nicht im Recovery.' >&2; exit 1; }
adb -d shell 'rm -f /tmp/sucher; mkfifo -m 600 /tmp/sucher'
mpv --really-quiet --no-config --loop-file=inf --title='Test-QR' --geometry=600x600 tools/test-qr.png </dev/null & qr=$!
adb -d exec-out cat /tmp/sucher | ffplay -loglevel error -f rawvideo -pixel_format gray -video_size 160x120 -framerate 30 \
    -probesize 32 -fflags nobuffer -flags low_delay -framedrop -autoexit -window_title 'Sucher' -x 800 -y 600 -i - & view=$!
trap 'kill $qr $view 2>/dev/null || true; adb -d shell rm -f /tmp/sucher' EXIT
sleep 1
bash tools/probe-camera2.sh 11 front
