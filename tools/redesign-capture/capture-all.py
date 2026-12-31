#!/usr/bin/env python3
"""Capture all 32 redesign screens for X4 and/or X4 Pro.

  /usr/bin/python3 tools/redesign-capture/capture-all.py both /path/to/output

Each run uses a fresh copy of the seed SD. See README.md for options.
"""
import argparse, concurrent.futures, json, os, pathlib, re, shutil, socket, subprocess, sys, time
from PIL import Image

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent.parent
M = pathlib.Path("/workspace/ttl-mocks")

def scenarios(dev):
    pro = dev == "pro"
    def j(*parts):
        return ";".join(p for p in parts if p)
    def app(i, name, activity):
        if pro:
            y = [363, 419, 475, 531, 587, 643, 699][i]
            action = f"TAP:240,{y}"
        else:
            action = j(*(["DOWN"] * (i + 1)), "ENTER")
        return j(action, "WAIT:Entering activity: " + activity + "$", "DELAY:400")
    battery = r"[0-9]+% \| "
    groups = ["Sync", "Firmware", "Apps", "Account"]
    def escape(text):
        return re.sub(r"([.^$*+?()\[\]{}|\\])", r"\\1", text)
    def title_pattern(title):
        return battery + escape(title) + r" \|"
    def ttl(group=None, name=None):
        base = app(6, "ttl", "TtlHome")
        if group is None:
            return base
        if pro:
            action = f"TAP:240,{240 + 64 * group}"
        else:
            action = j(*(["DOWN"] * group), "ENTER")
        return j(base, action, "WAIT:SCREEN: " + battery + escape(groups[group]) + r" \|")
    def sub(i=0):
        if pro:
            return f"TAP:240,{132 + 64 * i}"
        return j(*(["DOWN"] * i), "ENTER")
    def shot(name, expect):
        return f"SHOT:{name}@{expect}"

    jobs = {}
    def add(name, steps, seed="base"):
        jobs[name] = (steps, seed)

    add("home", shot("01-home", "APPS & MENU"))
    lib = app(3, "library", "Library")
    title = "TAP:180,118" if pro else "RIGHT"
    page = j("DELAY:1000", *(["DOWN"] * (10 if pro else 9)), "DELAY:1200")
    search = "TAP:440,58" if pro else "LEFT:1500;DELAY:500"
    moved = "^" + title_pattern("Library") + r" Recent [|] Title [|] Author [|] Folders [|](?! Pride)"
    add("library", j(lib, shot("02-library-recent", "Library"),
                     page, shot("04-library-page2-dots", moved)))
    add("library-title", j(lib, "DELAY:1000", title, "DELAY:2000", shot("03-library-title", moved)))
    add("search", j(lib, search, "WAIT:Entering activity: KeyboardEntry$",
                    shot("05-library-search", "Search")))
    reader = j("TAP:240,170" if pro else "ENTER", "WAIT:Entering activity: EpubReader$", "DELAY:600")
    add("reader", j(reader, shot("06-reader-page", ".*"),
                    "TAP:240,400" if pro else "ENTER", "DELAY:400",
                    shot("07-reader-toolbar" if pro else "07-reader-menu", ".*")))
    files = app(4, "files", "FileBrowser")
    if pro:
        into = "TAP:240,130;WAIT:SCREEN: .*Books.*System;DELAY:500;TAP:240,130;WAIT:SCREEN: .*/TTL/Books"
    else:
        into = "ENTER;WAIT:SCREEN: .*Books.*System;DELAY:500;ENTER;WAIT:SCREEN: .*/TTL/Books"
    add("files", j(files, into, shot("08-browse-files", "/TTL/Books")))
    settings = app(5, "settings", "SettingsList")
    # Pro settings rows currently have offset hit areas; side keys + Power reliably open Reader.
    reader_settings = "DOWN;DOWN;POWER" if pro else "DOWN;DOWN;ENTER"
    add("settings", j(settings, shot("09-settings", "Settings.*Reader"),
                      reader_settings, "WAIT:SCREEN: .*Reader \\| Text Settings",
                      shot("10-text-settings", "Reader \\| Text Settings")))

    add("ttl", j(ttl(), shot("11-ttl", "One Sync"),
                 ) , "paired")
    for idx, key, num in [
        (0, "sync", "12-ttl-sync"),
        (1, "firmware", "13-ttl-firmware"),
        (2, "apps", "14-ttl-apps"),
        (3, "account", "15-ttl-account"),
    ]:
        add("ttl-" + key, j(ttl(idx), shot(num, "^" + title_pattern(groups[idx]))),
            "pair" if idx == 3 else "paired")

    fw = ttl(1, "Rollback Firmware")
    add("firmware-check", j(fw, sub(0), "WAIT:SCREEN: .*Up to date",
                            shot("16-firmware-check", "Up to date")), "paired")
    add("rollback", j(fw, sub(1), "WAIT:SCREEN: .*safe fall",
                      shot("17-rollback-list", "safe fall")), "paired")
    add("pairing", j(ttl(3, "Pair with code"), sub(0), "WAIT:SCREEN: .*YOUR PAIRING CODE",
                     shot("18-pairing-code", "YOUR PAIRING CODE")), "pair")

    def feed(i, name, nums, source):
        h, l, a = nums
        return j(app(i, name, "TtaApp"),
                 "WAIT:SCREEN: " + title_pattern(name),
                 shot(h, "^" + title_pattern(name) + ".*Sync now"),
                 "TAP:240,130" if pro else "ENTER",
                 "WAIT:SCREEN: " + title_pattern(source),
                 shot(l, "^" + title_pattern(source)),
                 "TAP:240,125" if pro else "ENTER",
                 "WAIT:Entering activity: EpubReader$", "DELAY:1200",
                 shot(a, ".+"))
    add("news", feed(0, "News", ("19-news-home", "20-news-article-list", "21-news-article"), "BBC News"))
    add("blogs", feed(1, "Blogs", ("22-blogs-home", "23-blogs-list", "24-blog-article"), "Wait But Why"))
    add("magazine", feed(2, "Magazine", ("25-magazine-home", "26-magazine-list", "27-magazine-article"), "AI - Dec 26"))
    add("tamil", j(app(0, "news", "TtaApp"), "WAIT:SCREEN: " + title_pattern("News"),
                   "TAP:240,352" if pro else "DOWN;DOWN;DOWN;ENTER",
                   "WAIT:SCREEN: " + title_pattern("BBC Tamil"),
                   "TAP:240,125" if pro else "ENTER",
                   "WAIT:Entering activity: EpubReader$", "DELAY:1200",
                   shot("tamil-article-extra", ".+")))

    add("sync", j(ttl(0), sub(0),
                  "WAIT:SCREEN: .*Sync complete",
                  shot("31-sync-new-books", "Sync complete")), "sync")
    add("sync-failed", j(ttl(0, "Upload system files"), sub(0),
                         "WAIT:SCREEN: .*is not paired",
                         shot("32-sync-failed", "is not paired")), "base")
    return jobs

PAIR_ROUTES = {"unmatched": "fail", "routes": [
    {"url": "https://teenytinylibrary.app/api/device/pair/start*",
     "body": {"code": "046625", "poll_token": "polltokenpolltoken", "interval": 30, "expires_in": 600}},
    {"url": "https://teenytinylibrary.app/api/device/pair/poll*", "body": {"status": "pending"}},
]}

def prepare_seed(kind, dest, args):
    shutil.copytree(args.seed, dest)
    if kind == "base":
        return
    src = pathlib.Path(args.pair_seed if kind == "pair" else args.paired_seed)
    if kind == "sync" and pathlib.Path(args.sync_seed).exists() and args.sync_seed:
        src = pathlib.Path(args.sync_seed)
    for rel in [".crosspoint/ttl_sync.json", ".crosspoint/wifi.json", "TTL/System/Out/rollback-fixture.json"]:
        if (src / rel).exists():
            (dest / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src / rel, dest / rel)

def run_job(dev, name, spec, out, args):
    steps, seed = spec
    work = out / dev / "_runs" / name
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    sd = work / "sd"
    prepare_seed(seed, sd, args)
    routes = work / "pair-routes.json"
    routes.write_text(json.dumps(PAIR_ROUTES))
    script = ["0:WAIT:Entering activity: Home$"]
    t = 1200
    expected = {}
    for step in steps.split(";"):
        if not step:
            continue
        if step.startswith("WAIT:"):
            script.append("0:" + step); t = 0
        elif step.startswith("DELAY:"):
            t += int(step[6:])
        elif step.startswith(("SHOT:", "FASTSHOT:")):
            fast, rest = step.split(":", 1)
            shot, expect = rest.split("@", 1)
            expected[shot] = expect
            t += 100 if fast == "FASTSHOT" else 700
            script.append(f"{t}:SHOT:{work / (shot + '.bmp')}")
            t += 300
        else:
            t += 800
            script.append(f"{t}:{step}")
            m = re.fullmatch(r"[A-Z]+:(\d+)", step)
            if m:
                t += int(m.group(1))
    script.append(f"{t + 700}:QUIT")
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", CROSSPOINT_SIM_SD=str(sd),
               CROSSPOINT_SIM_SCREEN_TEXT="1", CROSSPOINT_SIM_INPUT_SCRIPT=";".join(script),
               CROSSPOINT_SIM_WAIT_TIMEOUT_MS="15000")
    env.pop("SIM_FRAME_DUMP", None)
    if name == "sync":
        (work / "frames").mkdir()
        env["SIM_FRAME_DUMP"] = str(work / "frames")
    env.pop("CROSSPOINT_SIM_HTTP_ROUTES", None)
    if seed in ("base", "pair"):
        env["CROSSPOINT_SIM_HTTP_ROUTES"] = str(routes)
    prog = REPO / ".pio/build" / ("sim_native_x4pro" if dev == "pro" else "sim_native") / "program"
    start = time.time()
    try:
        with open(work / "sim.log", "w") as f:
            rc = subprocess.run([str(prog)], env=env, stdout=f, stderr=subprocess.STDOUT,
                                timeout=120, cwd=str(REPO)).returncode
    except subprocess.TimeoutExpired:
        rc = 124
    texts = {}
    current = ""
    log = (work / "sim.log").read_text(errors="replace")
    for line in log.splitlines():
        if "[SIM] SCREEN: " in line:
            current = line.split("[SIM] SCREEN: ", 1)[1]
        elif "[SIM] Saved screenshot: " in line:
            texts[pathlib.Path(line.split("[SIM] Saved screenshot: ", 1)[1]).stem] = current
    result = {}
    for shot, expect in expected.items():
        bmp = work / (shot + ".bmp")
        text = texts.get(shot, "")
        ok = bmp.exists() and shot in texts and re.search(expect, text, re.I) is not None
        if bmp.exists():
            im = Image.open(bmp).convert("L")
            if im.size == (800, 480):
                im = im.transpose(Image.Transpose.ROTATE_270)
            im.save(work / (shot + ".png"))
            bmp.unlink()
        result[shot] = {"ok": bool(ok), "text": text}
    if name == "sync":
        # Blocking network calls delay SHOT until sync ends; frame dumps preserve each state.
        wanted = {
            "28-sync-wifi-connecting": "Connecting to Wi-Fi",
            "29-syncing-progress": "Book list",
            "30-sync-download-progress": "DOWNLOADING",
        }
        for key, expect in wanted.items():
            result[key] = {"ok": False, "text": ""}
        current = ""
        for line in log.splitlines():
            if "[SIM] SCREEN: " in line:
                current = line.split("[SIM] SCREEN: ", 1)[1]
            elif "[SIM] Dumped frame: " in line:
                frame = work / "frames" / (line.split("[SIM] Dumped frame: ", 1)[1].strip() + ".ppm")
                for key, expect in wanted.items():
                    if expect in current and not result[key]["ok"] and frame.exists():
                        im = Image.open(frame).convert("L").transpose(Image.Transpose.ROTATE_270)
                        im.save(work / (key + ".png"))
                        result[key] = {"ok": True, "text": current}
        shutil.rmtree(work / "frames")
    shutil.rmtree(sd)
    (work / "result.json").write_text(json.dumps(result, ensure_ascii=False, indent=2))
    bad = [s for s, r in result.items() if not r["ok"]]
    status = "OK" if not bad and rc == 0 else "CHECK"
    msg = f"{status} {dev}/{name} rc={rc} {time.time()-start:.1f}s"
    if bad:
        msg += " missing/unexpected: " + ", ".join(bad)
    timeouts = [l for l in log.splitlines() if "WAIT timed out" in l]
    if timeouts:
        msg += " | " + " | ".join(timeouts)
    return dev, name, result, msg

def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("device", choices=["x4", "pro", "both"])
    p.add_argument("output", type=pathlib.Path, help="writes <output>/x4 and <output>/pro")
    p.add_argument("--seed", default=str(M / "redesign-seed"))
    p.add_argument("--paired-seed", default=str(M / "redesign-ui-pro-runs/seed-paired"),
                   help="source of local mock account, Wi-Fi and rollback fixtures")
    p.add_argument("--pair-seed", default=str(M / "redesign-ui-pro-runs/seed-pair"))
    p.add_argument("--sync-seed", default=str(M / "redesign-ui-pro-runs/seed-sync"))
    p.add_argument("--mock-server", default=str(M / "redesign-src/mock/slowserver.py"))
    p.add_argument("--only", default="", help="comma-separated scenario names")
    p.add_argument("--jobs", type=int, default=4)
    args = p.parse_args()
    out = args.output.resolve()
    devs = ["x4", "pro"] if args.device == "both" else [args.device]
    only = set(filter(None, args.only.split(",")))
    server = None
    with socket.socket() as s:
        listening = s.connect_ex(("127.0.0.1", 8765)) == 0
    if not listening:
        server = subprocess.Popen([sys.executable, args.mock_server, "3", "5"],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        time.sleep(.5)
    try:
        tasks = []
        for dev in devs:
            specs = scenarios(dev)
            unknown = only - set(specs)
            if unknown:
                p.error("unknown scenarios: " + ", ".join(sorted(unknown)))
            for name, spec in specs.items():
                if not only or name in only:
                    tasks.append((dev, name, spec))
        failed = False
        with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futures = [pool.submit(run_job, d, n, s, out, args) for d, n, s in tasks]
            for f in concurrent.futures.as_completed(futures):
                dev, name, result, msg = f.result()
                print(msg, flush=True)
                for shot, r in result.items():
                    src = out / dev / "_runs" / name / (shot + ".png")
                    if r["ok"]:
                        shutil.copy2(src, out / dev / (shot + ".png"))
                    else:
                        failed = True
                if msg.startswith("CHECK"):
                    failed = True
        for dev in devs:
            d = out / dev
            subprocess.run([sys.executable, str(HERE / "contact-sheet.py"), str(d), str(d / "contact-sheet.png")], check=True)
            old = M / ("redesign-pro" if dev == "pro" else "redesign-x4") / "contact-sheet.png"
            if old.exists():
                subprocess.run([sys.executable, str(HERE / "compare-sheet.py"), str(old), str(d / "contact-sheet.png"),
                                str(d / "compare-v0206-vs-redesign.png"), "Current v0.20.6",
                                "Redesign UI (simulator, " + ("X4 Pro" if dev == "pro" else "X4") + ")"], check=True)
    finally:
        if server:
            server.terminate()
            server.wait()
    return 1 if failed else 0

if __name__ == "__main__":
    sys.exit(main())
