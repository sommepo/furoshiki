# Android, dual-screen handhelds, OCR, and GameNative

[Back to README](../README.md)

## Touch, controller, and in-game menu

Furoshiki on Android supports both touch and controller play, with virtual on-screen controls when no physical pad is present and home-screen game shortcuts. The in-game menu provides save states, fast forward, and skip to next choice.

## Dual-screen handhelds

On dual-screen handhelds like the AYN Thor, the top display runs the game (or the library, statistics, and settings), while the lower display acts as your lookup and control surface (or the console's bottom screen for 3DS and DS games).

In-game, the lower display offers two lookup modes:

- **Trackpad mode:** Move a pointer over the upper screen to look up words directly on the game. Use `L1` and `R1` to switch popup tabs (*Words*, *Grammar*, *Kanji*, *Names*).
- **Text panel mode:** Displays the current sentence below the trackpad so you can tap words and read definitions on the lower screen without covering the game.

<p align="center"><img src="../home/publish/media/thor-lookup.jpg" width="620" alt="STEINS;GATE on the AYN Thor with Text panel showing the line and popup on the lower display"></p>

Statistics and Settings use the lower display the same way: the top shows the page, and the lower display holds the controls you change with your thumbs (the period and goal keys, or the sections of Settings):

<p align="center"><img src="../home/publish/media/thor-settings.jpg" width="620" alt="Furoshiki's Settings on the AYN Thor: the list on the top display, the sections as keys on the lower display"></p>

Quick buttons along the bottom provide **Pause**, **Pause stats**, **Backlog**, and **Menu**. In the popup, the speaker icon plays the word, `+` adds a card, and the `+` with a small speaker adds a card with line audio.

## OCR on Android

Android OCR runs locally on-device with [meikiocr](https://github.com/rtr46/meikiocr) (the default, downloaded on demand from **Settings › OCR › Engines**). [VOCR6](https://github.com/bee-san/vita-vn-ocr) (on-device, horizontal lines, downloaded on demand) and `Google Lens` (sends cropped text regions to Google) are also available under **Settings › OCR › Engines**.

Use **Set OCR text area** in the in-game menu to crop OCR to the dialogue box (including on games that have a game script, for menus or status screens).

## GameNative and other apps

[GameNative](https://github.com/utkarshdalal/GameNative) runs Windows games from Steam and other stores on Android. Furoshiki can launch and read GameNative titles, or games in any other Android app, via screen-capture OCR, showing popups over the game or in the lower-screen text panel.

To integrate GameNative:

1. In GameNative, enable **Settings › Interface › Frontend Sync** and pick a folder (for example `Games/GameNative`).
2. Select that same folder in Furoshiki during Setup or via **Settings › Library › Add GameNative folder**.

To add a game from any other app, use **Add game › OCR · Another app or unscripted game › Game from another app**, pick the app, and enter a title.
