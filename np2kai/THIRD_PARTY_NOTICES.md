# Third-party notices

The core is Neko Project II kai (`libretro/NP2kai`, commit `1f9d90c`), under the MIT licence
([LICENSE](LICENSE)). It has parts by others, whose licences are in [LICENSES](LICENSES) or at the
head of their files. With them, and with Furoshiki's reading layer (GPL-2.0-or-later), the core is
distributed under the GNU General Public License, version 3.

| Part | Where | Licence |
| --- | --- | --- |
| The i386 processor, by NONAKA Kimihiro and SimK | `i386c/ia32/` | BSD-2-Clause |
| DOSBox's floating point unit | `i386c/ia32/instructions/fpu/` | GPL-2.0-or-later |
| SoftFloat 3e | `i386c/ia32/instructions/fpu/softfloat3/` | BSD-3-Clause |
| MAME's OPL sound | `sound/mame/` | GPL-2.0-or-later |
| ymfm by Aaron Giles, the YM2608's FM and SSG sound | `sound/mamebsd/` | BSD-3-Clause |
| QEMU's Cirrus graphics card | `wab/cirrus_vga.c` | MIT |
| libretro-common | `sdl/libretro/libretro-common/` | MIT |
| MAME's CHD reader (libchdr) | `sdl/libretro/libretro-common/formats/libchdr/` | BSD-3-Clause |
| RetroArch's semaphore | `sdl/libretro/rsemaphore.c` | GPL-3.0-or-later |

Taken out of upstream's code: fmgen by cisc, whose terms do not allow use in commercial software,
and SoftFloat 2c. `sound/opna_ymfm.cpp` plays the FM sound with ymfm in place of fmgen.

The folder also has upstream files that this core does not build, under the licences that LICENSES
names: the Trident graphics card, the LGY-98 network card, and the Windows program with its drivers
for real sound chips.

Its font, `reader/font/font.bmp`, is made of:

- Shinonome (public domain): kanji, kana and half-width letters
- Neko Project II kai's own tables (MIT): the rest of the half-width characters and the frames
- BIZ UDGothic (SIL Open Font License 1.1, `openbgi/fonts/OFL-BIZUDGothic.txt`): NEC's and IBM's characters
