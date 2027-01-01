# Cores and PC engine games

[Back to README](../README.md)

## How Furoshiki uses cores

Furoshiki keeps the launcher and reading layer (library, dictionary popups, Anki cards, backlog, statistics) separate from the emulators and game engines that run your games. Each console emulator or visual novel engine is a standalone **core**, downloaded on demand rather than bundled with the app.

- **Download only what you play:** Furoshiki packages come without cores. Install only the systems in your library.
- **Independent updates and rollback:** Update any core on its own without waiting for a new Furoshiki release, and roll back to the previous version if an update causes a problem.
- **Saves stay safe:** Removing or updating a core never deletes your game saves, save states, or library entries.
- **Verified downloads:** The public core list is signed with Ed25519 and every core archive is checked against its SHA-256 hash before unpacking.

| System | Core | Kind | Platforms |
| --- | --- | --- | --- |
| PlayStation | DuckStation | Console | Windows, Linux, Android |
| PlayStation 2 | PCSX2 / ARMSX2 | Console | Windows, Linux (PCSX2) · Android (ARMSX2) |
| PSP | PPSSPP | Console | Windows, Linux, Android |
| Dreamcast | Flycast | Console | Windows, Linux, Android |
| Nintendo 3DS | Azahar | Console | Windows, Linux, Android |
| PS Vita | Vita3K | Console | Windows, Linux, Android |
| Nintendo DS | melonDS | Console | Windows, Linux, Android |
| NEC PC-98 (experimental) | Neko Project II kai | Computer | Windows, Linux, Android |
| System 4 (AliceSoft) | xsystem4 | PC visual novel engine | Windows, Linux, Android |
| BGI (Ethornell) | OpenBGI | PC visual novel engine | Windows, Linux, Android |
| Lucifen | shinki-emu-lucifen | PC visual novel engine | Windows, Linux, Android |
| NScripter | OnscripterYuri, Ponscripter | PC visual novel engine | Windows, Linux, Android |
| Siglus (experimental) | siglus_rs | PC visual novel engine | Windows, Linux, Android |

See [Consoles and supported games](supported-games.md) for the full list of scripted games per core.

---

## Using the Cores menu

### First-time setup and missing cores

During first-run Setup, after you point Furoshiki at your game folders, it scans your games (even before any cores are installed) and offers to download just the cores those games need, along with the total download size.

- Choose **Install** to download them right away, **Choose cores…** (or **Open cores…**) to pick manually, or **Not now** to skip if you're offline.
- If you later launch a game whose core isn't installed yet, Furoshiki offers to install that core and launches straight into the game once the download finishes.

### Managing cores in Settings › Cores

Open **Settings › Cores** (press `F2` on the desktop and choose *Cores*, or open *Settings › Cores* on Android):

- **Filter and search:** Switch between *All*, *Installed*, *Not installed*, and *Updates* (and *Consoles* / *PC* on Android), or press `/` on desktop to search by name. Each row shows how many games in your library use that core.
- **Install or update one core:** Select a core to open its page and choose **Install** or **Update**.
- **Bulk install, update, or remove:** Tick the boxes beside multiple cores in the list to install, update, or remove them together, or use **Update all** when updates are waiting.
- **Roll back a core:** If an updated core has a problem, open its page and choose **Roll back** to restore the previous installed version.
- **Remove a core:** Open a core's page (or tick it in the list) and choose **Remove**. Your games stay on the shelf, and your saves and Resume states stay untouched if you reinstall the core later.
- **Install from a local file:** Choose **From file…** and select a Furoshiki core `.zip` archive to install offline or test a build.
- **BIOS, firmware, and core settings:** Open any console core's page to point it at a custom BIOS or firmware folder (*System files › Choose folder…* on desktop; *BIOS folder* or *Firmware folder* on Android), manage its game folders, set a per-console Anki deck or tags, and adjust graphics or emulation settings.

---

## PC-98 games

The PC-98 core needs Furoshiki 0.9 or later. It plays games from **disk images**. Most games don't need a BIOS, though some older ones do.

- **Hard disk images:** `.hdi`, `.nhd`, `.thd`, and `.hdn`.
- **Floppy images:** `.d88`, `.fdi`, `.hdm`, `.xdf`, `.nfd`, and other common types. For multi-disk games, put the disks in one folder named `Name (Disk 1).d88`, `Name (Disk 2).d88`, and so on to group them as one game. An `.m3u` list of the disks works too.
- **Games on a CD:** The core has no CD drive. Install the game to a hard disk image first.
- **Saves:** PC-98 games save directly to their disk. Furoshiki plays a copy of your disk image so your original file is never changed, and that copy holds your saves. Save states work as well.
- **Renaming:** Furoshiki identifies a game from its file name, size, and the first 16 KB of the disk. If you rename the image, Furoshiki treats it as a new game with no saves.
- **Reading:** One script (`engine-pc98`) reads text drawn with the PC-98's built-in font, which covers most games. Text that a game draws as its own graphics (common in fan translations) can't be read.
- **Controls:** Your mouse or touchscreen controls the PC-98 mouse. On a controller, `A` is Return, `B` is Esc, `X` is Space, `Y` is left click, and `L1` is right click.
- **BIOS:** Most games run without a BIOS, but some older ones start through N88-BASIC (built into a real PC-98's BIOS) and need it. Without it, those games stop at "BASICの起動には BIOS.ROMが必要です" (starting BASIC needs BIOS.ROM). "システムディスクをセットしてください" (insert the system disk) means the machine found nothing to start: the BIOS may be missing, or the first disk isn't the one the game starts from. Furoshiki doesn't include a BIOS; supply your own dump. The file must be unzipped, named `bios.rom` (capitals don't matter), and exactly 96 KB (98,304 bytes); a file with another name or size is ignored. From revision 9 of the PC-98 core, on Windows, Linux, and Android, put it in a `BIOS/PC98` folder in your games folder, for example `Games/BIOS/PC98/bios.rom`. The core looks in the game's own folder first, then for `BIOS/PC98` in each folder above the game (so if your games are in `Retro/PC98`, `Retro/BIOS/PC98` is found). On Windows and Linux, `program/consoles/pc98/system/np2kai` still works too, and a `bios.rom` placed there is used first.
- **Optional files:** The six YM2608 drum files (`2608_BD.WAV`, `2608_SD.WAV`, `2608_TOP.WAV`, `2608_HH.WAV`, `2608_TOM.WAV`, and `2608_RIM.WAV`) can go in `BIOS/PC98` (or `program/consoles/pc98/system/np2kai` on Windows and Linux). Without them, games that use the chip's drums play without drum sounds. On Windows and Linux, `program/consoles/pc98/system/np2kai` also holds the core's font, `font.bmp`; replace it with one from a real PC-98 to use the original font. `font.bmp` isn't taken from `BIOS/PC98`.

---

## Adding supported PC games

Furoshiki supports PC games in two ways:

1. **Native PC engine cores (System 4, BGI, Lucifen, NScripter, and Siglus):** Played directly inside Furoshiki on **Windows, Linux, Steam Deck, and Android**, with no Wine and no external text hooker. Every character on screen is clickable, left-click and controller face buttons advance dialogue, and right-click opens the Game menu. In NScripter and Siglus games, right-click opens the game's own menu; press `Esc` for the Game menu.
2. **Other Windows PC games (Hook or OCR):** Games that don't use a built-in engine core can still be read on Windows via **Add game** (Agent, LunaHook, Textractor, or built-in OCR). See [Desktop features](desktop.md#games-without-a-script-windows).

### Step 1: Prepare the game folder

PC engine cores read the game's **installed files**. If your game came as an `.iso`, `.mdf`, or installer, install or unpack it first. None of these engines need BIOS or firmware files.

- **System 4 (AliceSoft: Rance 01, Rance 02, Rance VI, Sengoku Rance):** Keep the installed game folder containing the game's `.ain` file (for example `Rance01.ain` or `戦国ランス.ain`) and its `.afa` and resource files.
- **BGI / Ethornell (Subarashiki Hibi 10th Anniversary, Sakura no Uta, Ao no Kanata no Four Rhythm):** Keep the installed game folder containing the game's `.exe` alongside `sysprg.arc` and its `.arc` data files. *(The disc edition of Ao no Kanata no Four Rhythm prompts for the ID printed with the game.)*
- **Lucifen (Oretachi ni Tsubasa wa Nai):** Keep the folder containing the game's `.exe` alongside `SCRIPT.LPK` and its other `.LPK` files. On the 2009 disc this is the `SET_UP` folder, which can be copied as it is.
- **NScripter (Tsukihime, Kagetsu Tohya, Narcissu, the Umineko trial):** Keep the installed game folder containing the game's `.exe` alongside its script (`nscript.dat`, `nscr_sec.dat`, `0.txt`, `00.txt`, or `pscript.dat`) and its other files. Games whose script is `nscript.___` aren't supported. The NScripter core needs Furoshiki 0.8.2 or later.
  - *Games with music on the CD:* Tsukihime and Kagetsu Tohya play music from the disc's audio tracks. Save the tracks as `cd/track02.ogg`, `cd/track03.ogg`, and so on inside the game folder (`.mp3` and `.wav` also work), using each track's number on the disc. Without them, the game has no music.
  - *Saving:* NScripter games have no save states in Furoshiki. Right-click to open the game's own menu and save. On Android, tap the trackpad with two fingers instead; the face buttons only left-click.
- **Siglus (experimental; Tsuki no Kanata de Aimashou):** Plays Windows visual novels made with VisualArt's SiglusEngine. Keep the installed or unpacked game folder with the game's `.exe` beside `Scene.pck` and `Gameexe.dat`, and all its other files. No BIOS or key is needed. Editions with copy protection of their own don't work, for example the DLsite edition of Tsuki no Kanata de Aimashou (PlayDRM). Only the first-press disc edition and free trial of that game have been tried so far. The Siglus core needs Furoshiki 0.9 or later.
  - *Saving:* Siglus games have no save states in Furoshiki. Right-click to open the game's own menu and save.

### Step 2: Add the game to Furoshiki

#### Windows, Linux, and Steam Deck

- **Scan a games folder (recommended):** Open **Settings › Library › Game folders** (or **Add game › Open a game file or folder › Game folder**) and add the parent folder containing your installed PC game folders. Furoshiki scans subfolders automatically and detects System 4 (`.ain`), BGI (`.exe` + `sysprg.arc`), Lucifen (`.exe` + `SCRIPT.LPK`), NScripter (`.exe` + script), and Siglus (`.exe` + `Scene.pck` and `Gameexe.dat`) games even before their cores are installed.
- **Add a single game or detected install:** Open **Add game** at the end of the shelf, choose **Open a game file or folder**, then either:
  - choose **Single game file** and pick the game's `.ain` file (System 4) or `.exe` beside `sysprg.arc` (BGI), `SCRIPT.LPK` (Lucifen), an NScripter script, or `Scene.pck` and `Gameexe.dat` (Siglus), or
  - select an already-detected title listed under **Supported PC games**.

#### Android

1. Copy the entire installed Windows game folder onto your device inside a scanned games folder, for example `Furoshiki/Games/PC/<GameName>/` (keep the `.ain` or `.exe` + `sysprg.arc` within 4 subfolder levels of your games root).
2. Open Furoshiki so it scans your games folder. Your PC titles appear in the library under **System 4**, **BGI**, **Lucifen**, **NScripter**, or **Siglus**.

### Step 3: Install the core and scripts

1. Open **Settings › Cores** and install **System 4** (`xsystem4`), **BGI** (`OpenBGI`), **Lucifen**, **NScripter**, or **Siglus**, or launch the game from the library and accept the core install prompt.
2. On desktop, open **Settings › Game scripts** to download the game's script and VNDB character names dictionary (on Android, scripts and names download automatically). Engine scripts (`system4-sact2`, `bgi`, `lucifen`, `nscripter`, and `siglus`) install automatically alongside them; see [Trying a PC game that isn't on the list](#trying-a-pc-game-that-isnt-on-the-list) for unlisted titles.

---

## Trying a PC game that isn't on the list

This guide covers Furoshiki's five PC engine cores (**System 4**, **BGI**, **Lucifen**, **NScripter**, and **Siglus**) on **Windows, Linux, Steam Deck, and Android**. (PC-98 doesn't need these steps, since one script covers all games.)

A game doesn't have to appear on the [supported games list](supported-games.md) before you try it. For **BGI**, **Lucifen**, **NScripter**, and **Siglus**, a single engine script installs automatically with the script lists and tries to read any game running on that engine. **System 4** is narrower: its engine script only handles titles from roughly 2003 to 2006 that share the text system of Rance VI and Sengoku Rance. Other System 4 games may launch in the core without any text you can look up.

Nothing is guaranteed. Each core has only been tried on a small handful of titles so far (four for System 4, two readable games for BGI, one for Lucifen, six for NScripter, and one in two editions for Siglus). An untested game might work fully, start with issues, or fail to launch.

### Identify the engine from the game folder

Open the installed game's folder and check which files are inside:

| Engine | Files to look for |
| --- | --- |
| **System 4** | A `.ain` file |
| **BGI / Ethornell** | `sysprg.arc` next to the game's `.exe` |
| **Lucifen** | `SCRIPT.LPK` next to the game's `.exe` |
| **NScripter** | `nscript.dat`, `nscr_sec.dat`, `0.txt`, `00.txt`, or `pscript.dat` next to the `.exe` (`nscript.___` isn't supported) |
| **Siglus** | `Scene.pck` and `Gameexe.dat` next to the `.exe` |

A release's page on [VNDB](https://vndb.org) often names its engine, though separate editions of the same game can use different engines. Always go by the files in your folder.

If none of those files are present, Furoshiki doesn't have a core for the game. On Windows, you can still read it with a text hook or OCR (see [Games without a script (Windows)](desktop.md#games-without-a-script-windows)). On Android, use GameNative with OCR (see [Android](android.md)).

### Run a quick test

1. **Prepare the folder:** Install or unpack the game and keep the entire folder intact (see [Step 1: Prepare the game folder](#step-1-prepare-the-game-folder)). If the files matter to you, test on a copy of the folder.
2. **Add it to your library:** Add the game the same way as a listed title (see [Step 2: Add the game to Furoshiki](#step-2-add-the-game-to-furoshiki)). Furoshiki recognizes it from the files in the table above rather than its name, and groups it under its engine. Its library label may be the folder name or the file name.
3. **If it doesn't show up:** Check that the `.exe` and the engine files from the table are in the same folder. Also open **Settings › Library** and make sure **Show games** isn't limited to games that can be read.
4. **Install the core and engine script:** Install the matching core, then open **Settings › Game scripts** once while online so the engine script downloads (see [Step 3: Install the core and scripts](#step-3-install-the-core-and-scripts)).
5. **Test for about ten minutes:** Start the game and check the essentials before playing on:
   - Click words at both the start and the end of a few dialogue lines.
   - Check a line with a speaker name, narration, a choice, and the backlog.
   - Check a voiced line and music.
   - Save in the game's own menu, quit, launch the game again, and load that save. None of the five PC engine cores (System 4, BGI, Lucifen, NScripter, and Siglus) support save states in Furoshiki, so always use the game's own save menu and verify saving works before continuing.

### What can happen

#### It plays and you can look up words

Keep playing, and let us know below so the game can be added to the supported list.

#### It plays, but text isn't read or is incomplete

Read the text area with OCR by choosing **Set OCR text area** in the **Game** menu. Scripts can't read text that a game draws as images.

#### It won't start or it stops

When the core gives a reason, Furoshiki displays it. The usual causes are:

- Missing files because only part of the game folder was copied.
- Copy protection built into a specific edition (such as PlayDRM download editions), which doesn't work and isn't removed by Furoshiki.
- An engine version that the core doesn't recognize.

On Windows, you can still play the game normally and read it with a text hook or OCR (see [Games without a script (Windows)](desktop.md#games-without-a-script-windows)).

### Telling us how it went

- **Game plays (reads well or has missing text):** Open the [script request form](https://github.com/sommepo/furoshiki-scripts/issues/new/choose) and pick **Ask for a game** to have a working title listed or to report unreadable text.
- **Game won't start or breaks:** Open the [bug report form](https://github.com/sommepo/furoshiki/issues/new/choose).

Include these details:

- Title and edition (disc or download, year, and shop)
- Engine
- The game ID shown on the game's page in Furoshiki
- Your platform and Furoshiki version
- What worked from the ten-minute test
- A screenshot
- Your log from **Settings › About › Share log**

Never attach game files. If you want to write a script yourself, see [Adding a game](adding-a-game.md).
