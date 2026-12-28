# PCSX2 in Furoshiki

This folder builds [PCSX2](https://github.com/PCSX2/pcsx2) as a PlayStation 2 core for [Furoshiki](https://github.com/sommepo/furoshiki) on Windows
and Linux. Furoshiki shows Japanese game text as words you can look up. There is no separate app
here: download Furoshiki to play.

- [READER.md](READER.md): how the core works, for contributors and their coding agents
- [reader/profiles](reader/profiles): the game scripts, which find the text in each game

## Building

Build the core with `tools/reader/build-core.sh` for Linux and `build-core-windows.sh` for Windows.

## Licence

GPL-3.0-or-later, as PCSX2 ([COPYING.GPLv3](COPYING.GPLv3)). The reading layer is in `reader/`.
