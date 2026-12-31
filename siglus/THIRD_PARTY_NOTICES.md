# Third-party notices

The core is siglus_rs (`xmoezzz/siglus_rs`, commit `db56ecd`), under the Mozilla Public License 2.0
([LICENSE-MPL-2.0](LICENSE-MPL-2.0)), whose section 3.3 lets it be part of a work under the GPL. Our
changes to its files are under the same licence. Only the parts that the core is built from are published here.

- `crates/na_wmv_player`, the decoder of Windows Media films, follows FFmpeg's `vc1.c`, `wmadec.c` and
  `wmaprodec.c` and has tables from `vc1_vlc_data.h`. FFmpeg's code is under the LGPL, version 2.1 or later.
- `crates/theora-rs`, the decoder of the engine's `.omv` films, is a translation of Xiph.Org's
  libtheora (BSD-3-Clause).
- `vendor/eluna_rs`, which draws moving characters, is under the MPL 2.0.

It has Rust libraries in it, all under licences that go with the GPL, version 3: MIT, Apache-2.0,
BSD-2-Clause, BSD-3-Clause, ISC, Zlib, 0BSD, Unlicense, MPL-2.0, Unicode-3.0 and CDLA-Permissive-2.0. A
core's zip lists them in `licenses/LIBRARIES-RUST.txt`. The list for a platform, from the lock file:

    cargo tree -p reader-siglus --target <triple> -e normal --prefix none -f '{p} {l}'

The font for games that have none of their own is BIZ UDGothic, under the SIL Open Font License 1.1
(`openbgi/fonts/OFL-BIZUDGothic.txt`). The font that siglus_rs has in this place, MS PGothic, belongs to
Microsoft and was left out.

As a whole the core is under the GPL, version 3, because the libretro host that it is linked with
(`cores/libretro/`) is distributed with cores under that version.
