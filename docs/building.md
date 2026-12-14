# Building from source

[Back to README](../README.md)

## Repository layout

| Folder | Description |
| --- | --- |
| `home/` | Desktop app (Windows and Linux) |
| `android/` | Android app |
| `shared/` | Shared lookup and Anki card code |
| `home/ocr-helper/` | Python OCR helper (`package.sh` builds its zip) |
| `cores/` | Core interface between Furoshiki and emulators |
| `station/`, `pcsx2/`, `armsx2/`, `ppsspp/`, `flycast/`, `azahar/`, `vita3k/`, `melonds/` | Emulator forks, cores, and game scripts |

## Build steps

All build scripts run on Linux. Each emulator's `tools/reader/env.sh` lists the expected compilers and toolchains.

1. Fetch the submodule both apps need, and those of each emulator you want to build (`pcsx2`, `armsx2`, and `melonds` have none):
   ```bash
   git submodule update --init --recursive -- shared/identify/libchdr <folder>
   ```
2. Build its core: `<emulator>/tools/reader/build-core-windows.sh`, `build-core-android.sh`, or `build-core.sh` (Linux).
3. Build Furoshiki:
   - **Windows:** `HOME_PUBLIC=1 home/tools/build-windows.sh`, then `HOME_PUBLIC=1 home/tools/package-windows.sh`
   - **Linux:** `HOME_PUBLIC=1 home/tools/build-desktop.sh` (the comments at the top of `home/tools/package-linux.sh` say how to make a package of it)
   - **Android:** `android/tools/build.sh` (it builds every core first)
