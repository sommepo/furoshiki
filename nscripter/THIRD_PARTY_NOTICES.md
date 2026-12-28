# Third-party notices

The core has two engines, both under the GNU General Public License, version 2 or later
([COPYING](COPYING)):

- OnscripterYuri (`YuriSizuku/OnscripterYuri`, commit `c8d053c`), made from ONScripter by Ogapee and
  ONScripter-Jh by jh10001.
- Ponscripter (Peter "Haeleth" Jolly and others) in 07th-Mod's version (`07th-mod/ponscripter-fork`,
  commit `ba457e4`), made from ONScripter by Ogapee. It includes the Better String Library by Paul
  Hsieh, under the BSD licence or the GPL.

 The font is BIZ UDGothic, under the SIL Open Font License 1.1
(`openbgi/fonts/OFL-BIZUDGothic.txt`).

The core has these libraries in it, built from the versions that `tools/reader/build-deps.sh` names:

| Library | Licence |
| --- | --- |
| SDL 2, SDL_image, SDL_ttf, SDL_mixer | zlib |
| stb_image, stb_vorbis (in SDL_image and SDL_mixer) | public domain or MIT |
| minimp3 (in SDL_mixer) | CC0-1.0 |
| FreeType | FreeType License |
| Lua 5.4 | MIT |
| bzip2 | its own, BSD style |
| PL_MPEG | MIT |

As a whole the core is under the GPL, version 3, because the libretro host that it is linked with
(`cores/libretro/`) is distributed with cores under that version.
