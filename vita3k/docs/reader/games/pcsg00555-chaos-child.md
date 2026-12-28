# CHAOS;CHILD (PCSG00555)

- **Title:** CHAOS;CHILD (5pb. / MAGES., PS Vita, 2015)
- **ID and version:** `PCSG00555`, 1.00
- **Module NID:** `5681A30D`
- **Profile:** `vita3k/reader/profiles/PCSG00555.lua`
- **Character table:** `PCSG00555.charset`, beside the profile. Without it the profile stops with a message that names the file. After its 8000 cells it has the words of the notes on the map. Without those lines the notes are not read and everything else is.

## What is read

- Narration and dialogue, with speakers and furigana. Every character has its place in the picture.
- Texts without a window, one under the other or alone in the middle of the picture. All of them can be clicked until the page is cleared.
- The questions on the map. The notes that can be picked go out on the channel `choice`, one row each, with the lit note as the cursor. Their words can be clicked in the handwriting, and the question in its window.
- The entries of the TIPS, on the channel `tips`, with the entry's title.

## What is not read

- Text inside films: the space opera's opening crawl (`cc_mov005a.mp4`), the two lines of `DISEFF_001A.mp4` (「──そして。」, 「僕は、このくそったれなゲームをクリアした。」), the chapter titles (`cc_ttl*.mp4`), the openings and the credits.
- The words POSITIVE and NEGATIVE of a delusion trigger, which are English pictures at the sides of the screen (see Controls). The story's lines go on meanwhile and are read.
- Notes already placed on the map, and the photographs, labels and articles beside them.
- The "NEW TIPS" notice, the titles in the list of TIPS, the message history and the menus.
- Lines that the skip runs through.

Dots over a word are taken as emphasis and are not sent as furigana.

## Controls

| Button | What it does |
| --- | --- |
| `○` | Goes on; picks the lit note |
| `×` | Hides the window; in a menu, goes back |
| `△` | Message history |
| `□` | Automatic mode |
| `L` | Skips while held |
| `R` | Starts and stops the skip |
| `START` | System menu |
| `SELECT` | TIPS |
| D-pad | Moves between the notes of a question |
| Right stick | Scrolls a TIPS entry |
| Right stick, left or right | Picks a delusion at a trigger: left for POSITIVE, right for NEGATIVE |

Seen in play. An earlier test with a virtual controller only got a delusion by turning the stick in
circles, which does nothing in play. The skip stops by itself at a trigger.

## Memory map (`5681A30D`)

Addresses are Vita3K's. All of them are in the program's second segment, which begins at `0x81087000` there, so on a Vita an address is `reader.module("data").base` plus the address less `0x81087000`.

| Address | Type | Meaning |
| --- | --- | --- |
| `0x8166096C` | `u32` | Number of values typed out so far |
| `0x81660970` | `u32` | Number of values of the message |
| `0x81660974` | `u16[600]` | The values |
| `0x81660E24` | `[600]` | The moment at which each one appears |
| `0x81661784` | `i32[600][4]` | Sizes: width and height in the font, then as drawn |
| `0x81663D04` | `i32[600][2]` | Places, in 1280x720 |
| `0x83014F34` | pointer | The scripts' flags: flag n is bit n & 7 of byte n >> 3 |
| `0x83014F38` | pointer | The scripts' variables, `i32` each |
| `0x83014EB4` | pointer[] | The loaded scripts. The eleventh, at `0x83014EDC`, is `_tips` |
| `0x81659590` | `i32[20][2]` | The notes that hang on the map for a question: note and version, 255 for none |
| `0x816591D0` | struct[20] | Their state, 48 bytes each: `+0` 1 when it can be picked, `+16` its angle, 65536 to a turn |
| `0x81659630` | `u32` | The lit note, 255 for none |
| `0x814927DC` | `i32[][4]` | The picture of each version of a note, 255 for none. 1000 more means the same picture |
| `0x8149309C` | `f32[][2]` | Where each of the 20 hangs, on the map |
| `0x8165FC6C` | `i32` | How far the TIPS entry is scrolled |
| `0x81652BD8` | `f32[4]` | The part of the map on screen: left, top, width, height |

| Flag | Meaning |
| --- | --- |
| 1213 | A message is up. Off while a question of the map waits for its answer |
| 1251 | It is typed out and waits |
| 1244 | The player has hidden the window |
| 1286 | The skip is on, or a question waits |
| 1208, 1223 | The system menu |
| 1237 | A screen of the menu |
| 1810 | Save, load, options, TIPS |
| 1893, 1894, 1895 | Message history, TIPS, save |

| Variable | Meaning |
| --- | --- |
| 3750 | The number of the line on screen, counted through the whole game |
| 4360, 4361 | Left and top of a page that a scene has moved |
| 4362, 4363 | Not 0 while pages are moved. 4363 is 1 for the voices in the street |
| 2105 | How far the message window is faded in, 0 to 256 |
| 2316 | The TIPS entry on screen |
| 3338 | Row of the system menu: 0 history, 1 quick save, 2 quick load, 3 save, 4 load, 5 TIPS, 6 options, 7 help, 8 back to the title |
| 6362, 6363, 6364 | The map's zoom and the middle of the view |

`USRDIR/worklist.txt` (code page 932) is the makers' own list of many flags and variables, by name.

### The window and pages

A text in the window starts at (220, 548), in rows 42 apart and characters 28 high. A text without a window is centred, 32 high, in rows 54 apart. The list has only the newest text. The last text of a page ends with command 8. After one that ends with 3 the next text joins those on screen when it begins below the last row.

Two kinds of page are drawn somewhere else than the list says:

- **Voices in the street** (`cc_06_01`). The list has them from (123, 86). The scene draws them at the place in variables 4360 and 4361, so each character moves by (4360 - 123, 4361 - 70).
- **The video about the stickers** (`cc_02_02`, strings 0 to 38, variable 3750 from 21745 on). The texts are painted into the pictures. The profile has a table with the place of each row, measured on the pictures.

### The questions of the map

The question is an ordinary message that ends with command 0x18. After `○` the message flag drops and the list gets the same text again, laid out for the message history: characters 21 high, from (0, 0). The window still shows it. The profile keeps the places it had. When the question was never seen in its window (the skip), it makes them from the history's by a scale of 4/3.

After an answer the old question stays in the list until the next text. With the skip on the message flag is never seen between two questions, and the reply stands for only two frames. The profile remembers the question that was answered. It reads the next one when the list differs, or, after a wrong answer, which brings the same question again, when `0x81652BD8` has moved away and is back at the question's own values. `PCSG00555.skip.rec` holds it to that.

The words of a note are a picture of 166x117 in `system/mapparts_psvubc3.gxt`, 12 to a row from line 515 on. After the cells, the character table has one line for each picture with words. Three fields with tabs between them say the picture's number, the rows of words with `/` between them, and for each row the left, top, right and bottom of its ink inside the picture. They were typed from the pictures by hand, and the boxes measured. The place of each character is made from that box, all characters being of one width.

A note hangs from the pin at (x - 16, y) of its entry and is turned about it. Unturned it begins 98.4 left of the pin and 12 above it, and is 196.8 wide. The game chooses the angle anew each time. The camera moves between the map and the notes, so the places follow `0x81652BD8`.

An answer takes the note off the map. The others keep their words, and the note's own words have no place until it hangs there again.

### TIPS

`_tips.scx` has 134 entries of five strings from string 11 on: category, title, reading, sort key, text. Variable 2316 is the entry. Its text is laid out in the message's list, with places from the box's corner at (555, 272) and rows 32 apart. An entry of more than about eleven rows scrolls with the right stick. `0x8165FC6C` is how far, in the same units as the places, and `0x8165FC70` is the height of the text. A character outside the box has no place. The program adds or takes 8 for each frame and draws the text that much higher.

## The files

- `USRDIR/*.mpk` are archives. The header is `MPK\0`, with the number of entries as a `u32` at `+8`. Entries of 256 bytes begin at `0x40`: `u32` packed (1 for zlib), `u32` index, then `u64` each for the offset, the stored size and the full size, and the name at `+32`.
- `USRDIR/script/*.scx` are the scripts, loose, one for each scene. Inside they are the `SC3\0` files of the two earlier STEINS;GATE games: the table of strings is at the `u32` at `+4` and ends at the `u32` at `+8`, and characters and commands are written the same way.
- The font is in `system.mpk`: `font.gxt` and `font2.gxt`, 64 bytes of header and then 1536x3000 pixels of 8 bits. The cells are 24 pixels, 64 in a row.

An expression after command 4 or 0x15 is a list of items, each followed by one byte of precedence, and ends with 0. An item with its top bit set is a number of 1, 2, 3 or 5 bytes (bits 5 and 6 say which). A reader that forgets the precedence byte leaves `③` and a line break in the text.

## The character table

The font is in the standard order. Cells 1 to 476 are digits, letters, signs and small kana, 477 to 639 kana, and from 640 on the kanji of JIS levels 1 and 2 in their order. The table made for STEINS;GATE 0 (`PCSG00673`) fits, although the typeface is another one. Three cells differ: 270 is `♥`, 271 is a small `₃` and 279 is `•`.

## For the other games of the engine

The message, the flags and the string format are those of `PCSG00146`, `PCSG00250` and `PCSG00673`, with other addresses and the same order of arrays. The questions on the map and the moved pages are this game's own.

## Seen and checked

In Furoshiki on Linux, in Vita3K:

- A new game left alone after NEW GAME: the first text comes by itself and is read, with nothing before it.
- Window lines of one and two rows, pages with texts under one another, a page with rows of its own, the video, the street and the map's questions, each with the characters' places drawn over a picture.
- A line and a page after loading a save.
- Words looked up on each of these and on a TIPS entry, among them words split across two rows.
- Hidden window, history, system menu, save, options and TIPS over a line, a page and a question: nothing stays to be clicked, and the text comes back.

Later scenes were reached by putting their script in place of the first one, so the story was not played through. Not seen on screen: a scrolled TIPS entry (its place comes from the program's code and is checked in a recording only), a long letter of several joined pages in chapter `cc_uk_05`, and a real Vita.
