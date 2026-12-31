#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes a floppy disk that starts by itself and shows Japanese, to try the PC-98 core with.

    tools/reader/test-disk.py FILE.hdm

The first line is written to the text screen. The others are drawn on the graphics screen, each
character fetched from the font ROM by its code, as games do. Needs binutils (as, objcopy).
"""

import pathlib
import subprocess
import sys
import tempfile

TEXT = "電源を入れると、古い画面に文字が浮かんだ。"
DRAWN = ["「遺跡の奥で、不思議な石を見つけたんだ」", "彼女は静かに微笑んで、窓の外を眺めていた。", "東京駅で新聞を買った。"]
DISK = 1261568  # 77 cylinders, 2 sides, 8 sectors of 1024 bytes
SECTOR = 1024


def words(text):
    """The characters' JIS codes, the way the text screen has them, with a 0 at the end."""
    codes = []
    for character in text:
        high, low = character.encode("euc-jp")
        codes.append(hex((low & 0x7F) << 8 | high & 0x7F))
    return ",".join(codes + ["0"])


SOURCE = f'''
.code16
.globl _start
_start:
  cli
  mov %cs,%ax
  mov %ax,%ds
  mov %ax,%ss
  mov $0x3f0,%sp
  sti
  mov $0x0c,%ah
  int $0x18
  mov $0x16,%ah
  mov $0xe120,%dx
  int $0x18
  mov $0x42,%ah
  mov $0xc0,%ch
  int $0x18
  mov $0x40,%ah
  int $0x18
  mov $0xa000,%ax
  mov %ax,%es
  mov $(2*80*2+8),%di
  mov $(text-_start),%si
1: lodsw
  test %ax,%ax
  jz 2f
  sub $0x20,%al
  stosw
  or $0x80,%al
  stosw
  jmp 1b
2: mov $0xb,%al
  out %al,$0x68
  mov $(80*200+8),%di
  mov $(g0-_start),%si
  call draw
  mov $(80*230+8),%di
  call draw
  mov $(80*330+8),%di
  call draw
  mov $0xa,%al
  out %al,$0x68
9: hlt
  jmp 9b
draw:
  lodsw
  test %ax,%ax
  jz 8f
  mov %ax,%bx
  mov %ah,%al
  out %al,$0xa1
  mov %bl,%al
  sub $0x20,%al
  out %al,$0xa3
  xor %cx,%cx
5: mov %cl,%al
  or $0x20,%al
  out %al,$0xa5
  in $0xa9,%al
  call put
  mov %cl,%al
  out %al,$0xa5
  in $0xa9,%al
  inc %di
  call put
  add $79,%di
  inc %cx
  cmp $16,%cx
  jne 5b
  sub $(80*16-2),%di
  jmp draw
8: ret
put:
  mov $0xa800,%bx
  mov %bx,%es
  mov %al,%es:(%di)
  mov $0xb000,%bx
  mov %bx,%es
  mov %al,%es:(%di)
  mov $0xb800,%bx
  mov %bx,%es
  mov %al,%es:(%di)
  ret
text: .word {words(TEXT)}
g0: .word {words(DRAWN[0])}
 .word {words(DRAWN[1])}
 .word {words(DRAWN[2])}
'''


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with tempfile.TemporaryDirectory() as folder:
        source, built, code = (pathlib.Path(folder) / name for name in ("disk.s", "disk.o", "disk.bin"))
        source.write_text(SOURCE)
        subprocess.check_call(["as", "--32", "-o", built, source])
        subprocess.check_call(["objcopy", "-O", "binary", "-j", ".text", built, code])
        start = code.read_bytes()
    if len(start) > SECTOR:
        sys.exit("the program does not fit the disk's first sector")
    pathlib.Path(sys.argv[1]).write_bytes(start.ljust(DISK, b"\0"))


if __name__ == "__main__":
    main()
