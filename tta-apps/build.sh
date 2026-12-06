#!/usr/bin/env bash
# Builds every tta-apps/<app>/<app>.c into tta-apps/<app>/app.wasm (wasi-sdk clang, no libc).
# Usage: WASI_SDK=/path/to/wasi-sdk tta-apps/build.sh
# One 64 KB wasm page is declared; the device backs only the manifest's memory.linear bytes.
# --stack-first puts the 4 KB app stack at address 0, so a stack overflow traps instead of
# overwriting data. -mcpu=mvp keeps to opcodes every runner supports.
set -euo pipefail
cd "$(dirname "$0")"
CC="${WASI_SDK:?set WASI_SDK}/bin/clang"
for dir in */; do
  app="${dir%/}"
  [ -f "$app/$app.c" ] || continue
  "$CC" --target=wasm32 -mcpu=mvp -Os -nostdlib -ffreestanding -Wall -Wextra -Werror \
    -Wl,--no-entry -Wl,--stack-first -Wl,-z,stack-size=4096 \
    -Wl,--initial-memory=65536 -Wl,--max-memory=65536 -Wl,--strip-all -Wl,--gc-sections \
    -o "$app/app.wasm" "$app/$app.c"
  echo "$app/app.wasm $(wc -c < "$app/app.wasm") B"
done
