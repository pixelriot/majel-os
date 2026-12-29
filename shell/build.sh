#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/shell
ld=$(command -v wasm-ld || find "$HOME/.rustup/toolchains" -name wasm-ld -print -quit)
# wasm32 uses different pointer sizes. The simulation never calls ALSA.
clang --target=wasm32 -Os -ffreestanding -nostdlib -fno-stack-protector -fuse-ld="$ld" \
  '-D_Static_assert(...)=' -Wl,--no-entry,--export=setup,--export=tap,--export=demo,--export=tick,--export=stage_id,--export=watch_state,--export=watch_ms,--export=items,--export=mics,--export=settings,--strip-all \
  shell/preview.c -o build/shell/preview.wasm
python3 - <<'PY'
from pathlib import Path
import base64
src=Path('shell/index.html')
if src.exists():
    data=base64.b64encode(Path('build/shell/preview.wasm').read_bytes()).decode()
    Path('shell/MAJEL.html').write_text(src.read_text().replace('@WASM@',data))
PY
