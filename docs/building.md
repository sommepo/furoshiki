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
| `nscripter/` | NScripter core (OnscripterYuri and Ponscripter with the reading layer) and its game scripts. `tools/reader/build-deps.sh` builds its libraries first |
| `siglus/` | Siglus core (siglus_rs with the reading layer) and its game scripts. `tools/reader/build-core.sh` needs Rust 1.99 |
| `np2kai/` | PC-98 core (Neko Project II kai with the reading layer) and its game script |

## Build and test on Linux

You need x86-64 Linux (or WSL on Windows) with `bash`, `curl`, `tar`, and `git`, about 8 GB of free disk space, and 6 GB of free memory. You don't need root access, a game, or a BIOS. Run from the repository root:

```bash
git submodule update --init -- shared/identify/libchdr
home/tools/setup.sh
HOME_PUBLIC=1 home/tools/test.sh
```

`setup.sh` downloads the compiler, Qt, and the libraries it needs into `~/.local/share/flycast-reader`. Set `READER_HOME` to use another folder. `test.sh` builds the shared reader code and runs its tests. Set `READER_JOBS` to change how many files compile at once (8 by default).

To check that game scripts still read the same text after your changes, replay their saved recordings (no game files needed):

```bash
HOME_PUBLIC=1 home/tools/build-desktop.sh reader-replay
python3 tools/replay.py
```

To build the desktop app and run its tests:

```bash
HOME_PUBLIC=1 home/tools/build-desktop.sh
HOME_PUBLIC=1 home/tools/run-desktop.sh reader-home-tests
```

To run the Android app's tests, you also need JDK 21 and an Android SDK with its licenses accepted (no device needed):

```bash
JAVA_HOME=/path/to/jdk-21 ANDROID_HOME=/path/to/android-sdk android/tools/test.sh
```

These steps don't build any cores. To play a game in your build, install a core in **Settings › Cores**, or build one below.

## Build the packages and cores

All build scripts run on Linux. `home/tools/setup.sh` only sets up Linux desktop builds and doesn't download what is needed for Windows, Android, or the cores. Each emulator lists the compilers and toolchains it needs in its `tools/reader/env.sh`, and the System 4, BGI, Lucifen, NScripter, and Siglus cores list theirs at the top of their build scripts.

1. Fetch the submodule both apps need, and those of each emulator you want to build (`pcsx2`, `armsx2`, `melonds`, `xsystem4-upstream`, `openbgi`, `lucifen`, `nscripter`, `siglus`, and `np2kai` have none):
   ```bash
   git submodule update --init --recursive -- shared/identify/libchdr <folder>
   ```
2. Build its core: `<folder>/tools/reader/build-core-windows.sh`, `build-core-android.sh`, or `build-core.sh` (Linux).
3. Build Furoshiki:
   - **Windows:** `HOME_PUBLIC=1 home/tools/build-windows.sh`, then `HOME_PUBLIC=1 home/tools/package-windows.sh`
   - **Linux:** `HOME_PUBLIC=1 home/tools/build-desktop.sh` (the comments at the top of `home/tools/package-linux.sh` say how to make a package of it)
   - **Android:** `android/tools/build.sh` (it builds the consoles' cores first)

A package built this way carries the cores you built, beside the program. The released packages are built without cores (`READER_HOME_NO_CORES=1` for the Windows and Linux packages, `-PreaderBundleCores=false` for the APK), and each released core is a zip of its own made with `home/tools/core-zip.py`, which Furoshiki downloads from **Settings › Cores**.
