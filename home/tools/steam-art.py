#!/usr/bin/env python3
"""Furoshiki's artwork for Steam's library, for a non-Steam game (the Steam Deck package).

    tools/steam-art.py OUTDIR

Writes the pictures Steam takes from its grid folder for a shortcut, named as install.sh copies
them (<appid> put in front by it): p.png (the library's tile, 600x900), .png (the wide tile,
920x430), _hero.png (the header behind the game's page, 1920x620), _logo.png (the logo over that
header, the mark alone on transparent, 640x640) and _icon.png (256x256). The mark and its colours
are icon/icon.json's default (the maintainer's, 2026-11-30: "the white on indigo logo"), drawn by
tools/icon.py's own code. Plain Python, no libraries.
"""

import json
import pathlib
import struct
import sys
import zlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import importlib.util  # noqa: E402

_spec = importlib.util.spec_from_file_location("icon_tool", pathlib.Path(__file__).with_name("icon.py"))
icon = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(icon)

ROOT = pathlib.Path(__file__).resolve().parent.parent


def write_png(path, width, height, pixels, alpha):
    """pixels: rows of (r, g, b[, a]) tuples."""
    raw = bytearray()
    for row in pixels:
        raw.append(0)
        for p in row:
            raw += bytes(p)
    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)
    head = struct.pack(">IIBBBBB", width, height, 8, 6 if alpha else 2, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
                     + chunk(b"IEND", b""))


def picture(width, height, mark_size, ground, ink, transparent=False):
    cover = icon.coverage(icon_mark, mark_size)
    left = (width - mark_size) // 2
    top = (height - mark_size) // 2
    g, i = icon.rgb(ground), icon.rgb(ink)
    rows = []
    for y in range(height):
        row = []
        inside = top <= y < top + mark_size
        for x in range(width):
            c = cover[y - top][x - left] if inside and left <= x < left + mark_size else 0.0
            if transparent:
                row.append((i[0], i[1], i[2], round(255 * c)))
            else:
                row.append(tuple(round(g[n] + (i[n] - g[n]) * c) for n in range(3)))
        rows.append(row)
    return rows


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = pathlib.Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    table = json.loads((ROOT / "icon" / "icon.json").read_text())
    global icon_mark
    icon_mark = table["mark"]
    colour = next(c for c in table["colours"] if c["key"] == str(table["default"]))
    ground, ink = colour["ground"], colour["ink"]
    made = [
        ("p.png", 600, 900, 420, False),
        (".png", 920, 430, 300, False),
        ("_hero.png", 1920, 620, 440, False),
        ("_logo.png", 640, 640, 640, True),
        ("_icon.png", 256, 256, 256, False),
    ]
    for suffix, width, height, size, transparent in made:
        write_png(out / f"furoshiki{suffix}", width, height, picture(width, height, size, ground, ink, transparent),
                  transparent)
        print(f"steam-art: furoshiki{suffix} {width}x{height}")


if __name__ == "__main__":
    main()
