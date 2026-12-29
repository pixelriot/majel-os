#!/bin/bash
# Compile the freestanding renderer, run the host checks twice, and rebuild the
# stills until their checksums match. Nothing is written under build/.
set -euo pipefail
cd "$(dirname "$0")"
CC="${CC:-cc}"
CLANG="${CLANG:-clang}"
OUT="out"
mkdir -p "$OUT"
OBJ="$OUT/warpcore.o"

"$CLANG" -std=c11 -Os -Wall -Wextra -Werror -ffreestanding -fno-builtin \
    -fno-stack-protector -c warpcore.c -o "$OBJ"
bad=$(grep -oE '"[^"]*"' warpcore.c | grep -E '[0-9%]' || true)
if [ -n "$bad" ]; then
    printf '%s\n' "$bad" >&2
    echo "renderer string contains a digit or a percent sign" >&2
    exit 1
fi
nm "$OBJ" > "$OUT/nm-host.txt"
if grep -E ' U ' "$OUT/nm-host.txt"; then
    echo "renderer references an external symbol" >&2
    exit 1
fi
if grep -E ' [A-Z] ' "$OUT/nm-host.txt" | grep -v ' T warpcore_draw$'; then
    echo "renderer exports an unexpected global" >&2
    exit 1
fi
grep -q ' T warpcore_draw$' "$OUT/nm-host.txt"

if printf 'int main(void){return 0;}\n' | "$CLANG" --target=aarch64-linux-gnu -c -x c - -o "$OUT/target-probe.o" 2>/dev/null; then
    rm -f "$OUT/target-probe.o"
    "$CLANG" --target=aarch64-linux-gnu -std=c11 -Os -Wall -Wextra -Werror \
        -ffreestanding -fno-builtin -fno-stack-protector -c warpcore.c -o "$OUT/warpcore-arm.o"
    nm "$OUT/warpcore-arm.o" > "$OUT/nm-arm.txt"
    if grep -E ' U ' "$OUT/nm-arm.txt"; then
        echo "aarch64 renderer references an external symbol" >&2
        exit 1
    fi
    if grep -E ' [A-Z] ' "$OUT/nm-arm.txt" | grep -v ' T warpcore_draw$'; then
        echo "aarch64 renderer exports an unexpected global" >&2
        exit 1
    fi
else
    echo "clang has no aarch64 target; host object was still checked" >&2
    exit 1
fi

"$CC" -std=c11 -Wall -Wextra -Werror -O2 -o "$OUT/test" test.c warpcore.c
"$CC" -std=c11 -Wall -Wextra -Werror -O2 -o "$OUT/preview" preview.c warpcore.c
"$OUT/test"
"$OUT/test"
"$OUT/preview" "$OUT"
sha256sum "$OUT/begin.ppm" "$OUT/approach.ppm" "$OUT/meet.ppm" "$OUT/online.ppm" "$OUT/powering.gif" > "$OUT/images.sha256"
"$OUT/preview" "$OUT"
sha256sum -c "$OUT/images.sha256"
echo "design/warpcore/check.sh PASS"
