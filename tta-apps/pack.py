#!/usr/bin/env python3
"""Packs tta-apps/<app>/ into a .tta (zip: app.json + app.wasm [+ icon.bin]) for the installer.

  pack.py <app> <outdir> [--version V --build N] [--sidecar] [--tamper-module] [--flip-byte] [--truncate]

The packaged app.json carries the wasm's sha256, which the installer checks.
--sidecar writes <name>.tta.sha256 (the whole-package sha256, the catalog value T7 will pass in).
Test-only damage: --tamper-module (module changed after the manifest was hashed),
--flip-byte (package changed after the sidecar was written), --truncate (half the file).
icon.txt (optional, core 7): 32 lines of 32 '#' (ink) / '.' (paper), drawn upright; packed as icon.bin
(128 B, 1 bit, MSB first, 0 = ink, rotated like src/components/icons/*.h for GfxRenderer::drawIcon).
"""
import argparse, hashlib, json, pathlib, zipfile


def icon_bin(text):
    art = [row for row in text.splitlines() if row]
    if len(art) != 32 or any(len(row) != 32 or set(row) - set("#.") for row in art):
        raise SystemExit("icon.txt must be 32 lines of 32 '#' or '.'")
    out = bytearray()
    for r in range(32):  # drawIcon plots bitmap (row r, col c) at screen x = 31 - r, y = c
        for byte in range(4):
            bits = 0
            for c in range(byte * 8, byte * 8 + 8):
                bits = (bits << 1) | (0 if art[c][31 - r] == "#" else 1)
            out.append(bits)
    return bytes(out)


ap = argparse.ArgumentParser()
ap.add_argument("app")
ap.add_argument("outdir")
ap.add_argument("--version")
ap.add_argument("--build", type=int)
ap.add_argument("--sidecar", action="store_true")
ap.add_argument("--tamper-module", action="store_true")
ap.add_argument("--flip-byte", action="store_true")
ap.add_argument("--truncate", action="store_true")
ap.add_argument("--suffix", default="")
a = ap.parse_args()

src = pathlib.Path(__file__).parent / a.app
manifest = json.loads((src / "app.json").read_text())
wasm = (src / manifest.get("entry", "app.wasm")).read_bytes()
manifest["sha256"] = hashlib.sha256(wasm).hexdigest()
if a.version: manifest["version"] = a.version
if a.build: manifest["build"] = a.build
if a.tamper_module:
    wasm = wasm[:-1] + bytes([wasm[-1] ^ 1])  # keep the header valid, change the content

out = pathlib.Path(a.outdir); out.mkdir(parents=True, exist_ok=True)
name = f"{manifest['id']}-{manifest['version']}{a.suffix}.tta"
path = out / name
with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("app.json", json.dumps(manifest, indent=2))
    z.writestr(manifest.get("entry", "app.wasm"), wasm)
    if (src / "icon.txt").exists():
        z.writestr("icon.bin", icon_bin((src / "icon.txt").read_text()))
data = path.read_bytes()
digest = hashlib.sha256(data).hexdigest()
if a.flip_byte:
    mid = len(data) // 2
    path.write_bytes(data[:mid] + bytes([data[mid] ^ 0xFF]) + data[mid + 1:])
if a.truncate:
    path.write_bytes(data[: len(data) // 2])
if a.sidecar:
    (out / (name + ".sha256")).write_text(digest + "\n")
print(f"{path} {path.stat().st_size} B sha256={digest}")
