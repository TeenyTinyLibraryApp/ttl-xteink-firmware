#!/usr/bin/env bash
# TTL-SIM: build the browser simulator and assemble a static folder + zip.
# Usage: sim/build-web.sh [OUT_DIR]   (default /workspace/ttl-sim-dist-keep)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-/workspace/ttl-sim-dist-keep}"
rm -rf "$OUT"
: "${EMSDK_ENV:=/workspace/tta-tools/emsdk/emsdk_env.sh}"
# shellcheck disable=SC1090
source "$EMSDK_ENV" >/dev/null 2>&1
cd "$ROOT"
"${PIO:-$HOME/.platformio/penv/bin/pio}" run -e sim_web
B=.pio/build/sim_web
mkdir -p "$OUT"
cp "$B/program.js" "$OUT/ttl-sim.js"
cp "$B/program.wasm" "$OUT/program.wasm"
cp sim/web/* "$OUT/"
# Seed SD image: the TTA Click app as the device would get it, plus the News view test app
# (host API v2) with its sample In/ articles.
SAMPLE="$(mktemp -d)"
python3 tta-apps/newsview/make-sample.py "$SAMPLE" >/dev/null
python3 - "$ROOT" "$OUT" "$SAMPLE" <<'PY'
import sys, os, zipfile
root, out, sample = sys.argv[1], sys.argv[2], sys.argv[3]
with zipfile.ZipFile(os.path.join(out, "sd-seed.zip"), "w", zipfile.ZIP_DEFLATED) as z:
    for app in ("click", "newsview"):
        src = os.path.join(root, "tta-apps", app)
        for n in ("app.json", "app.wasm"):
            z.write(os.path.join(src, n), f"TTL/System/Apps/{app}/System/" + n)
    for n in sorted(os.listdir(os.path.join(sample, "In"))):
        z.write(os.path.join(sample, "In", n), "TTL/System/Apps/newsview/In/" + n)
with zipfile.ZipFile(out.rstrip("/") + ".zip", "w", zipfile.ZIP_DEFLATED) as z:
    for n in sorted(os.listdir(out)):
        z.write(os.path.join(out, n), "ttl-sim/" + n)
PY
ls -la "$OUT" "${OUT%/}.zip"
