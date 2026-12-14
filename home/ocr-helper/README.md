# Furoshiki's OCR helper

**Retired.** Furoshiki no longer uses this helper: its OCR engines (meikiocr, VOCR6, Screen AI,
OneOCR and Google Lens) are built into the program, chosen in *Settings › OCR*. A computer that
read with the helper reads with the same engine built in, and the helper's folder can be deleted.
The code stays here for reference.

Reads the text of a game's window for Furoshiki, on your own computer: Furoshiki sends it the
window's picture four times a second, and it answers with each new line of Japanese text and
where every character stands.

It is a small Python service (`furoshiki_ocr`) around three parts: the OCR engines
([owocr](https://github.com/AuroraWright/owocr)'s, among them
[meikiocr](https://github.com/rtr46/meikiocr)), a stabiliser that waits until the text has
stopped changing before it reads, and a cleaner that drops furigana, cursors and repeats and
puts a line that was still being written in the place of its beginning.

## Installing (Windows 10 or 11, 64-bit)

1. Unzip `Furoshiki-ocr-helper.zip` into Furoshiki's own folder.
2. Run `install.cmd` in the unzipped folder. It needs the internet once (about 1 GB: Python,
   the packages and meikiocr's model) and no administrator.

Everything goes into `FuroshikiOcrHelper` in Furoshiki's folder and nowhere else. Nothing runs
until Furoshiki starts it: *Add game*, *B, Game window*. To remove it, run
`install.cmd -Uninstall`, or delete that folder.

## Engines

Chosen in Furoshiki: *Settings, Sources, OCR engine*.

| Engine | Where it reads | Notes |
| --- | --- | --- |
| meikiocr | This computer | The default. Made for game text. |
| OneOCR | This computer | Windows 11's own (the Snipping Tool's). |
| Chrome Screen AI | This computer | Fetches its library the first time it is chosen. |
| Google Lens | Google | **Sends each text area it reads to Google.** |

## Text areas

A game can have several text areas, drawn in *Add game*: the main one; extra ones read with it
as one line (a name above the message); and areas read only when you ask (a menu, a status
screen), with *Read text now* (Ctrl+Shift+R, or R on Furoshiki's text strip).

## What it answers, and to whom

Only this computer (it listens on 127.0.0.1 and refuses anything passed on by a proxy), and
only who says the token its installer made. `furoshiki_ocr/app.py` lists its requests.

## A phone or handheld that reads its own game

Furoshiki for Android can read a game that has no script by OCR. It has an engine of its own; to
use this helper's engines instead, add `"devices": true` to the helper's `config.json` and start
it again, then type this computer's address (`http://<its address>:8794`) and the token from
`config.json` into Furoshiki's Settings on the device, *OCR service*. The helper then listens on
your network, and answers another device only a picture to read (`POST /api/ocr/read`) and only
with the token; everything else stays this computer's alone.

## From source

`python -m furoshiki_ocr --config config.json` with the packages of `requirements/`;
`python -m unittest discover -s tests` runs its tests. `package.sh` makes the zip.
