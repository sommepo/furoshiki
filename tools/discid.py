#!/usr/bin/env python3
"""tools/discid.py IMAGE: the console and ID a disc image says it is (PSP, PS2, PlayStation,
Dreamcast), read from its first 256 MB without unpacking it; a .zip is read from inside (its
largest file). Run it under a memory cap (docs/adding-a-game.md, step 2).

tools/discid.py --list IMAGE.iso: the files of a plain ISO 9660 image (a PS2 DVD, a PSP UMD), unpacked
(a .zip is read but slowly, as the zip is unpacked up to each directory), with each
one's size in bytes and first sector, to see what a game is made of (its archives, its script
files) without taking the files out. A dual-layer disc's second layer has a directory of its own that the
first does not list; a CD image of 2352-byte sectors (.bin) is not read."""
import re, sys, zipfile
PAT = [
    ("PSP UMD_DATA.BIN", re.compile(rb"([A-Z]{4}-\d{5})\|[0-9A-F]{16}\|")),
    ("PS2 SYSTEM.CNF BOOT2", re.compile(rb"BOOT2\s*=\s*cdrom0:\\?([A-Z]{4}[_-]\d{3}\.\d{2})")),
    ("PS1 SYSTEM.CNF BOOT", re.compile(rb"BOOT\s*=\s*cdrom:\\?([A-Z]{4}[_-]\d{3}\.\d{2})")),
    ("Dreamcast IP.BIN", re.compile(rb"SEGA SEGAKATANA .{48}(.{10})", re.S)),
]


def open_image(path):
    if path.lower().endswith(".zip"):
        z = zipfile.ZipFile(path)
        return z.open(max(z.infolist(), key=lambda i: i.file_size))
    return open(path, "rb")


def list_files(f):
    def sector(n, count=1):
        f.seek(n * 2048)
        return f.read(count * 2048)
    pvd = sector(16)
    if pvd[1:6] != b"CD001":
        sys.exit("not a plain ISO 9660 image")
    seen = set()

    def walk(record, prefix):
        lba, size = int.from_bytes(record[2:6], "little"), int.from_bytes(record[10:14], "little")
        if lba in seen:
            return
        seen.add(lba)
        data, at = sector(lba, (size + 2047) // 2048), 0
        while at < size:
            length = data[at]
            if length == 0:  # records do not cross a sector: go on at the next one
                at = (at // 2048 + 1) * 2048
                continue
            entry = data[at:at + length]
            name = entry[33:33 + entry[32]]
            at += length
            if name in (b"\0", b"\1"):
                continue
            name = name.decode("ascii", "replace").split(";")[0]
            if entry[25] & 2:
                walk(entry, prefix + name + "/")
            else:
                print(f"{int.from_bytes(entry[10:14], 'little'):>12} {int.from_bytes(entry[2:6], 'little'):>9}  {prefix}{name}")

    print(f"{'bytes':>12} {'sector':>9}  file")
    walk(pvd[156:190], "/")


if sys.argv[1:2] == ["--list"]:
    list_files(open_image(sys.argv[2]))
    sys.exit(0)
path = sys.argv[1]
if path.lower().endswith(".zip"):
    z = zipfile.ZipFile(path)
    f = z.open(max(z.infolist(), key=lambda i: i.file_size))
else:
    f = open(path, "rb")
tail, seen = b"", 0
while seen < (256 << 20):
    block = f.read(4 << 20)
    if not block:
        break
    data, seen = tail + block, seen + len(block)
    for what, pat in PAT:
        m = pat.search(data)
        if m:
            print(what, m.group(1).decode("ascii", "replace").strip())
            sys.exit(0)
    tail = data[-4096:]
print("no ID found: a compressed image (CHD), or another console")
sys.exit(1)
