# Desktop features, OCR, themes, and settings

[Back to README](../README.md)

## Games without a script (Windows)

Console games without a script still run normally and can be read with OCR. PC games can be read with a text hook or OCR.

<p align="center"><img src="../home/publish/media/add-game.png" width="760" alt="Add game wizard on Windows"></p>

Use **Add game** at the end of the shelf to choose a source:

| Option | Use for | Capture method |
| --- | --- | --- |
| **Furoshiki script** | Console games | A game script |
| **Hook or OCR** | A PC game window, or a console game without a script | Agent script, LunaHook, Textractor, or built-in OCR |
| **Texthooker** | Any other text source | WebSocket texthooker or clipboard |

For PC games, Furoshiki launches the hook backend automatically using [Agent](https://github.com/0xDC00/agent) scripts, LunaHook, or [Textractor](https://github.com/Artikash/Textractor) (downloaded on demand when selected; none are bundled in this repo).

Hooked or streamed lines appear in a lookup bar at the edge of the screen; OCR also supports in-place lookups over the game window. Anki cards, backlog, and reading stats work the same way.

## OCR

OCR is built into Furoshiki on Windows and Linux, with nothing else to install. Choose the engine in *Settings › OCR › Engines*:
- [meikiocr](https://github.com/rtr46/meikiocr) (the default): made for game text, horizontal and vertical. Downloaded the first time (about 59 MB).
- [VOCR6](https://github.com/bee-san/vita-vn-ocr): a reader made for visual novel dialogue, for horizontal lines. Downloaded on demand; its model is for non-commercial use only.
- Screen AI: the reader Chrome uses for text in pictures, downloaded from Google (about 76 MB).
- OneOCR (Windows 11): the Snipping Tool's reader, copied from the Snipping Tool on your computer. Nothing is downloaded.
- Google Lens: sends each text area to Google to be read. Nothing to download, but it needs a connection.

The engines are kept in Furoshiki's data folder, so updating Furoshiki (by hand or with Scoop) keeps them. The separate OCR helper of earlier versions is no longer used: if you set it up, Furoshiki reads with the same engine built in, and the helper's folder can be deleted.

To enable OCR on a console game, open the Game menu (`Esc`) › *Use OCR for this game* › *Set text area…*. You can configure multiple regions, including on-demand regions triggered with `Ctrl+Shift+R` for menus or status screens.

## Library and themes

Games appear as box spines on a shelf. Selecting a spine opens its cover, reading totals, recent activity, and a launch button. Press `Enter` to open the full detail page, and `Enter` again to launch. Switch between the *Spine shelf*, *Case stage*, and *Cover flow* library layouts under Settings › Display.

On the desktop, press `F` on a game to fetch box art (Steam art for Steam titles, [VNDB](https://vndb.org) cover and spine scans for others). Art is stored in `%LOCALAPPDATA%\Furoshiki\program\art` on Windows (`~/.local/share/Furoshiki/program/art` on Linux) as `<ID>.cover.jpg` and `<ID>.spine.jpg` using the ID shown on the game's page, so you can drop in custom images anytime. Games without a spine scan get a generated console-styled spine. On Android, covers are fetched automatically.

Press `F4` to cycle through the five built-in themes: **Mono**, **Paper**, **Kon**, **Solarized**, and **Nocturne**.

<p align="center"><img src="../home/publish/media/shelf-nocturne.jpg" width="760" alt="Furoshiki library shelf on the desktop in the Nocturne theme with Higurashi Matsuri: Kakera Asobi (PS2) open alongside PlayStation, PS2, PSP, and 3DS spines"></p>

<p align="center"><img src="../home/publish/media/themes.png" width="760" alt="Furoshiki shelf in Kon, Paper, Mono, and Solarized themes"></p>

## Display and video

- A CRT filter is available on every console except PS Vita, DS, and 3DS (**Settings › Display › CRT filter**). Choose a kind of screen, such as a television or a Trinitron, see it at once on a screenshot, and adjust its strength and frame, for all consoles or one. On Windows HDR displays, lit phosphor highlights can exceed SDR white on Dreamcast, PSP, and PS2.
- Resolution scaling and per-core graphics options can be set globally, per console, or per game.

<p align="center"><img src="../home/publish/media/lookup-remember11.gif" width="760" alt="Remember11 on PS2 on Windows with the optional CRT filter enabled while hovering words for dictionary popups"></p>

## Settings

Press `F2` (or choose *Settings* in the top bar) to open Settings on the desktop. Press `/` to search by name and `Backspace` to reset a row. Every page works with keyboard, mouse, or controller.

Sections: *Library*, *Dictionaries*, *Game scripts*, *Cores*, *Saves*, *OCR*, *Popup*, *Anki*, *Controls*, *Keys*, *Display*, *Statistics*, *Integrations*, and *About*. A console's folders, BIOS files, and graphics options are under *Cores*: choose the console there.

The *Popup* section includes multiple themes, an *Opacity* slider, *Fit height to entry*, and a popup editor with custom CSS support and a live preview.

<p align="center"><img src="../home/publish/media/settings.png" width="760" alt="Furoshiki Popup settings screen on Windows showing Fit height to entry and theme options"></p>
