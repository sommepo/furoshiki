# Offline word audio

[Back to README](../README.md)

Furoshiki can play Japanese word recordings in the dictionary popup and attach them to Anki cards without an internet connection, using the database file from the [Local Audio Server](https://ankiweb.net/shared/info/1045800357) add-on for Anki ([GitHub](https://github.com/themoeway/local-audio-yomichan)).

Furoshiki reads the database directly where you store it, in read-only mode, without copying a multi-gigabyte file into its own data folder and without needing Anki or a local HTTP server running. When a word is not found in your local file, Furoshiki falls back to your online audio sources (JapanesePod101 by default).

## Supported files

The Local Audio Server add-on produces two database layouts, and Furoshiki reads both:

| File | Where it works | Notes |
| --- | --- | --- |
| `android.db` | Android, Windows, Linux, Steam Deck | Single self-contained SQLite file with the audio embedded inside it. Recommended for Android, Steam Deck, and portable copies. |
| `entries.db` | Windows, Linux, Steam Deck (and Android if the audio folders sit beside it) | Index file inside the add-on's `user_files` folder, read together with its sibling `*_files` folders (`nhk16_files`, `shinmeikai8_files`, `forvo_files`, `jpod_files`, `jpod_alternate_files`, `ozk5_files`). |

## Getting the database

1. In desktop Anki, open **Tools › Add-ons › Get Add-ons…** and install the [Local Audio Server](https://ankiweb.net/shared/info/1045800357) add-on with code `1045800357`.
2. Follow the add-on's setup instructions on its [GitHub page](https://github.com/themoeway/local-audio-yomichan) to download its audio collections and build the database.
3. Open **Tools › Add-ons**, select *Local Audio Server*, and click **View Files** to open its folder. Inside `user_files`:
   - On desktop, you can use `entries.db` directly where it already sits (leave its `*_files` folders beside it), or use `android.db` if you have one.
   - Typical paths for `user_files`: `%APPDATA%\Anki2\addons21\1045800357\user_files` on Windows, or `~/.local/share/Anki2/addons21/1045800357/user_files` on Linux.
4. For Android or the Steam Deck, copy `android.db` onto the device (for example into `Download/` on internal storage, or onto an SD card).

## Setting up on Windows, Linux, and Steam Deck

1. Open **Settings › Popup › More › Word audio › Offline word audio**.
2. Choose `android.db` or `entries.db` in the file picker.
3. Furoshiki verifies the database and reports how many recordings it lists (for example `Offline word audio on: 250,000 recordings`).
4. To switch files or turn it off later, open **Offline word audio** again and pick *Choose file…* or *Turn off*.

## Setting up on Android

Furoshiki needs *Allow file access* (granted during first-run Setup) so it can read `android.db` directly in place without copying it.

1. Copy `android.db` to a folder on internal storage or an SD card (such as `Download/android.db`).
2. Open **Settings › Popup › More › Offline word audio**.
3. In the system file picker, browse to the file through **internal storage or your SD card** rather than picking it from *Recent* or a cloud provider, so Android gives Furoshiki the file's real path on the device.
4. Once selected, the row shows the file name and recording count (for example `android.db · 250,000 recordings`). Tap the row again at any time to choose another file or turn it off.

## Playback and Anki cards

- Under **Settings › Popup › More › Word audio › Source** on desktop (or **Settings › Popup › More › Word audio** on Android), choose *Speaker button* (click or tap the speaker icon, press `Ctrl+P` on desktop, or `L3` on a controller), *Auto-play on lookup*, or *Off*.
- To attach word audio to Anki cards, include `{word-audio}` in a card field under **Settings › Anki › Anki setup**. It can be combined with line audio in the same field (for example `{audio}{word-audio}`).
- When several recordings match the same word and reading inside the database, Furoshiki prefers them in the add-on's default order: `nhk16`, `shinmeikai8`, `forvo`, `jpod`, `jpod_alternate`, and `ozk5`.
- If you also want a custom online or local HTTP fallback when a word is missing from the database, add one URL per line under *Audio sources* using `{term}` and `{reading}` (for example `http://127.0.0.1:8770/?term={term}&reading={reading}`).

## Troubleshooting

- If Android says *"Couldn't open that file. Select it from device storage instead of Recent."*, open the file picker's sidebar, choose your device's internal storage or SD card, and select `android.db` from its folder instead of from *Recent* or Google Drive.
- If Furoshiki says *"Couldn't read …"*, check that you chose `android.db` or `entries.db` from Local Audio Server (not a zip archive), and if using `entries.db`, check that its `*_files` folders are in the same folder beside it.
- If you move or rename the file later, the row shows `can't be read`. Open **Offline word audio** and choose the file at its new location.
