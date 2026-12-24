# Building from source

[Back to README](../README.md)

## Repository layout

| Folder | Description |
| --- | --- |
| `home/` | Desktop app (Windows and Linux) |
| `android/` | Android app |
| `shared/` | Shared lookup, Anki card, OCR, and core management code |
| `cores/` | Core interface between Furoshiki and emulators |
| `station/`, `pcsx2/`, `armsx2/`, `ppsspp/`, `flycast/`, `azahar/`, `vita3k/`, `melonds/` | Emulator forks, cores, and game scripts |
| `xsystem4-upstream/` | System 4 core (xsystem4 with the reading layer) and its game scripts |
| `openbgi/` | BGI core (OpenBGI with the reading layer) and its game scripts |
| `lucifen/` | Lucifen core (shinki-emu-lucifen with the reading layer) and its game scripts. `tools/reader/build-core.sh` needs Rust 1.99 |

## Build steps

All build scripts run on Linux. Each emulator's `tools/reader/env.sh` lists the expected compilers and toolchains; the System 4, BGI and Lucifen cores say theirs at the top of their build scripts.

1. Fetch the submodule both apps need, and those of each emulator you want to build (`pcsx2`, `armsx2`, `melonds`, `xsystem4-upstream`, `openbgi`, and `lucifen` have none):
   ```bash
   git submodule update --init --recursive -- shared/identify/libchdr <folder>
   ```
2. Build its core: `<folder>/tools/reader/build-core-windows.sh`, `build-core-android.sh`, or `build-core.sh` (Linux).
3. Build Furoshiki:
   - **Windows:** `HOME_PUBLIC=1 home/tools/build-windows.sh`, then `HOME_PUBLIC=1 home/tools/package-windows.sh`
   - **Linux:** `HOME_PUBLIC=1 home/tools/build-desktop.sh` (the comments at the top of `home/tools/package-linux.sh` say how to make a package of it)
   - **Android:** `android/tools/build.sh` (it builds every core first)

A package built this way carries the cores you built, beside the program. The released packages are built without cores (`READER_HOME_NO_CORES=1` for the Windows and Linux packages, `-PreaderBundleCores=false` for the APK), and each released core is a zip of its own made with `home/tools/core-zip.py`, which Furoshiki downloads from **Settings › Cores**.
