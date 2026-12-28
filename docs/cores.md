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
| System 4 (AliceSoft) | xsystem4 | PC visual novel engine | Windows, Linux, Android |
| BGI (Ethornell) | OpenBGI | PC visual novel engine | Windows, Linux, Android |
| Lucifen | shinki-emu-lucifen | PC visual novel engine | Windows, Linux, Android |
| NScripter | OnscripterYuri, Ponscripter | PC visual novel engine | Windows, Linux, Android |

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

## Adding supported PC games

Furoshiki supports PC games in two ways:

1. **Native PC engine cores (System 4, BGI, Lucifen, and NScripter):** Played directly inside Furoshiki on **Windows, Linux, Steam Deck, and Android**, with no Wine and no external text hooker. Every character on screen is clickable, left-click and controller face buttons advance dialogue, and right-click opens the Game menu. In NScripter games, right-click opens the game's own menu; press `Esc` for the Game menu.
2. **Other Windows PC games (Hook or OCR):** Games that don't use a built-in engine core can still be read on Windows via **Add game** (Agent, LunaHook, Textractor, or built-in OCR). See [Desktop features](desktop.md#games-without-a-script-windows).

### Step 1: Prepare the game folder

PC engine cores read the game's **installed files**. If your game came as an `.iso`, `.mdf`, or installer, install or unpack it first. None of these engines need BIOS or firmware files.

- **System 4 (AliceSoft: Rance 01, Rance 02, Rance VI, Sengoku Rance):** Keep the installed game folder containing the game's `.ain` file (for example `Rance01.ain` or `戦国ランス.ain`) and its `.afa` and resource files.
- **BGI / Ethornell (Subarashiki Hibi 10th Anniversary, Sakura no Uta, Ao no Kanata no Four Rhythm):** Keep the installed game folder containing the game's `.exe` alongside `sysprg.arc` and its `.arc` data files. *(The disc edition of Ao no Kanata no Four Rhythm prompts for the ID printed with the game.)*
- **Lucifen (Oretachi ni Tsubasa wa Nai):** Keep the folder containing the game's `.exe` alongside `SCRIPT.LPK` and its other `.LPK` files. On the 2009 disc this is the `SET_UP` folder, which can be copied as it is.
- **NScripter (Tsukihime, Kagetsu Tohya, Narcissu, the Umineko trial):** Keep the installed game folder containing the game's `.exe` alongside its script (`nscript.dat`, `nscr_sec.dat`, `0.txt`, `00.txt`, or `pscript.dat`) and its other files. Games whose script is `nscript.___` aren't supported. The NScripter core needs Furoshiki 0.8.2 or later.
  - *Games with music on the CD:* Tsukihime and Kagetsu Tohya play music from the disc's audio tracks. Save the tracks as `cd/track02.ogg`, `cd/track03.ogg`, and so on inside the game folder (`.mp3` and `.wav` also work), using each track's number on the disc. Without them, the game has no music.
  - *Saving:* NScripter games have no save states in Furoshiki. Right-click to open the game's own menu and save. On Android, tap the trackpad with two fingers instead; the face buttons only left-click.

### Step 2: Add the game to Furoshiki

#### Windows, Linux, and Steam Deck

- **Scan a games folder (recommended):** Open **Settings › Library › Game folders** (or **Add game › Open a game file or folder › Game folder**) and add the parent folder containing your installed PC game folders. Furoshiki scans subfolders automatically and detects System 4 (`.ain`), BGI (`.exe` + `sysprg.arc`), Lucifen (`.exe` + `SCRIPT.LPK`), and NScripter (`.exe` + script) games even before their cores are installed.
- **Add a single game or detected install:** Open **Add game** at the end of the shelf, choose **Open a game file or folder**, then either:
  - choose **Single game file** and pick the game's `.ain` file (System 4) or `.exe` beside `sysprg.arc` (BGI), `SCRIPT.LPK` (Lucifen), or an NScripter script, or
  - select an already-detected title listed under **Supported PC games**.

#### Android

1. Copy the entire installed Windows game folder onto your device inside a scanned games folder, for example `Furoshiki/Games/PC/<GameName>/` (keep the `.ain` or `.exe` + `sysprg.arc` within 4 subfolder levels of your games root).
2. Open Furoshiki so it scans your games folder. Your PC titles appear in the library under **System 4**, **BGI**, **Lucifen**, or **NScripter**.

### Step 3: Install the core and scripts

1. Open **Settings › Cores** and install **System 4** (`xsystem4`), **BGI** (`OpenBGI`), **Lucifen**, or **NScripter**, or launch the game from the library and accept the core install prompt.
2. On desktop, open **Settings › Game scripts** to download the game's script and VNDB character names dictionary (on Android, scripts and names download automatically). Engine scripts (`system4-sact2`, `bgi`, `lucifen`, and `nscripter`) install automatically alongside them, so other compatible titles on the same engine can often be read even without a per-game script.
