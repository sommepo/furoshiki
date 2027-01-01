# Setup and installation

[Back to README](../README.md)

## Download

Release **0.8.2** includes Windows, Android, Linux, and the Steam Deck:

| File | Platform | Notes |
| --- | --- | --- |
| [Furoshiki-0.8.2-windows.zip](../../../releases/download/v0.8.2/Furoshiki-0.8.2-windows.zip) | Windows 10/11 (64-bit) | Extract anywhere and run `Furoshiki.exe`. |
| [Furoshiki-0.8.2-linux.tar.gz](../../../releases/download/v0.8.2/Furoshiki-0.8.2-linux.tar.gz) | Linux (64-bit, glibc 2.38+) | Extract anywhere and run `Furoshiki/reader-home`. Needs X11 or Xwayland, OpenGL and Vulkan drivers, and a Japanese font. |
| [Furoshiki-0.8.2-steamdeck.tar.gz](../../../releases/download/v0.8.2/Furoshiki-0.8.2-steamdeck.tar.gz) | Steam Deck (SteamOS 3) | In Desktop Mode, extract into your home folder and run `Furoshiki/install.sh` to add Furoshiki to Steam with its artwork. See [the Steam Deck](#the-steam-deck). |
| [Furoshiki-0.8.2-android.apk](../../../releases/download/v0.8.2/Furoshiki-0.8.2-android.apk) | Android 11+ (arm64) | Sideload the APK and allow installs from your browser or file manager when prompted. |

- **Cores:** Packages ship without emulator cores. Furoshiki downloads the ones your games need during Setup, or later from **Settings › Cores**, so first setup needs an internet connection. You can also install a core from a local `.zip` file (*From file…*).
- **Windows dependencies:** The PS2 and PS Vita cores need the [Microsoft Visual C++ Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe). The dictionary popup uses Microsoft WebView2 (preinstalled on Windows 11 and updated Windows 10; falls back to a simpler popup if missing).
- **Linux:** Settings, dictionaries, saves, and BIOS files live in `~/.local/share/Furoshiki`.

No games, BIOS, or firmware files are included. Supply your own dumps and the system files below.

## Scoop (Windows)

Furoshiki has its own [Scoop](https://scoop.sh) bucket. Adding a bucket needs Git, so install Git first if Scoop doesn't have it yet:

```powershell
scoop install git
scoop bucket add furoshiki https://github.com/sommepo/scoop-furoshiki
scoop install furoshiki/furoshiki
```

To update later:

```powershell
scoop update furoshiki
```

Settings, dictionaries, cores, and saves live in `%LOCALAPPDATA%\Furoshiki`, outside Scoop's folder, so updating keeps everything.

## Updating Furoshiki

Furoshiki checks for new releases and lets you know when one is out. Open **Settings › About › Check for updates**:

- **Android:** Downloads and installs the update in-app.
- **Windows and Linux:** Opens the release download page in your browser so you can download the new archive and extract it over the old folder (your data stays in `%LOCALAPPDATA%\Furoshiki` or `~/.local/share/Furoshiki`).
- **Windows (Scoop):** Run `scoop update furoshiki`.

## Setting up on Windows and Linux

1. Launch `Furoshiki.exe` (or `Furoshiki/reader-home` on Linux). Because the Windows binary isn't code-signed, Windows SmartScreen may warn you (*More info* › *Run anyway*). First launch opens a 4-step **Setup** wizard (game folders, cores, dictionaries, and Anki). You can skip any step and return later under **Settings › About › Setup**.
2. Point Furoshiki to your game folders, or add them later by opening **Add game** at the end of the shelf and choosing *Open a game file or folder*.
3. Download the cores your games need. Setup lists them with their total download size. **Choose cores…** opens **Settings › Cores** (press `Esc` to return to Setup), and **Not now** leaves it for later (starting a game whose core isn't installed offers to open **Settings › Cores**). Place any required BIOS or firmware files in the folders below, or choose your own folder under **Settings › Cores** › the console › *System files* › *Choose folder…*.
4. Download the recommended dictionaries (JMdict, KANJIDIC, and Jiten word frequency; free, about 24 MB) or import your own Yomitan `.zip` files (individual files or a whole folder). You can finish Setup while they download; the Library shows a progress bar at the bottom-left. Manage dictionaries anytime under **Settings › Dictionaries**.
5. For optional Anki cards, open Anki with [AnkiConnect](https://ankiweb.net/shared/info/2055492159) (`2055492159`) and choose **Anki setup** (see [Anki cards and Lookup records](anki.md)).
6. Install game scripts under **Settings › Game scripts**, then restart the game.

<p align="center"><img src="../home/publish/media/dictionaries-import.gif" width="760" alt="Importing a folder of 12 Yomitan dictionaries in Settings › Dictionaries on the desktop in the Nocturne theme, showing live progress and the summary list"></p>

| Console | Required files | Folder in `%LOCALAPPDATA%\Furoshiki` (or `~/.local/share/Furoshiki`) |
| --- | --- | --- |
| PlayStation | BIOS (for example `SCPH-5500.bin`) | `program/consoles/ps1/system` |
| PlayStation 2 | BIOS | `program/consoles/ps2/system` |
| PSP | None | Not needed |
| Dreamcast | None (`dc_boot.bin` optional) | `program/consoles/dc/system/dc` |
| Nintendo 3DS | Decrypted games (`aes_keys.txt` only if a game needs it) | `program/consoles/3ds/system` |
| PS Vita | Firmware (`PSP2UPDAT.PUP`, plus `PSVUPDAT.PUP` if available) | `program/consoles/psvita/system` |
| NEC PC-98 | None for most games (`bios.rom` for some older N88-BASIC games; [BIOS, font, and drum sounds](cores.md#pc-98-games)) | `program/consoles/pc98/system/np2kai` (or `BIOS/PC98` in your games folder for `bios.rom` and drum sounds) |
| System 4, BGI, Lucifen, NScripter, Siglus | None (the game's installed folder is all they need) | Not needed |

For save locations, save states, and 3DS save migration, see [Game saves and save states](saves.md).

## The Steam Deck

1. In Desktop Mode, extract `Furoshiki-0.8.2-steamdeck.tar.gz` into your home folder (for example `~/Applications`) and, with Steam running, run `Furoshiki/install.sh`. It adds Furoshiki to the desktop menu and to Steam's Non-Steam library with its artwork, without a password or changes to SteamOS.
2. Back in Game Mode, start Furoshiki from Steam. Leave Steam's controller layout on the default Gamepad template so Furoshiki can read the back grips and trackpads directly.
3. Follow the Linux steps above. Game folders can live on the microSD card (`/run/media/...`). Desktop Mode is easiest for first setup because folder pickers use a keyboard.

Controls: the right trackpad moves the pointer (firm press clicks) and the left trackpad scrolls. `L4` pauses the game, `L5` pauses stats, `R4` opens the Game menu, and `R5` opens the backlog (**Settings › Controls › Button mapping**). See the [Steam Deck setup guide](steam-deck.md) for AnkiConnect in Game Mode, launch options, and full setup details.

## Setting up on Android

1. Install the APK, open Furoshiki, and grant *Allow file access* so it can scan your games.
2. Choose *Add games folder* during Setup (a top-level `Games` folder on internal storage or SD card is found automatically).
3. Download the cores your games need when Setup offers them, or choose *Not now* and get them later under **Settings › Cores**.
4. Place BIOS or firmware files in `Games/BIOS/PS1`, `Games/BIOS/PS2`, and `Games/BIOS/Vita`, and `Games/BIOS/PC98` for older PC-98 games that start through N88-BASIC (most PC-98 games and other consoles don't need them; see [PC-98 games](cores.md#pc-98-games)). A `BIOS` folder inside a games folder is found too, such as `Furoshiki/Games/BIOS/PS1`. To use another folder for PlayStation, PS2, or Vita, open **Settings › Cores** › the core › *BIOS folder* (*Firmware folder* for the Vita).
5. Download the recommended dictionaries (JMdict, KANJIDIC, and Jiten word frequency; about 24 MB) during Setup, or place Yomitan `.zip` files in `Games/Dictionaries` so they're imported on the next launch.
6. For optional Anki cards, install [AnkiDroid](https://github.com/ankidroid/Anki-Android) or connect to desktop AnkiConnect under **Settings › Anki › Anki setup** (see [Anki cards and Lookup records](anki.md)).

Supported game scripts and box art download automatically once games are found. View or refresh them under **Settings › Game scripts**. To keep your saves safe if you ever uninstall the app, see [Keeping saves when uninstalling on Android](saves.md#keeping-saves-when-uninstalling-on-android).

## Sharing statistics across devices

Furoshiki can combine your reading history across Windows, Linux, and Android through any folder you sync yourself (such as [Syncthing](https://syncthing.net/), a network share, or a cloud folder):

1. Create a synced folder (for example `Furoshiki-Stats`) with Syncthing or your preferred sync tool across your devices.
2. On each device, point Furoshiki to that folder under **Settings › Statistics › Statistics folder** (or place it at `<shared folder>/stats`).

Each device writes only its own JSON file (`<device-id>.json`) and reads every other device's file to merge totals, streaks, and daily activity, so sync tools don't hit merge conflicts. Your daily, weekly, monthly, and yearly goals are shared in `goals.json` (newest written wins).

## Reporting a problem

When something goes wrong (a black screen, a game that won't start, a crash), open **Settings › About › Share log** right after it happens and attach the file to your report:

- **Android:** Opens the share sheet with the log as a text file.
- **Windows, Linux, and Steam Deck:** Saves the log to your Downloads folder as `furoshiki-log-<date>-<time>.txt`, copies it so you can paste it into Discord or a GitHub issue, and shows it in its folder.

The log includes Furoshiki's version, your device and system, which BIOS files Furoshiki found, the kinds of game files in each console folder (not the game names), and what Furoshiki and the core wrote during the last runs. Passwords, tokens, and keys you entered in Furoshiki are removed automatically. Check the file before sending if you want to be sure.
