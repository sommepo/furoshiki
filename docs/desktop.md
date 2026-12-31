# Desktop features, OCR, themes, and settings

[Back to README](../README.md)

## Games without a script (Windows)

Console games without a script still run normally and can be read with built-in OCR (optical character recognition). PC games that don't use a built-in engine core can be read with a **text hook** (a tool that reads text straight from a running game's memory) or OCR.

<p align="center"><img src="../home/publish/media/add-game.png" width="760" alt="Add game screen on Windows"></p>

1. Start your game, then open **Add game** at the end of the shelf. It shows a preview of each open window.
2. Choose your game's window. If Furoshiki knows a text hook for the game, check the name and choose **Add game**.
3. Otherwise, choose **Start with OCR** to read right away, or **Test LunaHook** to look for a text hook while you click through up to three lines. You can choose **Edit text areas** first to change where OCR reads.

If a text hook adds things the game doesn't show, such as tags, labels, or repeated characters, select what to remove under **Clean up** and check the result above the list. Use **Add replacement** to find and replace any text, with regular expressions if needed. You can change both later under **Clean up** in the companion window's **Source** tab.

Reading starts as soon as the game is added. With OCR, Furoshiki also looks for a text hook while you read and offers to switch if it finds one. You can switch between OCR and a text hook anytime in the companion window's **Source** tab.

If Furoshiki has a script for the game, it offers to add and play it directly. If no text is found, you can choose the text area or text hook yourself.

To add game files or folders, choose **Open a game file or folder** on the same page. To read from a WebSocket texthooker or the clipboard, use **Settings › Library › Add game from texthooker**. For console games, use **Settings › Library › Console text hooks**.

For PC games, Furoshiki launches the hook tool automatically using [Agent](https://github.com/0xDC00/agent) scripts, LunaHook, or [Textractor](https://github.com/Artikash/Textractor) (downloaded on demand when selected; none are bundled in this repo).

Hooked or streamed lines appear in a lookup bar at the edge of the screen; OCR also supports in-place lookups over the game window. Anki cards, backlog, and reading stats work the same way.

## OCR

OCR is built into Furoshiki on Windows and Linux, with nothing else to install. Choose an engine in **Settings › OCR › Engines**:

- [meikiocr](https://github.com/rtr46/meikiocr) (the default): made for horizontal and vertical game text. Downloaded the first time (about 59 MB).
- [VOCR6](https://github.com/bee-san/vita-vn-ocr): made for horizontal visual novel dialogue. Downloaded on demand; its model is for non-commercial use only.
- **Screen AI:** Chrome's local text recognition engine, downloaded from Google (about 76 MB).
- **OneOCR (Windows 11):** Copied locally from Windows 11's Snipping Tool. Nothing is downloaded.
- **Google Lens:** Sends each text area to Google to be read. Nothing to download, but it needs a connection.

Engines are kept in Furoshiki's data folder, so updating Furoshiki (by hand or with Scoop) keeps them. The separate OCR helper from earlier versions is gone; if you installed it before, Furoshiki reads with the built-in engine and you can delete the old helper folder.

If you start a console game without a script and no OCR engine is installed yet, Furoshiki offers to download `meikiocr` right inside the game and then asks where the text box is. You can also turn on OCR or edit text areas anytime in **Game menu** (`F1`) › **Reading** (*Use OCR for this game* and *Set OCR text area…*), including extra on-request areas triggered with `Ctrl+Shift+R` for menus or status screens.

When you first choose *Set OCR text area…* for **Bullet Butlers** (PSP, `ULJM05941`), the box starts over the dialogue at the bottom. For **Summer Pockets REFLECTION BLUE** (Siglus, `SIGLUS_67A89228`), it covers the centered opening captions that the engine script misses. Adjust the box while the text is visible, then accept it. Reopening the editor shows your saved areas.

## Library, search, and themes

Games appear as box spines on a shelf. Selecting a spine opens its cover, reading totals, recent activity, and a launch button. Press `Enter` to open the full detail page, and `Enter` again to launch. Switch between *Spine shelf*, *Case stage*, and *Cover flow* under **Settings › Library › Library layout**.

- **Search the library:** Search by English or Japanese title to jump straight to a game.
- **Locate a moved game:** If you moved a game file, starting it offers **Locate game file…** so you can point Furoshiki to the new location without losing your resume point or reading history. Games stored on a disconnected external drive or SD card stay listed until the drive is connected again.
- **Box art:** Press `F` on a game to fetch covers and spines (Steam art for Steam titles, [VNDB](https://vndb.org) and public collections for console games). Art is kept in `%LOCALAPPDATA%\Furoshiki\program\art` on Windows (`~/.local/share/Furoshiki/program/art` on Linux) as `<ID>.cover.jpg` and `<ID>.spine.jpg`, so you can drop in your own images anytime.
- **Box art for games you don't have:** When **Show supported games not in the library** is turned on, use **Set box art for supported games not in library** to fetch covers for those games too.
- **Themes:** Press `F4` to cycle through the five built-in themes: **Mono**, **Paper**, **Kon**, **Solarized**, and **Nocturne**.

<p align="center"><img src="../home/publish/media/shelf-nocturne.jpg" width="760" alt="Furoshiki library shelf on the desktop in the Nocturne theme with Higurashi Matsuri: Kakera Asobi (PS2) open alongside PlayStation, PS2, PSP, and 3DS spines"></p>

<p align="center"><img src="../home/publish/media/themes.png" width="760" alt="Furoshiki shelf in Kon, Paper, Mono, and Solarized themes"></p>

## Display, accessibility, and video

- **Menu text size and Reduce motion:** Open **Settings › Display** to enlarge menu text (**Menu text size**) or turn on **Reduce motion** so menus and popups open immediately without sliding animations.
- **CRT filter:** Available on every console except PS Vita, DS, and 3DS (**Settings › Display › CRT filter**). Pick a screen preset, preview it live on a screenshot, and adjust strength and framing globally or per console. On Windows HDR displays, lit phosphor highlights can exceed SDR white on Dreamcast, PSP, and PS2.
- **Resolution and core options:** Set resolution scaling and per-core graphics options globally, per console, or per game.

<p align="center"><img src="../home/publish/media/lookup-remember11.gif" width="760" alt="Remember11 on PS2 on Windows with the optional CRT filter enabled while hovering words for dictionary popups"></p>

## Popup editor and Settings

Press `F2` (or choose **Settings** in the top bar) to open Settings on the desktop. Press `/` to search by name and `Backspace` to reset a row. Every page works with keyboard, mouse, or controller.

Sections: *Library*, *Dictionaries*, *Game scripts*, *Cores*, *Saves*, *OCR*, *Popup*, *Anki*, *Controls*, *Keys*, *Display*, *Statistics*, *Integrations*, and *About*. A console's folders, BIOS files, Anki overrides, and graphics options are under **Settings › Cores** › the console.

Under **Settings › Popup**, choose a **Style**, adjust **Corners**, **Opacity**, **Text size**, and **Fit height to entry**, or open the **Popup editor** below the preview. The Popup editor lets you customize the font (including Mincho and Rounded), text size, background, text, and highlight colours, and opacity with a live preview, for all consoles, one console, or one game. You can share a style between desktop and Android with **Style files › Export style** and **Import style**.

Under **Settings › About › Check for updates**, Furoshiki checks GitHub for a newer release and opens its download page when one is available (if you installed via Scoop, run `scoop update furoshiki`).

<p align="center"><img src="../home/publish/media/settings.png" width="760" alt="Furoshiki Popup settings screen on Windows"></p>
