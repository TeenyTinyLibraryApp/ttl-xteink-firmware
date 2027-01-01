#!/usr/bin/env python3
"""seq.py <x4|pro> <outdir> "<steps>" [seed]
Steps separated by ';': a key/tap (DOWN, ENTER, DOWN:900, TAP:x,y, SWIPE:..., HOME, POWER:1500),
SHOT:name, WAIT:regex, or SLEEPMS:n (advance time). Times are made absolute within each WAIT segment.
Starts with boot WAIT for Home unless the first step is BOOT:<regex>."""
import os, subprocess, sys
dev, out, steps = sys.argv[1], sys.argv[2], sys.argv[3]
seed = sys.argv[4] if len(sys.argv) > 4 else "/workspace/ttl-mocks/redesign-seed"
items = [s.strip() for s in steps.split(";") if s.strip()]
script = []
t = 0
if not items or not items[0].startswith("BOOT:"):
    script.append("0:WAIT:Entering activity: Home"); t = 2000
else:
    script.append("0:WAIT:" + items.pop(0)[5:]); t = 2000
for it in items:
    if it.startswith("WAIT:"):
        script.append("0:" + it); t = 0; continue
    if it.startswith("SLEEPMS:"):
        t += int(it[8:]); continue
    gap = 700
    if it.startswith("SHOT:"): gap = 600
    t += gap
    script.append(f"{t}:{it}")
    if it.startswith("SHOT:"): t += 300
env = dict(os.environ)
if os.environ.get("ROUTES"): env["CROSSPOINT_SIM_HTTP_ROUTES"] = os.environ["ROUTES"]
print("SCRIPT", ";".join(script), flush=True)
r = subprocess.run(["/workspace/ttl-mocks/redesign-src/cap.sh", dev, out, ";".join(script), seed], env=env, capture_output=True, text=True)
print(r.stdout[-6000:]); print(r.stderr[-1000:])
