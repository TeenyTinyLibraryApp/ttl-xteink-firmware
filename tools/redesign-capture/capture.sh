#!/bin/bash
# capture.sh <x4|pro> <name> <seed-sd-dir> "<input script>" [out-root]
# Runs the headless TTL simulator on a fresh copy of the seed SD card with a scripted
# navigation, dumps every refreshed frame (SIM_FRAME_DUMP), and writes the distinct
# frames rotated to 480x800 portrait as <out-root>/<name>/frame-NNN.png.
# Build first: pio run -e sim_native (X4) and pio run -e sim_native_x4pro (Pro).
# Input script: "<ms>:<action>;..." e.g. DOWN, ENTER, BACK, LEFT:1200 (hold),
# TAP:x,y, SWIPE:x1,y1,x2,y2, HOME[:holdMs], WAIT:<regex>, QUIT.
set -u
DEV=$1; NAME=$2; SEED=$3; SCRIPT=$4
REPO=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${5:-$REPO/redesign-runs}/$NAME
if [ "$DEV" = pro ]; then PROG=$REPO/.pio/build/sim_native_x4pro/program; else PROG=$REPO/.pio/build/sim_native/program; fi
[ -x "$PROG" ] || { echo "missing $PROG (build the sim env first)"; exit 1; }
rm -rf "$OUT"; mkdir -p "$OUT/frames" "$OUT/sd"; cp -r "$SEED"/. "$OUT/sd"/
SDL_VIDEODRIVER=offscreen CROSSPOINT_SIM_SD=$OUT/sd CROSSPOINT_SIM_SCREEN_TEXT=1 SIM_FRAME_DUMP=$OUT/frames \
  CROSSPOINT_SIM_INPUT_SCRIPT="$SCRIPT" ${ROUTES:+CROSSPOINT_SIM_HTTP_ROUTES=$ROUTES} \
  timeout "${SIM_TIMEOUT:-120}" "$PROG" > "$OUT/sim.log" 2>&1
echo "rc=$?"
python3 - "$OUT" <<'PY'
import sys, glob, hashlib
from PIL import Image
W = sys.argv[1]; prev = None; n = 0
for f in sorted(glob.glob(W + '/frames/frame-*.ppm')):
    im = Image.open(f).convert('L').transpose(Image.Transpose.ROTATE_270)
    h = hashlib.md5(im.tobytes()).hexdigest()
    if h == prev: continue
    prev = h; n += 1
    im.save(f.replace('/frames/', '/').replace('.ppm', '.png'))
print('distinct frames:', n)
PY
grep -E "Entering activity|WAIT timed out" "$OUT/sim.log" | cut -c1-160 | uniq
