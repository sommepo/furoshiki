# Cores and PC engine games

[Back to README](../README.md)

## How Furoshiki uses cores

Furoshiki separates the launcher and reading layer (library, dictionary popups, Anki mining, backlog, statistics) from the emulators and game engines that run your games. Each console emulator or visual novel engine is a standalone **core**, downloaded on demand rather than bundled with the app.

- **Download only what you play:** Furoshiki packages come without cores. Install only the systems in your library.
- **Independent updates and rollback:** Update any core on its own without waiting for a new Furoshiki release, and roll back to the previous revision if an update causes a problem.
- **Saves stay safe:** Removing or updating a core never deletes your game saves, savestates, or library entries.
- **Verified downloads:** The public core index is signed with Ed25519 and every core archive is checked against its SHA-256 hash before unpacking.

| System | Core | Kind | Platforms |
| --- | --- | --- | --- |
| PlayStation | DuckStation | Console | Windows, Linux, Android |
| PlayStation 2 | PCSX2 / ARMSX2 | Console | Windows, Linux (PCSX2) · Android (ARMSX2) |
| PSP | PPSSPP | Console | Windows, Linux, Android |
| Dreamcast | Flycast | Console | Windows, Linux, Android |
| Nintendo 3DS | Azahar | Console | Windows, Linux, Android |
| PS Vita | Vita3K | Console | Windows, Linux, Android |
| Nintendo DS | melonDS | Console | Android |
| System 4 (AliceSoft) | xsystem4 | PC visual novel engine | Windows, Linux, Android |
| BGI (Ethornell) | OpenBGI | PC visual novel engine | Windows, Linux, Android |

See [Consoles and supported games](supported-games.md) for the full list of scripted games per core.

---

## Using the Cores menu

### First-time setup and missing cores

During first-run Setup, after you point Furoshiki at your game folders, it scans your games (even before any cores are installed) and offers to download just the cores those games need, along with the total download size.

- Choose **Install** to download them right away, **Choose cores…** / **Open cores…** to pick manually, or **Not now** to skip if you are offline.
- If you later launch a game whose core is not installed yet, Furoshiki offers to install that core and launches straight into the game once the download finishes.

### Managing cores in Settings › Cores

Open **Settings › Cores** (press `F2` on the desktop and choose *Cores*, or open *Settings › Cores* on Android):

- **Filter and search:** Switch between *All*, *Installed*, *Not installed*, and *Updates* (and *Consoles* / *PC* on Android), or press `/` on desktop to search by name. Each row shows how many games in your library use that core.
- **Install or update one core:** Select a core to open its page and choose **Install** or **Update**.
- **Bulk install, update, or remove:** Tick the boxes beside multiple cores in the list to install, update, or remove them together, or use **Update all** when updates are waiting.
- **Roll back a core:** If an updated core has a regression, open its page and choose **Roll back** to restore the previous installed revision.
- **Remove a core:** Open a core's page (or tick it in the list) and choose **Remove**. Your games remain on the shelf, and your saves and Resume states stay untouched if you reinstall the core later.
- **Install from a local file:** Choose **From file…** and select a Furoshiki core `.zip` archive to install offline or test a specific build.
- **BIOS, firmware, and core settings:** Open any console core's page to point it at a custom BIOS/firmware folder (*System files › Choose folder…* on desktop; *BIOS folder* or *Firmware folder* on Android), manage its game folders, and adjust graphics or emulation settings.

---

## Adding supported PC games

Furoshiki supports PC games in two ways:

1. **Native PC engine cores (System 4 and BGI):** Played directly inside Furoshiki on **Windows, Linux, Steam Deck, and Android** — no Wine, no external text hooker, exact in-game character hitboxes, mouse click and controller face buttons to advance dialogue, and right-click for the Game menu.
2. **Other Windows PC games (Hook or OCR):** Games that do not use a built-in engine core can still be read on Windows via **Add game › Hook or OCR** (Agent, LunaHook, Textractor, or built-in OCR). See [Desktop features](desktop.md#games-without-a-script-windows).

### Step 1: Prepare the game folder

PC engine cores read the game's **installed files** — if your game came as an `.iso`, `.mdf`, or installer, install or unpack it first. Neither System 4 nor BGI needs any BIOS or firmware files.

- **System 4 (AliceSoft — Rance 01, Rance 02, Rance VI, Sengoku Rance):** Keep the installed game folder containing the game's `.ain` file (for example `Rance01.ain` or `戦国ランス.ain`) and its `.afa`/resource files.
- **BGI / Ethornell (Subarashiki Hibi 10th Anniversary, Sakura no Uta, Ao no Kanata no Four Rhythm):** Keep the installed game folder containing the game's `.exe` alongside `sysprg.arc` and its `.arc` data files. *(Note: the disc edition of Ao no Kanata no Four Rhythm prompts for the ID printed with the game.)*

### Step 2: Add the game to Furoshiki

#### Windows, Linux, and Steam Deck

- **Scan a games folder (recommended):** Open **Settings › Library › Game folders** (or **Add game › Furoshiki script › Game folder**) and add the parent folder containing your installed PC game folders. Furoshiki scans subfolders automatically and detects `.ain` (System 4) and `.exe` + `sysprg.arc` (BGI) games even before their cores are installed.
- **Add a single game or detected install:** Select **Add game** at the end of the shelf › **Furoshiki script**, then either:
  - choose **Single game file** and pick the game's `.ain` file (System 4) or `.exe` beside `sysprg.arc` (BGI), or
  - select an already-detected title listed under **Supported PC games**.

#### Android

1. Copy the entire installed Windows game folder onto your device inside a scanned games folder — for example `Furoshiki/Games/PC/<GameName>/` (keep the `.ain` or `.exe` + `sysprg.arc` within 4 subfolder levels of your games root).
2. Open Furoshiki so it scans your games folder. Your PC titles will appear in the library under **System 4** or **BGI**.

### Step 3: Install the core and scripts

1. Open **Settings › Cores** and install **System 4** (`xsystem4`) and/or **BGI** (`OpenBGI`) — or simply launch the game from the library and accept the core install prompt.
2. On desktop, open **Settings › Game scripts** to download the game's script and VNDB character names dictionary (on Android, scripts and names download automatically). Engine scripts (`system4-sact2` and `bgi`) install automatically alongside them, so other compatible titles on the same engine can often be read even without a per-game script.
