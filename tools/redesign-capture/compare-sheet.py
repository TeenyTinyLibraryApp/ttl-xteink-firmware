#!/usr/bin/env python3
"""compare-sheet.py <top.png> <bottom.png> <out.png> [top-label] [bottom-label]
Stacks two contact sheets vertically at the same width, each under a bold title, so the
pair stays readable on a phone (scroll down instead of zooming out)."""
import sys
from PIL import Image, ImageDraw, ImageFont
top, bottom, out = sys.argv[1:4]
lt = sys.argv[4] if len(sys.argv) > 4 else "Current v0.20.6"
lb = sys.argv[5] if len(sys.argv) > 5 else "Redesign UI (simulator, X4)"
W, LAB = 1440, 70
try:
    F = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 44)
except Exception:
    F = ImageFont.load_default()
def fit(p):
    im = Image.open(p).convert("RGB")
    return im.resize((W, round(im.height * W / im.width)), Image.LANCZOS)
a, b = fit(top), fit(bottom)
S = Image.new("RGB", (W, LAB * 2 + a.height + b.height + 20), "white")
D = ImageDraw.Draw(S)
D.text((16, 12), lt, fill="black", font=F)
S.paste(a, (0, LAB))
y = LAB + a.height + 20
D.text((16, y + 12), lb, fill="black", font=F)
S.paste(b, (0, y + LAB))
S.save(out)
print(out, S.size)
