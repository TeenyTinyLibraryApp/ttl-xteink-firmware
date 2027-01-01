#!/bin/bash
# usage: cap.sh <x4|pro> <outdir> "<script>" [seed=/workspace/ttl-mocks/redesign-seed]
# Runs the headless sim on a fresh copy of the seed, saves SHOT pngs into outdir, prints the screen-text timeline.
DEV=$1; OUT=$2; SCRIPT=$3; SEED=${4:-/workspace/ttl-mocks/redesign-seed}
R=/workspace/ttl-fw-tta-sim
if [ "$DEV" = pro ]; then PROG=$R/.pio/build/sim_native_x4pro/program; else PROG=$R/.pio/build/sim_native/program; fi
mkdir -p "$OUT"; RUN=$(mktemp -d); cp -r "$SEED"/. "$RUN"/
SCRIPT2=$(echo "$SCRIPT" | sed -E "s#SHOT:([A-Za-z0-9_.-]+)#SHOT:$OUT/\1.bmp#g")
SDL_VIDEODRIVER=offscreen CROSSPOINT_SIM_SD=$RUN CROSSPOINT_SIM_SCREEN_TEXT=1 CROSSPOINT_SIM_INPUT_SCRIPT="$SCRIPT2" \
  timeout ${SIM_TIMEOUT:-90} "$PROG" > "$OUT/sim.log" 2>&1
echo rc=$?
grep -nE "SCREEN:|Entering activity|WAIT timed out" "$OUT/sim.log" | awk '!seen[$0]++ || 1' | cut -c1-330 | uniq
for b in "$OUT"/*.bmp; do [ -f "$b" ] && python3 -c "from PIL import Image;import sys;Image.open(sys.argv[1]).convert('L').save(sys.argv[1][:-4]+'.png')" "$b" && rm "$b"; done
[ -n "$KEEP_SD" ] && { rm -rf "$KEEP_SD"; mkdir -p "$KEEP_SD"; cp -r "$RUN"/. "$KEEP_SD"/; }
rm -rf "$RUN"
