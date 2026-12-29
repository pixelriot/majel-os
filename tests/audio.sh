#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
bash audio/build.sh
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/audio.c -o build/audio-test
qemu-aarch64-static build/audio-test > build/audio-mock.txt
grep -F 'Main Mic Switch type=1 channels=1 range=0..1 current=1' build/audio-mock.txt
grep -F '65 AIF1TX1 Input 1 type=3 channels=1 options=2 current=1 0=None 1=IN1L' build/audio-mock.txt
grep -F 'Controls: 65' build/audio-mock.txt
echo 'Audio control probe PASS'
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/record.c -o build/record-test
qemu-aarch64-static build/record-test
echo 'Audio capture and rollback PASS'
python3 tests/wav.py
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/voice.c -o build/voice-test
PYTHONPATH=.:host python3 tests/voice.py
PYTHONPATH=.:host python3 tests/wake.py
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/meter.c -o build/meter-test
qemu-aarch64-static build/meter-test > build/meter.rgba
test "$(stat -c %s build/meter.rgba)" = 3801600
magick -size 1440x220 -depth 8 rgba:build/meter.rgba -append -resize 660x build/meter.png
echo 'Microphone meter render PASS'
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/wake_audio.c -o build/wake-audio-test
qemu-aarch64-static build/wake-audio-test
echo 'Continuous wake wait and pause PASS'
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/modes.c -o build/modes-test
PYTHONPATH=.:host python3 tests/modes.py
clang --target=aarch64-linux-gnu -Os -Wall -Werror -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/lab_voice.c -o build/lab-voice-test
qemu-aarch64-static build/lab-voice-test > build/lab-voice.rgba 2> build/lab-view.rgba
test "$(stat -c %s build/lab-voice.rgba)" = 88473600
test "$(stat -c %s build/lab-view.rgba)" = 14745600
test "$(sha256sum < build/lab-voice.rgba)" = "7512b9e56d82b4cac1c71edcb6f4ae754636274198b8c687af80440a322107d3  -"
magick -size 1440x2560 -depth 8 rgba:build/lab-voice.rgba rgba:build/lab-view.rgba -resize 310x +append build/lab-voice.png
echo 'Lab push-to-talk flow, endpoint frames, mixer restore and wipe PASS'
echo 'Ask by voice screens, answer with question and validated live views PASS'
cc -Wall -Werror tests/commands.c -o build/commands-test
build/commands-test
# M07/M08: local wake word, active listening and earpiece playback on ARM64.
python3 tests/wake_local.py
