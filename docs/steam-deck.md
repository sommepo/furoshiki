# Steam Deck setup guide

[Back to README](../README.md) · [General setup](setup.md)

Furoshiki ships a dedicated Steam Deck build (`Furoshiki-0.8.2-steamdeck.tar.gz`) tested on SteamOS 3. It runs from a portable folder in your home directory or SD card with no root password, no Flatpak/AppImage overhead, and no changes to SteamOS.

## 1. Download and install

1. Switch to **Desktop Mode** (`Steam` button › *Power* › *Switch to Desktop*).
2. Download [Furoshiki-0.8.2-steamdeck.tar.gz](../../../releases/download/v0.8.2/Furoshiki-0.8.2-steamdeck.tar.gz).
3. Extract it into your home folder (for example `~/Applications` via Dolphin's *Extract here*, or in Konsole):
   ```bash
   mkdir -p ~/Applications
   tar -xzf ~/Downloads/Furoshiki-0.8.2-steamdeck.tar.gz -C ~/Applications
   ```
4. With **Steam running**, run `~/Applications/Furoshiki/install.sh` (right-click › *Run in Konsole*, or run it from Konsole).
   - `install.sh` adds Furoshiki to your desktop application menu and registers it in Steam's **Non-Steam** library with custom cover/banner artwork.
   - If Steam was not running, add Furoshiki manually via *Games › Add a Non-Steam Game to My Library*, then run `install.sh` again to apply the artwork.
   - To uninstall the shortcuts later, run `install.sh --remove`.
5. Switch back to **Game Mode**. Furoshiki appears under **Non-Steam** in your library.

> **Tip:** You can also keep the `Furoshiki` folder on your microSD card. If you move it later, run `install.sh` again from the new location.

## 2. First-time setup

Desktop Mode is easiest for your very first setup because folder and file pickers use a keyboard (in Game Mode, press `Steam + X` whenever you need the on-screen keyboard).

1. Launch Furoshiki and follow the 4-step Setup wizard (or open **Settings** anytime):
   - **Game folders:** Add your game folders from internal storage or your microSD card (mounted at `/run/media/<user>/<label>` or `/run/media/mmcblk0p1`).
   - **Cores:** Download the cores your games need (the package comes without any), or get them later under **Settings › Cores**. This step needs an internet connection.
   - **Dictionaries:** Download the recommended dictionaries (JMdict, KANJIDIC, and Jiten word frequency; free, about 24 MB) in the app, or import your own Yomitan `.zip` files.
   - **Game scripts:** Open **Settings › Game scripts** to download scripts and VNDB character name dictionaries for your titles.
2. Place required console BIOS/firmware files under `~/.local/share/Furoshiki/program/consoles/<console>/system`:

| Console | Required files | Folder under `~/.local/share/Furoshiki` |
| --- | --- | --- |
| PlayStation | BIOS (e.g. `SCPH-5500.bin`) | `program/consoles/ps1/system` |
| PlayStation 2 | BIOS | `program/consoles/ps2/system` |
| PSP | None | Not needed |
| Dreamcast | None (`dc_boot.bin` optional) | `program/consoles/dc/system/dc` |
| Nintendo 3DS | Decrypted games (`aes_keys.txt` only if required) | `program/consoles/3ds/system` |
| PS Vita | Firmware (`PSP2UPDAT.PUP`, plus `PSVUPDAT.PUP` if available) | `program/consoles/psvita/system` |

All settings, dictionaries, saves, save states, statistics, and logs live in `~/.local/share/Furoshiki`. See [Game saves and save states](saves.md) for save details.

## 3. Controls, back grips, and trackpads

**Leave Steam's controller layout for Furoshiki at the default Gamepad template.** Furoshiki reads the Steam Deck's back grips and trackpads directly alongside Steam Input; switching Steam's layout to a mouse template will cause the pointer to move twice.

### Back grips (default bindings)

| Grip | Position | Default action |
| --- | --- | --- |
| `L4` | Left upper | Pause game |
| `L5` | Left lower | Pause stats |
| `R4` | Right upper | Game menu |
| `R5` | Right lower | Backlog |

You can rebind any grip under **Settings › Controls › Button mapping**.

### Trackpads

- **Right trackpad:** Moves the pointer with smoothing and flick inertia; press firmly to left-click.
- **Left trackpad:** Scrolls; press firmly to right-click (opens the Game menu to **Reading**).
- **Haptics & tuning:** Adjust trackpad speed, acceleration, scroll speed, inertia, and haptic tick strength under **Settings › Controls**.

### Pointer-free controller reading

Tap `View` (`Select`) in a game to enter Lookup mode. Step word by word with the D-pad, jump to the next new word with `LB`/`RB`, and advance dialogue with `A`. With a popup open, switch tabs (*Words*, *Grammar*, *Kanji*, *Names*) with `LT`/`RT`, open an entry's "more" with `B` (or hold `B` for a conjugated word's inflections), and make a card with `X` (with line audio) or `Y` (without). See the [Lookup mode guide](reading.md#lookup-mode) for all controls.

## 4. Anki & AnkiConnect in Game Mode

1. In **Desktop Mode**, open **Discover** and install **Anki** (`net.ankiweb.Anki` from Flathub).
2. Open Anki **once in Desktop Mode** to complete the initial language/profile prompt, sign in to AnkiWeb if desired, and install **AnkiConnect** (*Tools › Add-ons › Get Add-ons…*, code `2055492159`).
3. Restart Anki once to confirm AnkiConnect loads, then close it.

Once configured, launching Furoshiki in **Game Mode** automatically starts Anki in the background and cleanly closes (and syncs) it when you quit Furoshiki. If Anki isn't running or you turn off auto-start, cards you make wait safely under **Pending cards** until Anki opens. See [Anki cards and Lookup records](anki.md).

## 5. Supported consoles & performance

The Steam Deck package comes without emulator cores. Download the ones you need from **Settings › Cores**: **PlayStation** (DuckStation), **PlayStation 2** (PCSX2), **PSP** (PPSSPP), **Dreamcast** (Flycast), **Nintendo 3DS** (Azahar), **PS Vita** (Vita3K), **NEC PC-98** (Neko Project II kai), and the **System 4** (xsystem4), **BGI** (OpenBGI), **Lucifen**, **NScripter**, and **Siglus** cores for Windows visual novels. They all use Vulkan/OpenGL through SteamOS's Mesa RADV drivers. The dictionary popup is GPU-accelerated at 60 fps on the Deck.

## 6. Steam launch options

Set any of these under Furoshiki's **Properties › General › Launch Options** in Steam:

| Launch option | What it does |
| --- | --- |
| `FUROSHIKI_DECK_SCALE=1.25 %command%` | Scales menus and popups up (try `1.15` or `1.25` for larger text on the 800p screen). |
| `FUROSHIKI_DECK_ANKI=0 %command%` | Stops Furoshiki from automatically starting and closing Anki in Game Mode. |
| `FUROSHIKI_DECK_TRACKPAD=0 %command%` | Disables Furoshiki's built-in trackpad mouse bridge if you prefer your own Steam Input layout. |

## 7. Cross-device statistics & troubleshooting

- **Share stats with your PC or Android handheld:** Install Syncthing from Discover (or use any synced folder) and point **Settings › Statistics › Statistics folder** to it. See [Sharing statistics across devices](setup.md#sharing-statistics-across-devices).
- **Logs:** If something behaves unexpectedly in Game Mode, check `~/.local/share/Furoshiki/program/furoshiki-deck.log` when filing an issue.
