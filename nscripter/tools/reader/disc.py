#!/usr/bin/env python3
"""Lists or unpacks the files on a raw CD image (.bin, .img), for games that are on a disc with music.

    disc.py IMAGE SECTOR FIRST LBA [OUT-FOLDER]

SECTOR is the image's sector size (2352, 2336 or 2048). FIRST is the sector of the image where the data
track begins, and LBA is the address that the disc gives that sector: both 0 where the data comes first.
The .cue or .ccd beside the image has the numbers. Names are Joliet's, or Shift_JIS where there are none.
The music tracks: docs/cores.md of the published repository, "Adding supported PC games".
"""
import mmap
import os
import struct
import sys

if len(sys.argv) < 5: sys.exit(__doc__)
image, size, first, lba0 = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
out = sys.argv[5] if len(sys.argv) > 5 else None
f = open(image, 'rb'); m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
def sector(lba):
    at = (lba - lba0 + first) * size
    if at < 0 or at + size > len(m): raise ValueError('sector %d is outside the image' % lba)
    if size == 2352: skip = 16 if m[at + 15] == 1 else 24
    elif size == 2336: skip = 8
    else: skip = 0
    return m[at + skip:at + skip + 2048]
def data(lba, length):
    return b''.join(sector(lba + i) for i in range((length + 2047) // 2048))[:length]
roots = {}
for i in range(16, 32):
    d = sector(lba0 + i)
    if d[1:6] != b'CD001': print('no descriptor at', i, d[:16]); break
    if d[0] in (1, 2): roots[d[0]] = d
    if d[0] == 255: break
kind = 2 if 2 in roots and roots[2][88:91] in (b'%/@', b'%/C', b'%/E') else 1
print('volume', roots[1][40:72], 'joliet' if kind == 2 else 'iso')
def walk(lba, length, path, depth=0):
    if depth > 12: return
    d = data(lba, length); at = 0
    while at < len(d):
        n = d[at]
        if n == 0: at = (at // 2048 + 1) * 2048; continue
        r = d[at:at + n]; at += n
        name = r[33:33 + r[32]]
        if name in (b'\0', b'\1'): continue
        name = name.decode('utf-16-be' if kind == 2 else 'cp932', 'replace').split(';')[0]
        if '/' in name or name in ('.', '..', ''): continue
        e, l = struct.unpack_from('<I', r, 2)[0], struct.unpack_from('<I', r, 10)[0]
        p = path + '/' + name
        if r[25] & 2: walk(e, l, p, depth + 1)
        else:
            print(l, p)
            if out:
                t = out + p; os.makedirs(os.path.dirname(t), exist_ok=True)
                with open(t, 'wb') as o:
                    for i in range((l + 2047) // 2048): o.write(sector(e + i)[:max(0, min(2048, l - i * 2048))])
r = roots[kind][156:190]
walk(struct.unpack_from('<I', r, 2)[0], struct.unpack_from('<I', r, 10)[0], '')
