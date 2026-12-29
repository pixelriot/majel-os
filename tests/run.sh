#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/render.c -o build/render-test
qemu-aarch64-static build/render-test > build/frames.rgba
test "$(stat -c %s build/frames.rgba)" = 29491200
magick -size 1440x2560 -depth 8 rgba:build/frames.rgba -resize 310x +append build/views.png
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/serial.c -o build/serial-test
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/panel.c -o build/panel-test
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/touch.c -o build/touch-test
PYTHONPATH=.:host python3 tests/serial.py
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/capture.c -o build/capture-test
PYTHONPATH=.:host python3 tests/capture.py
magick -size 1440x2560 -depth 8 rgba:build/panels.rgba -resize 310x +append build/panels.png
PYTHONPATH=.:host python3 tests/ai.py
PYTHONPATH=.:host python3 tests/credentials_test.py
PYTHONPATH=.:host python3 tests/host.py
bash tests/audio.sh
python3 tests/wifi.py
python3 tests/camera_fw.py
cc -g -fsanitize=address,undefined -Wall -I third_party/quirc -I boot tests/qr_frame.c third_party/quirc/{decode,identify,quirc,version_db}.c -lm -o build/qr-frame-test
python3 tests/qr_frame.py build/qr-frame-test
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/wifi_radio.c -o build/wifi-radio-test
qemu-aarch64-static build/wifi-radio-test | tee build/wifi-radio-test.log
grep -qx 'WIFI CELLS 2' build/wifi-radio-test.log
grep -qx 'WIFI PASS' build/wifi-radio-test.log
echo 'Wi-Fi flag rollback PASS'
PYTHONPATH=.:host python3 tests/wpa_bundle.py "$lld"
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/join.c -o build/join-test
qemu-aarch64-static build/join-test
echo 'WPA2 and DHCP rollback PASS'
PYTHONPATH=.:host python3 tests/join.py
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/link.c -o build/link-test
if [[ ${TP_LOOPBACK:-0} == 1 ]]; then PYTHONPATH=.:host python3 tests/link.py; fi
if [[ ${TP_LOOPBACK:-0} == 1 ]]; then
    bash wifi/build-screen.sh --fixture
    PYTHONPATH=.:host python3 tests/screen.py
fi
PYTHONPATH=.:host python3 tests/internet.py
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/auth_diag.c -o build/auth-diag-test
qemu-aarch64-static build/auth-diag-test
echo 'WPA2 diagnostic redaction PASS'
clang --target=aarch64-linux-gnu -Os -Wall -Werror -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/wifi_qr.c -o build/wifi-qr-test
qemu-aarch64-static build/wifi-qr-test
echo 'Wi-Fi QR parser PASS'
python3 tests/lab_service.py --arm
# M09 local transcription. With TP_STT_REAL=1 also the real engine, model and sandbox.
if [[ ${TP_STT_REAL:-0} == 1 ]]; then bash tests/stt.sh --real; bash tests/stt_sandbox.sh; else bash tests/stt.sh; fi
python3 stt/manifest_tinyasr.py --check
python3 tests/tinyasr.py
python3 tests/live_view.py
uv run --no-project --with pyserial==3.5,pygame-ce==2.5.9,numpy,cryptography tests/live_windows.py
python3 tests/lab_views.py
python3 tests/api.py
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/umlauts.c -o build/umlauts-test
qemu-aarch64-static build/umlauts-test > build/umlauts.rgba
echo 'ARM64 umlaut pixels and line wrap PASS'
clang --target=aarch64-linux-gnu -Os -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/home.c -o build/home-test
qemu-aarch64-static build/home-test > build/home.rgba
magick -size 1440x2560 -depth 8 rgba:build/home.rgba -resize 265x +append build/home.png
echo 'ARM64 assistant home screen PASS'
