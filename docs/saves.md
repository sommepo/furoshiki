# Game saves and save states

[Back to README](../README.md)

Furoshiki keeps each console's in-game saves and save states organized in its own folder, separate from your game files and cores. Updating, rolling back, or removing a core never deletes your saves or save states.

## Where saves are stored

| Platform | Default folder |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Furoshiki\program\consoles\<console>\saves` |
| Linux & Steam Deck | `~/.local/share/Furoshiki/program/consoles/<console>/saves` |
| Android (default) | Inside Furoshiki's app folder (`Android/data/io.github.sommepo.furoshiki/files/consoles/<console>/saves`) |

Save states live beside them in `consoles/<console>/states`, and BIOS or firmware files in `consoles/<console>/system`.

### Nintendo 3DS saves

Furoshiki stores Nintendo 3DS saves in `consoles/3ds/saves` alongside every other console. If you played a 3DS game in an earlier version of Furoshiki on Windows (`%APPDATA%\AzaharReader`) or Linux (`~/.local/share/azahar-reader`), the updated 3DS core copies your old saves into Furoshiki's folder automatically the first time you start a 3DS game. The old folder isn't deleted or modified, and if both folders already have a save, Furoshiki keeps the one in its own folder.

### Nintendo DS saves

When you save inside a Nintendo DS game and quit back to the library right away, Furoshiki flushes the save to disk before closing the core so your progress is kept.

### PS Vita saves

Vita3K keeps PS Vita saves inside its emulated system storage (`consoles/psvita/data`), so PS Vita saves can't be moved to a custom folder separately.

## Keeping saves when uninstalling on Android

By default, Android deletes an app's private data folder when you uninstall the app. To keep your saves safe across uninstalls:

1. Open **Settings › Saves › Game saves**.
2. Tap **Keep saves in another folder…**.
3. Confirm the suggested `Furoshiki/Saves` folder on your device storage, or choose another folder you like.

Furoshiki copies each console's saves to the new folder and uses it from the next time you start a game. If you reinstall Furoshiki later, choose that same folder under **Settings › Saves › Game saves** to bring your saves back.

Save states and PS Vita saves stay in the app's own folder.

## Changing a console's save folder on desktop

Open **Settings › Saves › Game saves** on Windows or Linux to view every game's saves:

- Select a game and choose **Show in folder** to open its save files in your file manager.
- Choose **Save folders…** (or filter by one console and choose **<Console> save folder…**) to point a console at another folder on your computer. PS Vita stays in Furoshiki's core folder.

## Save states and Resume

Save states capture the exact moment you stopped playing so you can jump right back into a line of dialogue.

- **Automatic Resume:** When you quit a game to the library, Furoshiki saves a Resume state so choosing **Continue** puts you back where you left off.
- **Manual slots:** Open the **Game menu** (`Esc` on desktop) to save or load numbered slots, or press `F5` (Quick save) and `F8` (Quick load) on desktop. On desktop, the Game menu asks before loading a state or saving over one; `F5` and `F8` don't.
- **Managing states:** Open **Settings › Saves › Save states** to see every slot with its thumbnail. From there you can choose **Load state** to launch directly into that slot, **Show in folder** (desktop), or **Delete…** to free space.

Save states are tied to the emulator core version and the game version. A state saved on an older core or a different version of the game may not load (for example, 3DS states from an earlier version show a message instead of loading). Always keep regular in-game saves too.

## Moving saves to another device

Because each console keeps its saves in standard emulator formats under `saves`, you can move them between Windows, Linux, Steam Deck, and Android:

- **By hand:** Copy the console's `saves` folder from one device to the matching `saves` folder on the other.
- **With your own sync tool:** Use [Syncthing](https://syncthing.net/) or a shared folder, and point **Settings › Saves › Game saves** to it on each device (using **Save folders…** on desktop and **Keep saves in another folder…** on Android). Avoid running the same game on two devices at once.

Stick to in-game saves when moving between devices. Save states aren't portable across different cores (such as PCSX2 on desktop and ARMSX2 on Android).

### Siglus games

Siglus games have no save states, and their own saves are the same on every platform. To move saves between devices, close the game and copy the whole folder named after the game's ID:

- **Windows and Linux:** Open **Settings › Saves › Game saves**, select the game, and choose **Show in folder**.
- **Android:** After choosing **Keep saves in another folder…**, the folder is `Furoshiki/Saves/Siglus/Siglus/<ID>`.

Copying the folder replaces what was unlocked and read on the other device; it doesn't combine them.
