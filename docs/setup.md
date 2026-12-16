# Setup and installation

[Back to README](../README.md)

## Download

Release **0.7.0** includes Windows, Android, Linux, and the Steam Deck:

| File | Platform | Notes |
| --- | --- | --- |
| [Furoshiki-0.7.0-windows.zip](../../../releases/download/v0.7.0/Furoshiki-0.7.0-windows.zip) | Windows 10/11 (64-bit) | Extract anywhere and run `Furoshiki.exe`. |
| [Furoshiki-0.7.0-linux.tar.gz](../../../releases/download/v0.7.0/Furoshiki-0.7.0-linux.tar.gz) | Linux (64-bit, glibc 2.38+) | Extract anywhere and run `Furoshiki/reader-home`. Requires X11 or Xwayland, OpenGL and Vulkan drivers, and a Japanese font. |
| [Furoshiki-0.7.0-steamdeck.tar.gz](../../../releases/download/v0.7.0/Furoshiki-0.7.0-steamdeck.tar.gz) | Steam Deck (SteamOS 3) | In Desktop Mode, extract into your home folder and run `Furoshiki/install.sh`: it adds Furoshiki to Steam with its artwork. See [the Steam Deck](#the-steam-deck). |
| [Furoshiki-0.7.0-android.apk](../../../releases/download/v0.7.0/Furoshiki-0.7.0-android.apk) | Android 10+ (arm64) | Sideload the APK and allow installs from your browser or file manager when prompted. |

- **Cores:** The packages come without emulator cores. Furoshiki downloads the ones your games need during setup, or later from **Settings › Cores**, so the first setup needs an internet connection. A core can also be installed there from a file (*From file…*).
- **Windows dependencies:** The PS2 and Vita cores require the [Microsoft Visual C++ Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe). The dictionary popup uses Microsoft WebView2 (preinstalled on Windows 11 and updated Windows 10; falls back to a simpler popup if absent).
- **Linux:** Settings, dictionaries, saves, and BIOS files live in `~/.local/share/Furoshiki` (place console BIOS files under `program/consoles/<console>/system`).

No games, BIOS, or firmware files are included. Supply your own dumps along with the system files below.

## Setting up on Windows (and Linux)

1. Launch `Furoshiki.exe` (or `Furoshiki/reader-home` on Linux). Because the Windows binary isn't code-signed, Windows SmartScreen may warn you (*More info* › *Run anyway*). First launch opens a 4-step Setup wizard: game folders, cores, dictionaries, and Anki (all steps can be skipped and revisited later under Settings › About › Setup).
2. Point Furoshiki to your game folders, or add them later via **Add game** at the end of the shelf › *Furoshiki script*.
3. Download the cores your games need. The step lists them with their total download size. *Choose cores…* opens Settings › Cores, where you can pick others or install one from a file, and *Not now* leaves it for later (starting a game whose core is not installed offers to open Settings › Cores). Place required BIOS or firmware files in the folders below, or choose a folder of your own for a console under Settings › Cores › the console › *System files* › *Choose folder…*.
4. Download [Jitendex](https://jitendex.org) (39 MB) automatically or import your own Yomitan `.zip` dictionaries (individual files or a whole folder). At least one dictionary is required for lookups; manage them anytime under Settings › Dictionaries.
5. For optional Anki mining, open Anki with [AnkiConnect](https://ankiweb.net/shared/info/2055492159) installed. Furoshiki selects your mining deck (or first non-Default deck) and its primary note type, mapping recognized field names automatically. Adjust anytime under Settings › Anki › Anki setup.
6. Install game scripts under Settings › Game scripts (or from the in-game Quick menu with `F1` or right-click › *Game scripts…*), then restart the game.

<p align="center"><img src="../home/publish/media/dictionaries-import.gif" width="760" alt="Importing a folder of 12 Yomitan dictionaries in Settings › Dictionaries on the desktop in the Nocturne theme, showing live progress and the summary list"></p>

| Console | Required files | Folder in `%LOCALAPPDATA%\Furoshiki` (or `~/.local/share/Furoshiki`) |
| --- | --- | --- |
| PlayStation | BIOS (e.g. `SCPH-5500.bin`) | `program/consoles/ps1/system` |
| PlayStation 2 | BIOS | `program/consoles/ps2/system` |
| PSP | None | — |
| Dreamcast | None (`dc_boot.bin` optional) | `program/consoles/dc/system/dc` |
| Nintendo 3DS | Decrypted games (`aes_keys.txt` only if required by a game) | `program/consoles/3ds/system` |
| PS Vita | Firmware (`PSP2UPDAT.PUP`, plus `PSVUPDAT.PUP` if available) | `program/consoles/psvita/system` |
| System 4, BGI | None (the game's installed folder is all they need) | Not needed |

## The Steam Deck

1. In Desktop Mode, extract `Furoshiki-0.7.0-steamdeck.tar.gz` into your home folder (for example `~/Applications`) and, with Steam running, run `Furoshiki/install.sh`. It adds Furoshiki to the desktop's menu and to Steam's library with its artwork. It needs no password and changes nothing of SteamOS.
2. Back in Game Mode, start Furoshiki from the library (under Non-Steam). Leave Steam's controller layout as it is: Furoshiki reads the back grips and the trackpads itself.
3. Set it up as on Linux (above). Game folders can be on the SD card (`/run/media/...`). Desktop Mode is easier for the first setup, as the file chooser wants a keyboard.

Controls: the right trackpad moves the pointer and a firm press clicks; the left trackpad scrolls. L4 pauses the game, L5 the reading timer, R4 opens the Game menu and R5 the backlog (Settings › Controls › Button mapping). For Anki, install Anki from Discover and add AnkiConnect (code 2055492159) once in Desktop Mode; in Game Mode Furoshiki then opens Anki in the background and closes it when you quit (`FUROSHIKI_DECK_ANKI=0 %command%` in Steam's launch options turns that off). For larger menus and popup: `FUROSHIKI_DECK_SCALE=1.25 %command%`. See the [Steam Deck setup guide](steam-deck.md) for the full walkthrough.

## Setting up on Android

1. Install the APK, open Furoshiki, and grant *Allow file access* so it can scan your games.
2. Choose *Add games folder* during Setup (a top-level `Games` folder on internal storage or SD card is detected automatically).
3. Download the cores your games need when Setup offers them, or choose *Not now* and get them later under Settings › Cores. The app comes without cores.
4. Place BIOS/firmware files in `Games/BIOS/PS1`, `Games/BIOS/PS2`, and `Games/BIOS/Vita` (other consoles don't need them). A `BIOS` folder a few levels inside a games folder is found too, such as `Furoshiki/Games/BIOS/PS1`. To use another folder, open Settings › Cores › the core › *BIOS folder* (*Firmware folder* for the Vita) and choose it.
5. Place Yomitan `.zip` dictionaries in `Games/Dictionaries`; they're imported on the next launch.
6. Install [AnkiDroid](https://github.com/ankidroid/Anki-Android) for Anki mining. Furoshiki requests permission once and auto-configures your mining deck and note type just like Windows.

Supported game scripts and box art are downloaded automatically once games are found. You can see each game's script, names, and box art under Settings › Game scripts.

## Sharing statistics across devices

Furoshiki can combine your reading history across Windows, Linux, and Android through any folder you keep in sync yourself (such as [Syncthing](https://syncthing.net/), a network share, or a cloud folder):

1. Create a synced folder (for example `Furoshiki-Stats`) with Syncthing or your preferred sync tool across your devices.
2. On each device, point Furoshiki to that folder under **Settings › Statistics › Statistics folder** (or place it at `<shared folder>/stats`).

Each device writes only its own JSON file (`<device-id>.json`) and reads every other device's file to merge totals, streaks, and daily activity, so sync tools never hit file-merge conflicts. Your daily, weekly, monthly, and yearly goals are shared in `goals.json` (newest written wins).

## Reporting a problem

When something goes wrong (a black screen, a game that won't start, a crash), open **Settings › About › Share log** right after it happens and attach the file to your report:

- **Android:** the share sheet opens with the log as a text file. Send it to Discord, email, or save it.
- **Windows, Linux, and the Steam Deck:** the log is saved to your Downloads folder as `furoshiki-log-<date>-<time>.txt`, copied so you can paste it straight into Discord or a GitHub issue, and shown in its folder.

The log has Furoshiki's version, your device and system, which BIOS files Furoshiki found, the kinds of game files in each console folder (not the games' names), and what Furoshiki and the emulator wrote during the last runs. Passwords, tokens, and keys you entered in Furoshiki are taken out. Read it before you send it if you want to check.
