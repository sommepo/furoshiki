# Flycast in Furoshiki

This folder builds [Flycast](https://github.com/flyinghead/flycast) as a Dreamcast core for [Furoshiki](https://github.com/sommepo/furoshiki), which
shows Japanese game text as words you can look up. There is no separate app here: download
Furoshiki to play.

- [AGENTS.md](AGENTS.md): how the core works, for contributors and their coding agents
- [reader/profiles](reader/profiles): the game scripts, which find the text in each game

## Building

Build the core with `tools/reader/build-core.sh` for Linux, `build-core-windows.sh` for Windows and `build-core-android.sh` for Android.

## Licence

Flycast's [LICENSE](LICENSE), the text of the GPL version 2 with no version named; its files say
"version 2 or (at your option) any later version" or name no licence, and one
(`core/achievements/achievements.cpp`, DuckStation's) is "GPL-3.0 OR CC-BY-NC-ND-4.0". This fork
is distributed under the GPL version 3: Furoshiki's `NOTICES.md`, "Flycast under version 3".
