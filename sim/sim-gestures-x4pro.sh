#!/bin/bash
# Scripted X4 Pro touch and button gesture checks on the headless simulator (pio env sim_native_x4pro).
# No screenshots: each scenario drives CROSSPOINT_SIM_INPUT_SCRIPT and asserts with WAIT:<regex> on the
# screen text ([SIM] SCREEN: ...) and activity log; a WAIT that times out fails the scenario.
# Usage: sim-gestures-x4pro.sh [scenario ...]   (default: all)   env: R=repo (default /workspace/ttl-fw-tta-sim)
#   LOGS=dir keeps each run's log (default /tmp/sim-gestures-x4pro). Exit code = number of failed scenarios.
# Script items are "<ms>:<KEY>[:arg]"; <ms> counts from the last WAIT (absolute within a segment, not a delta).
#   TAP:x,y[,holdMs]  SWIPE:x1,y1,x2,y2[,ms]  HOME[:holdMs]  POWER[:holdMs]  UP/DOWN[:holdMs] (side keys)  QUIT
#   The X4 Pro has no front buttons: ENTER/BACK/LEFT/RIGHT are ignored by the sim, like on the device.
# The seed SD (news app with 30+4 sample articles as real EPUBs) is built at $SEED on first use.
set -u
R=${R:-/workspace/ttl-fw-tta-sim}
SEED=${SEED:-/workspace/ttl-sim-gestures/sd}
BASE_SEED=${BASE_SEED:-/workspace/ttl-sim-0160/sd}
LOGS=${LOGS:-/tmp/sim-gestures-x4pro}
PROG=$R/.pio/build/sim_native_x4pro/program
mkdir -p "$LOGS"
[ -x "$PROG" ] || (cd "$R" && "$HOME/.platformio/penv/bin/pio" run -e sim_native_x4pro) || exit 99

build_seed() {
  rm -rf "$SEED"; mkdir -p "$(dirname "$SEED")"; cp -r "$BASE_SEED" "$SEED"
  for app in news blogs lab; do
    cp "$R/tta-apps/$app/app.wasm" "$R/tta-apps/$app/app.json" "$SEED/TTL/System/Apps/$app/System/" 2>/dev/null
  done
  (cd "$R/tta-apps/news" && SEED=$SEED python3 - <<'PY'
import os, pathlib, sys, types
sys.argv = ['x', '/tmp/sim-gestures-sink']
ms = types.ModuleType('ms'); exec(compile(open('make-sample.py').read(), 'ms', 'exec'), ms.__dict__)
d = pathlib.Path(os.environ['SEED']) / 'TTL/System/Apps/news/In'
for f in d.glob('news-*.epub'): f.unlink()
rows = [f"b{i:02d}\tBBC News\tWorld\t1000\tBBC headline number {i:02d}\ten\tbbc:7" for i in range(1, 31)]
rows += [f"r{i:02d}\tReuters\tTop\t900\tReuters headline number {i:02d}\ten\treuters:2" for i in range(1, 5)]
(d / 'feed.tsv').write_text("#ttl-news-v1\n" + "\n".join(rows) + "\n")
for r in rows:
    f = r.split('\t'); ms.epub(d / f"news-{f[0]}.epub", f[4], 'en')
PY
  ) >/dev/null && rm -rf /tmp/sim-gestures-sink
}
[ -f "$SEED/TTL/System/Apps/news/In/feed.tsv" ] || build_seed

# Screen geometry (480x800 portrait, measured on the sim): Home menu rows y=140+100*i (Apps = 440);
# page dots y=784 at x=213/231/249/267 (Menu/Reading/News/Blogs);
# Apps list rows y=138/200/262 (Blogs/Lab/News); header back (30,60); News home rows y=138/200;
# article list tabs y=108 (BBC x=60, Reuters x=170), rows y=148+50*i.
BOOT="0:WAIT:No open book"
MENU="$BOOT;800:SWIPE:200,400,460,400;0:WAIT:Browse Files"
NEWS="$MENU;800:TAP:240,440;0:WAIT:Apps . Blogs;800:TAP:240,262;0:WAIT:Sync now"
LIST="$NEWS;800:TAP:240,138;0:WAIT:BBC headline number 01"

declare -A SCRIPT DESC TIMEOUT SETTINGS CHECK
add() { DESC[$1]=$2; SCRIPT[$1]=$3; TIMEOUT[$1]=${4:-6000}; }
add home_swipes "Home: swipe left -> News -> Blogs, swipe right -> News -> Reading -> Menu" \
  "$BOOT;800:SWIPE:400,400,60,400;0:WAIT:SCREEN: .*News \| BBC News;800:SWIPE:400,400,60,400;0:WAIT:SCREEN: .*Blogs \| Tamil Blog;800:SWIPE:180,400,440,400;0:WAIT:SCREEN: .*News \| BBC News;800:SWIPE:180,400,440,400;0:WAIT:No open book;800:SWIPE:180,400,440,400;0:WAIT:Browse Files;800:QUIT"
add home_dots "Home: tap page dots Menu / News / Blogs / Reading" \
  "$BOOT;800:TAP:213,784;0:WAIT:Browse Files;800:TAP:249,784;0:WAIT:SCREEN: .*News \| BBC News;800:TAP:267,784;0:WAIT:SCREEN: .*Blogs \| Tamil Blog;800:TAP:231,784;0:WAIT:No open book;800:QUIT"
add home_source_back "Home News: tap a source opens its articles; header back returns to Home News" \
  "$BOOT;800:TAP:249,784;0:WAIT:SCREEN: .*News \| BBC News;800:TAP:240,230;0:WAIT:Reuters headline number 01;800:TAP:30,60;0:WAIT:SCREEN: .*News \| BBC News \| 30;800:QUIT"
add menu_tap_header_back "Menu row tap opens Apps; header back tap returns Home" \
  "$MENU;800:TAP:240,440;0:WAIT:Apps . Blogs;800:TAP:30,60;0:WAIT:Entering activity: Home;800:QUIT"
add news_rows_back "News App Home: tap source row opens its articles, header back returns to App Home" \
  "$NEWS;800:TAP:240,200;0:WAIT:Reuters headline number 01;800:TAP:30,60;0:WAIT:Sync now;800:TAP:30,60;0:WAIT:Entering activity: Home;800:QUIT"
add news_swipes_open "News list: swipe up/down pages, tap row opens it; side keys turn pages" \
  "$LIST;800:SWIPE:240,600,240,200;0:WAIT:BBC headline number 14;800:SWIPE:240,200,240,600;0:WAIT:BBC headline number 01 \|;800:TAP:240,248;0:WAIT:number . 03 .*paragraph;1000:DOWN;0:WAIT:paragraph . 5\.;1000:UP;0:WAIT:SCREEN: BBC .*paragraph . 1\.;800:QUIT"
add news_hold "News list: a held row = long Confirm on it (opens row 2, like holding the key)" \
  "$LIST;800:TAP:240,198,900;0:WAIT:number . 02 .*paragraph;800:QUIT"
add home_key "Home key: tap -> Home, double tap -> frontlight, long press -> no crash" \
  "$NEWS;800:HOME;0:WAIT:Entering activity: Home;800:HOME:900;2500:HOME;2650:HOME;0:WAIT:Frontlight toggled on;800:QUIT"
add power_short_no_lag "Power short = Confirm with no double-click delay (<450 ms)" \
  "0:WAIT:No open book;800:SWIPE:200,400,460,400;800:WAIT:Browse Files;800:POWER;800:WAIT:Entering activity: (?!Home);1600:QUIT" 450
add power_double_ignored "Power double click: two Confirms, no frontlight / sleep (default Off on X4 Pro)" \
  "$MENU;800:POWER;950:POWER;0:WAIT:Entering activity: (?!Home);2500:QUIT"
CHECK[power_double_ignored]='! grep -qE "Frontlight: on|deep sleep" "$log"'
add power_long_sleep "Power long press sleeps" "$BOOT;800:POWER:1500;0:WAIT:Entering deep sleep;3000:QUIT"
add pwr_double_migration "Settings: X4 Pro migrates a saved double-click action to Off once" "$BOOT;1500:QUIT"
SETTINGS[pwr_double_migration]='{"doublePwrBtn": 10}'
CHECK[pwr_double_migration]='python3 -c "import json,sys; d=json.load(open(sys.argv[1])); sys.exit(0 if d.get(\"doublePwrBtn\")==0 and d.get(\"doublePwrBtnX4ProOff\") else 1)" "$run/.crosspoint/settings.json"'
add pwr_double_kept "Settings: a double-click choice made after the migration is kept" "$BOOT;1500:QUIT"
SETTINGS[pwr_double_kept]='{"doublePwrBtn": 10, "doublePwrBtnX4ProOff": true}'
CHECK[pwr_double_kept]='python3 -c "import json,sys; d=json.load(open(sys.argv[1])); sys.exit(0 if d.get(\"doublePwrBtn\")==10 else 1)" "$run/.crosspoint/settings.json"'
ORDER="home_swipes home_dots home_source_back menu_tap_header_back news_rows_back news_swipes_open news_hold home_key power_short_no_lag power_double_ignored power_long_sleep pwr_double_migration pwr_double_kept"

fail=0
for name in ${@:-$ORDER}; do
  [ -n "${SCRIPT[$name]:-}" ] || { echo "?    $name (unknown)"; fail=$((fail + 1)); continue; }
  run=$(mktemp -d); cp -r "$SEED"/. "$run"/; log=$LOGS/$name.log
  if [ -n "${SETTINGS[$name]:-}" ]; then mkdir -p "$run/.crosspoint"; echo "${SETTINGS[$name]}" > "$run/.crosspoint/settings.json"; fi
  SDL_VIDEODRIVER=offscreen CROSSPOINT_SIM_SD=$run CROSSPOINT_SIM_SCREEN_TEXT=1 \
    CROSSPOINT_SIM_WAIT_TIMEOUT_MS=${TIMEOUT[$name]} CROSSPOINT_SIM_INPUT_SCRIPT="${SCRIPT[$name]}" \
    timeout 120 stdbuf -oL -eL "$PROG" > "$log" 2>&1
  rc=$?
  ok=1
  { [ $rc -ne 0 ] || grep -q "WAIT timed out" "$log"; } && ok=0
  [ $ok = 1 ] && [ -n "${CHECK[$name]:-}" ] && ! eval "${CHECK[$name]}" && ok=0
  if [ $ok = 1 ]; then echo "PASS $name - ${DESC[$name]}"; else
    fail=$((fail + 1)); echo "FAIL $name - ${DESC[$name]} (rc=$rc; $(grep -m1 'WAIT timed out' "$log" | cut -c1-120); log $log)"; fi
  rm -rf "$run"
done
echo "$fail failed"
exit $fail
