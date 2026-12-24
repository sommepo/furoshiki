# STEINS;GATE 比翼恋理のだーりん (PCSG00146)

- **Title:** STEINS;GATE 比翼恋理のだーりん (5pb. / MAGES., PS Vita, 2013)
- **ID and version:** `PCSG00146`, 1.00
- **Module NID:** `2BAC7A6D`
- **Profile:** `vita3k/reader/profiles/PCSG00146.lua`
- **Character table:** `PCSG00146.charset`, beside the profile. Without it the profile stops with a message that names the file.

## What is read

- Narration and dialogue, with speakers and furigana. Every character has its place in the picture.
- The phone's mails: received mails, sent ones, and the draft of a reply. They go out on the channel `mail`, with their subject as the first row, and their words can be clicked on the phone. A mail is read again each time it is opened, under the same id.
- The words that a mail offers for a reply, on the channel `choice`, with the lit word as the cursor. The scripts have no other kind of choice: the story branches by the replies.

## What is not read

- The TIPS, the message history, the system menu and its screens.
- The phone's menus, mail lists, contacts, calls and settings.
- What the game's skip runs through. A text is read after 8 frames on screen.
- The narration that opens a new game (START on the title), white lines one by one on black, from すべては偶然だ on. It is a film of a minute, `prologue01.usm` in `gamedata/movie2.cpk`, and the words are part of its picture. The scripts have none of these lines, so there is no text to read, and nothing is reported until the first message after it.
- Words in the other films: the songs' openings, the credits, and the short scene of a mail being sent (`imv005.usm`).

## Controls

| Button | What it does |
| --- | --- |
| `○` | Goes on; in the phone, opens or confirms |
| `×` | Hides the window; in the phone, goes back; stops the skip |
| `△` | Opens the phone |
| `□` | System menu. It does nothing while the phone is open |
| `L` | TIPS. It does nothing while the phone is open |
| `SELECT` | Automatic mode |
| `START` | Skip |
| `Up` / `Down` | Move between a mail's marked words, or scroll it |

## Memory map (`2BAC7A6D`)

Addresses are Vita3K's. All of them are in the program's second segment, which begins at `0x8112C000` there, so on a Vita an address is `reader.module("data").base` plus the address less `0x8112C000`.

| Address | Type | Meaning |
| --- | --- | --- |
| `0x814BA6D0` | struct | The message on screen |
| `+0x04` | `u32` | Number of values |
| `+0x18` | pointer | The values, `u16` each |
| `+0x1C` | pointer | The moment at which each one appears |
| `+0x20` | pointer | Sizes, four `i32` each: width and height in the font, then as drawn |
| `+0x24` | pointer | Places, two `i32` each, in 1280x720 |
| `0x814BA714`, `718`, `71C` | pointers | The message history: values, places, sizes. A name is written 【 】 there |
| `0x8150D4C8` | pointer | The scripts' flags: flag n is bit n & 7 of byte n >> 3 |
| `0x812C9C0C` | pointer | The scripts' variables, `u32` each |
| `0x8156EB18` | pointer[] | The loaded scripts |
| `0x8133D040` | `u32` | Which of them is the phone's |
| `0x81333720` | struct[604] | The mails, 56 bytes each |
| `0x814BDC48` | `u32` | Number of mails |
| `0x814BDEC8` | `u32` | The lit word of the mail on screen, `0xFF` for none |
| `0x814BFCE0` | `u8[5][]` | State of each mail: `+0` it has arrived, `+1` read, `+4` answered |
| `0x8112FCFC`, `0x8112FE8C` | tables | Widths of the font's cells |

### Flags

| Flag | Meaning |
| --- | --- |
| 1213 | A message is up |
| 1251 | It is typed out and waits |
| 1244 | The player has hidden the window |
| 1208, 1223 | The system menu |
| 1237 | A screen of the menu: save, load, options, TIPS, message history |
| 1810 | The message history |

### Variables of the phone

| Variable | Meaning |
| --- | --- |
| 6404 | How far it is slid in, 0 to 20 |
| 6405 | Its screen: 1 menu, 2 sent mails, 3 received mails, 4 a sent mail, 5 a received mail, 22 the draft of a reply, 24 sending, 26 a new mail, 27 a mail whose words can be answered, 28 the same with 返信する over it. 200 and up are the moves between them |
| 6410 | The mail on screen |
| 6416, 6417 | First row on screen, number of rows |
| 6420, 6421, 6422 | The draft: its mail, first row, number of rows |
| 6427 | The mail that waits for a reply, 999 for none |

### A mail's record

| Offset | Meaning |
| --- | --- |
| `+0` | 0 a mail with nothing to answer, 2 one with replies, 3 a reply of the player's |
| `+4`, `+8` | Date, time |
| `+12` | Attached picture, 999 for none |
| `+16` | Number of its first string in the phone's script: the subject, then the name, then the text |
| `+20` | The replies, one mail for each marked word, 999 for none |
| `+52` | Whose mail it is |

The phone draws a mail on a grid: cells of 24 pixels, 12 rows, the first at (907, 176), 276 wide. Cells 1 to 127 of the font take half the width. A received mail begins with a row for the date and one for the sender, a reply with one for the addressee. The subject starts 24 further right, beside its icon, in all its rows. A row ends where the next character does not fit; punctuation can start a row.

## The other MAGES. games on the Vita

This section is for the sister games (`PCSG00250`, `PCSG00434`, `PCSG00555`, `PCSG00673`). The engine's layout should be the same or close. The numbers will differ: each address, each flag, each variable, and the order of the font.

### The scripts

`gamedata/script2.cpk` holds the scripts and `gamedata/system2.cpk` the font. Both are plain CPK archives. A script begins with `SC3\0`, and the `u32` at `+4` is where its table of strings begins: one `u32` for each string, up to the `u32` at `+8`. The largest scripts are the story. One file has the TIPS and one the phone's mails.

### Text that is a film

A game of this engine can show narration that is no text at all. Here it is the opening of a new game. Before looking for such lines in memory:

1. Search the decoded strings for a few words of it, in short pieces, since a line can have commands inside it.
2. If they are not there, list `gamedata/movie2.cpk`. Its table has the films' names, and `prologue` in a name is a good sign.
3. A film is a USM file with H.264 video in its `@SFV` chunks (those whose type, the low two bits of the byte at `+15`, is 0). Joined without their headers and padding, they play in any player. A picture every two seconds shows whether the words are in it.

Start a new game from the title in the first test, and let it run without a press. Skipping the film hides this gap.

In a string, a byte with its top bit set begins a character: two bytes, the high one first, less `0x8000`. A byte below `0x80` is a command, and `0xFF` ends the string. `0x04` and `0x15` are followed by an expression that ends with 0 (skip it by its own rules, since a 0 can be inside it), and `0x0C`, `0x11`, `0x12`, `0x13` by two bytes.

In memory the message is a list of `u16`: the same characters with the bit off, and the commands as `0x8000` plus their number.

| Command | Meaning |
| --- | --- |
| 0 | Line break |
| 1, 2 | The speaker's name follows, the text follows |
| 3 | The end |
| 9, 0xA, 0xB | A word with furigana begins, its reading begins, both end. 9 and 0xB alone mark a word in a mail |
| 0x19 | The message goes on by itself |

### The character table

A character is the number of a cell in the font's picture, 64 cells of 32 pixels across. The first cells are digits, letters, punctuation and kana. The kanji come in the order in which the game first uses them, so no table from another game fits.

1. Take the font's picture out of `system2.cpk` (a GXT texture of 8 bits for a pixel).
2. Type the first 600 cells or so from the picture, and check them against a line on screen.
3. Compare every kanji cell with the kanji of a reference font, all drawn at one size. Most have one clear best match.
4. Look at each cell whose two best matches are close, beside its candidates, and at every rare kanji that comes out. Look-alikes are the usual mistakes: 日 and 曰, 着 and 養, 休 and 体.
5. Decode every string of every script and read the lines that hold the corrected cells. None should have a cell without an entry.

### The message and the places

1. Write the line on screen as cell numbers, `u16`, and search a dump of the memory for them. The history has a second copy, with the name in 【 】.
2. Search for the address of the hit. The pointer to it is a field of the message's record, which is at a fixed place in the data segment.
3. The fields after it point to lists that run beside the first. The one with rising pairs is the places. The one with four numbers for each character has the sizes, in which furigana is half as large.

The list is complete from the moment a line starts, while its characters appear one by one.

### Flags and variables

1. Take the memory in pairs of states that differ in one thing: window up and hidden, menu open and closed, history open and closed. A single bit that differs each time, in a block that a pointer in the data segment leads to, is a flag.
2. The function that tests a flag shifts its argument right by 3 and takes `& 7`. Its first instructions load the pointer to the flags. Its callers show which numbers the program itself uses.
3. The variables are found the same way with the phone in and out: one of them runs from 0 to 20 as it slides in.
4. The screen of the phone is a variable that a jump table is read by. The branches of that table are the routines that draw each screen, and the one for a mail gives the grid, the first row on screen and the table of mails.

### Things that went wrong here

- TIPS lays its text out in the message's own list, and the list keeps that text after TIPS is closed, while the window shows the message again. The profile keeps the message and its places until the flag 1213 drops or a third text comes.
- A line can change without flag 1213 being seen to drop, for example with the phone open. The list itself has to be compared.
- Places belong to the last text of their window. A mail opened a second time must be reported again, or its places go to the mail before it.
- While the player skips, texts pass in a few frames each. Reading only what stands for 8 frames leaves them out.

## How it was checked

Played in Vita3K on Linux on 2026-12-22, in the prologue from 8/5 to 8/7.

- 258 lines that were read are each the same as a line of the game's scripts, and none has a missing character. Lines with furigana, with speakers and with two rows were compared with pictures, and so were the places.
- A word was looked up in a message, in a mail, and across two rows.
- Nothing is left to click over the system menu, the message history, the hidden window, TIPS, the save and load screens and the three pages of options. The same line comes back after each, and the next one is read.
- Mails: one that scrolls with a subject of two rows, a sent one, a draft, and one with two marked words. The cursor followed the lit word, and the choice went away when 返信する came up and after the answer.
- With a choice on the phone the game opens no menu: `□`, `L` and `R` leave it as it is, and `START` and `SELECT` light their mark in the corner while the mail stays. `×` leaves the mail, and the mail and the choice go with it.

Not seen: phone calls, the later routes, and mails with a picture.

The opening film was taken out of the game's files and compared with the lines that a new game shows. The other 19 films were looked at in pictures some seconds apart, and none of them has narration.

The recordings `PCSG00146.wrap.rec`, `.covers.rec`, `.mail.rec` and `.scroll.rec` hold these rules with made-up text. Their characters come from the character table, so they replay only where it is beside the profile.
