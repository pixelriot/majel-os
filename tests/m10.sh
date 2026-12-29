#!/usr/bin/env bash
# M10a-c: local capabilities, typed model calls, composition and stopwatch.
# Synthetic data only: no device, no network, no key, no microphone.
#   1 catalog, stopwatch with a test clock, double actions, records, state,
#     geometry of every composition, touch areas and sizes (host)
#   2 the same headers freestanding for ARM64 and wasm32 (no libc)
#   3 the service with an injected clock: full demo, Home, connection loss,
#     keys without network, OFF, maximum text lengths (host build of lab.c)
#   4 late, duplicate, mixed, unknown and cancelled replies (tests/lab_late.c)
#   5 renderer on ARM64 under QEMU: hidden stopwatch, taps, notes, longest time
# Outputs only under build/m10. Run alone, not in parallel with other tests.
set -euo pipefail
cd "$(dirname "$0")/.."
out=build/m10
mkdir -p "$out/inc" "$out/late" "$out/service-test"
printf '%s' "$(python3 -c "print(','.join(['0']*32))")" > "$out/inc/lab-key.inc"
cc -Wall -Wextra -Werror tests/m10_tools.c -o "$out/tools"
"$out/tools"
clang --target=aarch64-linux-gnu -ffreestanding -nostdlib -Wall -Wextra -Werror -DM10_FREESTANDING -c tests/m10_tools.c -o "$out/tools-arm.o"
clang --target=wasm32 -ffreestanding -nostdlib -Wall -Wextra -Werror -DM10_FREESTANDING -c tests/m10_tools.c -o "$out/tools-wasm.o"
echo 'Catalog, stopwatch and composition headers freestanding for ARM64 and wasm32 PASS'
(cd "$out/service-test" && rm -f screen-test voice-test clock-test &&
 cc -Wall -Werror -DLAB_TEST -I../inc -I../../../boot ../../../tests/m10_service.c -lcrypto -o test && ./test)
(cd "$out/late" && rm -f screen-test voice-test clock-test &&
 cc -Wall -Werror -DLAB_TEST -I../inc -I../../../boot ../../../tests/lab_late.c -lcrypto -o test && ./test)
lld=$(command -v ld.lld || find "$HOME/.rustup/toolchains" /opt/intel -name ld.lld -print -quit)
clang --target=aarch64-linux-gnu -Os -Wall -Werror -ffreestanding -fno-stack-protector -static -nostdlib -fuse-ld="$lld" tests/m10_screens.c -o "$out/screens-test"
qemu-aarch64-static "$out/screens-test" > "$out/screens.rgba"
test "$(stat -c %s "$out/screens.rgba")" = 88473600
magick -size 1440x15360 -depth 8 rgba:"$out/screens.rgba" -crop 1440x2560 +repage -resize 288x -bordercolor '#172128' -border 4 +append "$out/screens.png"
echo 'Renderer: redraw only for a visible running stopwatch, taps, notes, longest time PASS'
echo 'M10 PASS'
