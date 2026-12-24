#!/usr/bin/env python3
"""Joins the probe's PPM pictures into one PNG: reader/sheet.py OUT.png [--columns N] [--half] A.ppm B.ppm ..."""
import struct, sys, zlib

def read(path):
    data = open(path, "rb").read()
    head, rest = data.split(b"\n", 1)
    _, width, height, _ = head.split()
    return int(width), int(height), rest

def main():
    args = sys.argv[2:]
    half = "--half" in args
    args = [a for a in args if a != "--half"]
    columns = 2
    if "--columns" in args:
        at = args.index("--columns"); columns = int(args[at + 1]); del args[at:at + 2]
    pictures = [read(p) for p in args]
    step = 2 if half else 1
    w, h = pictures[0][0] // step, pictures[0][1] // step
    rows = bytearray()
    for start in range(0, len(pictures), columns):
        line = pictures[start:start + columns]
        for y in range(h):
            rows.append(0)
            for width, _, data in line:
                row = data[y * step * width * 3:(y * step + 1) * width * 3]
                if half:
                    out = bytearray(w * 3)
                    for c in range(3):
                        out[c::3] = row[c::6][:w]
                    row = out
                rows += row
            rows += bytes((columns - len(line)) * w * 3)
    chunk = lambda kind, body: struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    size = struct.pack(">IIBBBBB", w * columns, h * (-(-len(pictures) // columns)), 8, 2, 0, 0, 0)
    open(sys.argv[1], "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", size) + chunk(b"IDAT", zlib.compress(bytes(rows), 6)) + chunk(b"IEND", b""))

main()
