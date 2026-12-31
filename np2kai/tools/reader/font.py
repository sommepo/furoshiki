#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes the font of the PC-98 core, reader/font/font.bmp, from free fonts:

    tools/reader/font.py SHNMK16.PCF.GZ SHNM8X16R.PCF.GZ GOTHIC.TTF OUT.BMP

- the kanji and the ASCII and kana of eight dots, those of rows 9 and 10 too: the Shinonome font (public domain; Debian's package
  xfonts-shinonome has shnmk16.pcf.gz and shnm8x16r.pcf.gz)
- the other half-width characters of rows 10 and 11, the frames of row 12 and the control characters: the
  tables of Neko Project II kai (font/fontdata.res, MIT)
- NEC's own characters (row 13) and the IBM kanji that NEC took over (rows 89 to 92), which Shinonome
  lacks: BIZ UDGothic (OFL, ../openbgi/fonts), drawn at 16 dots with the system's FreeType

The picture has 2048x2048 dots, black on white: a column of 16 dots for each row of JIS and 16 lines
for each cell of it, with the characters of one byte on the first lines.
"""
import ctypes
import ctypes.util
import gzip
import pathlib
import re
import struct
import sys

WIDTH = 256  # bytes in a line
LINES = 2048


def pcf(path):
    """{code: 16 rows of 16 bits, the leftmost dot the highest} of an X11 font."""
    data = gzip.open(path).read()
    tables = {}
    for i in range(struct.unpack_from("<I", data, 4)[0]):
        kind, _, _, offset = struct.unpack_from("<4I", data, 8 + 16 * i)
        form = struct.unpack_from("<I", data, offset)[0]
        tables[kind] = (form, offset + 4, ">" if form & 4 else "<")
    form, at, order = tables[4]  # metrics
    if form & 0x100:
        count = struct.unpack_from(order + "H", data, at)[0]
        metrics = [tuple(b - 128 for b in data[at + 2 + 5 * i:at + 7 + 5 * i]) for i in range(count)]
    else:
        count = struct.unpack_from(order + "I", data, at)[0]
        metrics = [struct.unpack_from(order + "5h", data, at + 4 + 12 * i) for i in range(count)]
    form, at, order = tables[8]  # bitmaps
    count = struct.unpack_from(order + "I", data, at)[0]
    offsets = struct.unpack_from(order + "%dI" % count, data, at + 4)
    base = at + 4 + 4 * count + 16
    padding, unit = 1 << (form & 3), 1 << ((form >> 4) & 3)
    swapped, low_first = bool(form & 4) != bool(form & 8), not form & 8
    ascent = struct.unpack_from(tables[2][2] + "i", data, tables[2][1] + 8)[0]
    _, at, order = tables[32]  # encodings
    first2, last2, first1, last1, _ = struct.unpack_from(order + "5H", data, at)
    found, place = {}, at + 10
    for high in range(first1, last1 + 1):
        for low in range(first2, last2 + 1):
            glyph = struct.unpack_from(order + "H", data, place)[0]
            place += 2
            if glyph == 0xFFFF:
                continue
            left, right, _, up, down = metrics[glyph]
            wide = right - left
            stride = ((wide + 7) // 8 + padding - 1) // padding * padding
            rows = [0] * 16
            for y in range(up + down):
                row = data[base + offsets[glyph] + y * stride:base + offsets[glyph] + (y + 1) * stride]
                if swapped and unit > 1:
                    row = b"".join(row[k:k + unit][::-1] for k in range(0, len(row), unit))
                if low_first:
                    row = bytes(int("{:08b}".format(b)[::-1], 2) for b in row)
                bits = int.from_bytes(row, "big") >> (8 * stride - wide) if wide else 0
                line, shift = ascent - up + y, 16 - left - wide
                if 0 <= line < 16:
                    rows[line] |= bits << shift if shift >= 0 else bits >> -shift
            found[high << 8 | low] = rows
    return found


class Outline:
    """An outline font's characters at 16 dots, in black and white. The offsets are those of FreeType's
    FT_FaceRec and FT_GlyphSlotRec on a 64-bit computer."""

    def __init__(self, path):
        self.ft = ctypes.CDLL(ctypes.util.find_library("freetype"))
        library, self.face = ctypes.c_void_p(), ctypes.c_void_p()
        self.ft.FT_Init_FreeType(ctypes.byref(library))
        if self.ft.FT_New_Face(library, str(path).encode(), ctypes.c_long(0), ctypes.byref(self.face)):
            sys.exit(f"{path}: not a font")
        self.ft.FT_Set_Pixel_Sizes(self.face, 0, 16)

    def rows(self, char):
        load = 0x4 | 2 << 16  # render, for black and white
        if not self.ft.FT_Get_Char_Index(self.face, ctypes.c_ulong(ord(char))) or \
                self.ft.FT_Load_Char(self.face, ctypes.c_ulong(ord(char)), load):
            return None
        slot = ctypes.c_uint64.from_address(self.face.value + 152).value
        high, wide, pitch = struct.unpack("<IIi", ctypes.string_at(slot + 152, 12))
        bits = ctypes.c_uint64.from_address(slot + 168).value
        left, top = struct.unpack("<ii", ctypes.string_at(slot + 192, 8))
        rows = [0] * 16
        for y in range(high):
            row = int.from_bytes(ctypes.string_at(bits + y * pitch, pitch), "big") >> (8 * pitch - wide)
            line, shift = 14 - top + y, 16 - left - wide
            if 0 <= line < 16:
                rows[line] |= (row << shift if shift >= 0 else row >> -shift) & 0xFFFF
        return rows


def table(name):
    """One of the byte tables of font/fontdata.res."""
    text = (pathlib.Path(__file__).resolve().parents[2] / "font/fontdata.res").read_text("utf-8", "replace")
    body = re.search(r"\b" + name + r"\[[^]]*\]\s*=\s*\{(.*?)\};", text, re.S).group(1)
    body = re.sub(r"/\*.*?\*/|//[^\n]*", "", body, flags=re.S)
    return bytes(int(value, 16) for value in re.findall(r"0x([0-9a-fA-F]{2})", body))


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    kanji, ascii_kana, outline = pcf(sys.argv[1]), pcf(sys.argv[2]), Outline(sys.argv[3])
    ink = bytearray(WIDTH * LINES)

    def put(column, cell, y, value):
        ink[(cell * 16 + y) * WIDTH + column] = value

    controls = table("fontdata_16")
    for part, first in enumerate((0x00, 0x80, 0xE0)):
        for i in range(32 * 16):
            put(first + i // 16, 0, i % 16, controls[part * 32 * 16 + i])
    for code, rows in ascii_kana.items():
        if 0x20 < code < 0x7F or 0xA0 < code < 0xE0:
            for y, row in enumerate(rows):
                put(code, 0, y, row >> 8)
    for code, rows in kanji.items():
        for y, row in enumerate(rows):
            put(((code >> 8) - 0x20) * 2, code & 0x7F, y, row >> 8)
            put(((code >> 8) - 0x20) * 2 + 1, code & 0x7F, y, row & 0xFF)
    for row, name in ((9, "fontdata_29"), (10, "fontdata_2a"), (11, "fontdata_2b")):
        for i, value in enumerate(table(name)):
            put(row * 2, 0x21 + i // 16, i % 16, value)
    for code, rows in ascii_kana.items():  # rows 9 and 10 hold the characters of one byte again
        if 0x20 < code < 0x7F or 0xA0 < code < 0xE0:
            row, cell = (9, code) if code < 0x80 else (10, code - 0x80)
            for y, value in enumerate(rows):
                put(row * 2, cell, y, value >> 8)
    for i, value in enumerate(table("fontdata_2c")):
        put(12 * 2 + i % 2, 0x24 + i // 32, i % 32 // 2, value)
    drawn = 0
    for row in (13, 89, 90, 91, 92):
        for cell in range(1, 95):
            lead = (row - 1) // 2 + (0x81 if row < 63 else 0xC1)
            trail = cell + (0x9E if row % 2 == 0 else 0x3F if cell < 64 else 0x40)
            try:
                rows = outline.rows(bytes((lead, trail)).decode("cp932"))
            except UnicodeDecodeError:
                continue
            for y, value in enumerate(rows or ()):
                put(row * 2, 0x20 + cell, y, value >> 8)
                put(row * 2 + 1, 0x20 + cell, y, value & 0xFF)
            drawn += rows is not None
    data = b"".join(bytes(255 - b for b in ink[y * WIDTH:(y + 1) * WIDTH]) for y in range(LINES - 1, -1, -1))
    offset = 14 + 40 + 8
    head = b"BM" + struct.pack("<IHHI", offset + len(data), 0, 0, offset)
    head += struct.pack("<IiiHHIIiiII", 40, WIDTH * 8, LINES, 1, 1, 0, len(data), 0, 0, 2, 2)
    pathlib.Path(sys.argv[4]).write_bytes(head + bytes(4) + b"\xff\xff\xff\0" + data)
    print(f"{len(kanji)} characters of Shinonome, {drawn} of the outline font")


if __name__ == "__main__":
    main()
