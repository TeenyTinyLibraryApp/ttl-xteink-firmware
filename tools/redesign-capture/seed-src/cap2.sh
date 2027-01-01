#!/bin/bash
# cap2.sh <x4|pro> <name> <seed> "<script>" : fresh SD copy, frame dump, screen text log
DEV=$1; NAME=$2; SEED=$3; SCRIPT=$4
R=/workspace/ttl-fw-tta-sim; W=/workspace/ttl-mocks/redesign-src/runs/$NAME
if [ "$DEV" = pro ]; then PROG=$R/.pio/build/sim_native_x4pro/program; else PROG=$R/.pio/build/sim_native/program; fi
rm -rf "$W"; mkdir -p "$W/frames" "$W/sd"; cp -r "$SEED"/. "$W/sd"/
SDL_VIDEODRIVER=offscreen CROSSPOINT_SIM_SD=$W/sd CROSSPOINT_SIM_SCREEN_TEXT=1 SIM_FRAME_DUMP=$W/frames \
  CROSSPOINT_SIM_INPUT_SCRIPT="$SCRIPT" ${ROUTES:+CROSSPOINT_SIM_HTTP_ROUTES=$ROUTES} \
  timeout ${SIM_TIMEOUT:-120} "$PROG" > "$W/sim.log" 2>&1
echo rc=$?
python3 - "$W" <<'PY'
import sys, glob, hashlib
from PIL import Image
W=sys.argv[1]; prev=None; n=0
for f in sorted(glob.glob(W+'/frames/frame-*.ppm')):
    im=Image.open(f).convert('L').transpose(Image.Transpose.ROTATE_270)
    h=hashlib.md5(im.tobytes()).hexdigest()
    if h==prev: continue
    prev=h; n+=1
    im.save(f.replace('/frames/','/').replace('.ppm','.png'))
print('distinct', n)
PY
grep -nE "Entering activity|WAIT timed out" "$W/sim.log" | cut -c1-160 | uniq
