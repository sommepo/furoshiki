# Android, dual-screen, OCR, and GameNative

[Back to README](../README.md)

## Touch, controller, and in-game menu

Furoshiki on Android supports both touch and controller play, with virtual on-screen controls when no physical controller is connected and home-screen game shortcuts. Multi-disc games (named with `(Disc 1)`, `(Disc 2)`, and so on) group into a single entry in the library, and you can swap discs from the in-game **Game menu**.

- **Search and accessibility:** Use **Settings › Library › Search games** to jump straight to a title in English or Japanese. Under **Settings › Display**, adjust **Menu text size** or turn on **Reduce motion** to open menus and popups without animations.
- **Popup styles:** Choose from built-in styles under **Settings › Popup › Style** (including *Ookii (large text)*), or import a style exported from desktop with **Style files › Import style**.
- **In-game menu:** Provides save states, fast forward, skip to next choice, and **Undo last card** (with AnkiDroid; see [Anki cards and Lookup records](anki.md)).
- **Reading statistics:** Open **Reading statistics** to view totals and streaks, or tap **Recalculate reading time** (with **Restore original times** to undo) to tighten older session lengths.
- **Updates:** Open **Settings › About › Check for updates** to download and install new releases in-app.

- **Leaving a game:** When you press Home or switch apps, Furoshiki saves your place a few seconds later. If Android closes the game in the meantime, Furoshiki offers to resume where you left off the next time you start it.
- **Guides:** Visual novels with a guide on [VN Guide](https://github.com/kanjieater/VN-Guide) include **Guide** in the Game menu and Quick menu. Tap the step to open the guide menu, or press and hold it to check it off.

For saves, keeping saves across uninstalls (**Settings › Saves › Game saves › Keep saves in another folder…**), and save states, see [Game saves and save states](saves.md).

## Dual-screen handhelds

On dual-screen handhelds like the AYN Thor, you look at the upper screen and touch the lower one. It works the same way in the library, Statistics, Settings, and games. DS and 3DS games use the lower screen as the console's own bottom screen.

In a game, the lower screen has:

- **The current line.** Tap a word to look it up, or scroll back to see earlier lines. The popup opens on the lower screen, with large buttons to add a card.
- **A trackpad** to move a pointer over the upper screen and look up words directly in the game.
- **Reading time and characters**, with a button to pause statistics. The strip turns amber while stats are paused.
- **Pause**, **Backlog**, **Line**, and **Menu** along the bottom, plus **Guide** for games that have one. **Line** shows or hides the current line. Drag the handle to give the line more or less room.

With a controller, **Lookup mode** in the Game menu lets you choose whether to move through text on the **Upper screen** or the **Lower screen**.

<p align="center"><img src="../home/publish/media/thor-popup.jpg" width="620" alt="A lookup in CHAOS;CHILD on the AYN Thor: the game on the upper screen, and the popup above the current line on the lower screen"></p>

### Furoshiki as the home app

Turn on **Settings › Display › Home screen** to make Furoshiki your handheld's home app. The Home button then opens your library, and any game you leave stays open with **Resume** and **Quit game** on the lower screen. While you use another app, the lower screen shows your pinned apps, the volume, and the list of all apps. You can switch back to your previous home app anytime from the same setting.

## OCR on Android

Android OCR runs locally on-device with [meikiocr](https://github.com/rtr46/meikiocr) (the default, downloaded on demand from **Settings › OCR › Engines**). [VOCR6](https://github.com/bee-san/vita-vn-ocr) (on-device, horizontal lines, downloaded on demand) and **Google Lens** (sends cropped text regions to Google) are also available under **Settings › OCR › Engines**.

Use **Set OCR text area** in the Game menu to crop OCR to the dialogue box (including on scripted games, for menus or status screens).

## GameNative and other apps

[GameNative](https://github.com/utkarshdalal/GameNative) runs Windows games from Steam and other stores on Android. Furoshiki can launch and read GameNative titles, or games in any other Android app, via screen-capture OCR, showing popups over the game or in the lower-screen text panel.

To integrate GameNative:

1. In GameNative, enable **Settings › Interface › Frontend Sync** and pick a folder (for example `Games/GameNative`).
2. Select that same folder in Furoshiki during Setup or via **Settings › Library › Add GameNative folder**.

To add a game from any other app, use **Add game › OCR · Another app or unscripted game › Game from another app**, pick the app, and enter a title.
