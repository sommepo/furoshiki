#!/usr/bin/env python3
"""Makes the app's icon files from one square picture on a plain ground.

    tools/reader/icon.py MASTER.png OUT_DIR

MASTER is the picture as it is to look, 1024 pixels or more, its ground one colour to the
edges. OUT_DIR gets what the builds take: app.ico and app.png (the Windows program and the
desktop window). The builds take the set in private/icon when there is one and the
committed one otherwise (docs/reader/icon.md). Needs Pillow.
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

ICO_SIZES = [16, 24, 32, 48, 64, 128, 256]


def shaped(picture, size):
    """The picture at this size with rounded corners."""
    out = picture.resize((size, size), Image.LANCZOS).convert("RGBA")
    mask = Image.new("L", (size * 4, size * 4), 0)
    draw = ImageDraw.Draw(mask)
    edge = size * 4 - 1
    draw.rounded_rectangle([0, 0, edge, edge], radius=size * 4 * 0.18, fill=255)
    out.putalpha(mask.resize((size, size), Image.LANCZOS))
    return out


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    master = Image.open(sys.argv[1]).convert("RGB")
    if master.width != master.height or master.width < 1024:
        sys.exit("the picture has to be square, 1024 pixels or more")
    out = Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)

    shaped(master, 256).save(out / "app.png")
    shaped(master, 256).save(out / "app.ico", sizes=[(s, s) for s in ICO_SIZES])


if __name__ == "__main__":
    main()
