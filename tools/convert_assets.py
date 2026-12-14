#!/usr/bin/env python3
"""Convert the original 2001 art (PCX/BMP without extensions, colour-keyed)
into PNG files with real alpha for the SDL3 build.

    python3 tools/convert_assets.py        # needs Pillow
"""
from pathlib import Path
from PIL import Image

root = Path(__file__).resolve().parent.parent
src, dst = root / "legacy" / "Data", root / "assets"
dst.mkdir(exist_ok=True)


def load(name):
    with open(src / name, "rb") as f:
        im = Image.open(f)
        im.load()
    return im.convert("RGB")


# Opaque images: black is simply black.
load("BACK").save(dst / "table.png", optimize=True)
load("INTRO").save(dst / "intro.png", optimize=True)
load("Pong").save(dst / "paddle.png", optimize=True)

# Font: green on black -> white glyphs, alpha taken from the green channel,
# so the game can tint text in any colour.
g = load("FONT").split()[1]
Image.merge("RGBA", (g.point(lambda v: 255), g.point(lambda v: 255),
                     g.point(lambda v: 255), g)).save(dst / "font.png", optimize=True)

# Ball: the old colour key was bright green (0x29f600).
ball = load("BALL").convert("RGBA")
px = ball.load()
for y in range(ball.height):
    for x in range(ball.width):
        r, gg, b, _ = px[x, y]
        if gg > 150 and r < 120 and b < 120:
            px[x, y] = (0, 0, 0, 0)
ball.save(dst / "ball.png", optimize=True)
print("wrote", ", ".join(sorted(p.name for p in dst.glob("*.png"))))
