# STEINS;GATE 線形拘束のフェノグラム (PCSG00250)

- **Title:** STEINS;GATE 線形拘束のフェノグラム (5pb. / MAGES., PS Vita, 2013)
- **ID and version:** `PCSG00250`, 1.00
- **Module NID:** `EAA927FE`
- **Profile:** `vita3k/reader/profiles/PCSG00250.lua`
- **Character table:** `PCSG00250.charset`, beside the profile. Without it the profile stops with a message that names the file.

## What is read

- Narration and dialogue, with speakers and furigana. Every character has its place in the picture.
- Scenes that write over the whole screen, one text under the other. Each text is read when it appears, and all of them can be clicked until the page is cleared.
- Phone calls. Their lines are ordinary messages.
- The phone's mails: received mails, sent ones, and the draft of a reply. They go out on the channel `mail`, with their subject as the first row, and their words can be clicked on the phone. A mail is read again each time it is opened, under the same id.
- The words that a mail offers for a reply, on the channel `choice`, with the lit word as the cursor. The scripts have no other kind of choice.

## What is not read

- The TIPS, the message history, the system menu and its screens.
- The phone's menus, mail lists, contacts and settings.
- What the game's skip runs through. A text is read after 8 frames on screen.
- The dots over an emphasised word. The game stores them as furigana made of `•`; the word is read without them.
- The scenario's name at its beginning, which is a picture, and words in the films: the credits, the songs' openings, and the English title and number that open each scenario. None of the 30 films in `gamedata/movie.cpk` has narration (looked at in 12 pictures each).

## Controls

| Button | What it does |
| --- | --- |
| `○` | Goes on; in the phone, opens or confirms |
| `×` | Hides the window; in the phone, goes back; stops the skip |
| `△` | Opens the phone |
| `□` | System menu. It does nothing while a mail offers its words |
| `L` | TIPS. It does nothing while a mail offers its words |
| `SELECT` | Automatic mode |
| `START` | Skip |
| `Up` / `Down` | Move between a mail's marked words, or scroll it |

## Memory map (`EAA927FE`)

Addresses are Vita3K's. All of them are in the program's second segment, which begins at `0x810E9000` there, so on a Vita an address is `reader.module("data").base` plus the address less `0x810E9000`.

| Address | Type | Meaning |
| --- | --- | --- |
| `0x81468B90` | struct | The message on screen |
| `+0x04` | `u32` | Number of values |
| `+0x18` | pointer | The values, `u16` each |
| `+0x1C` | pointer | The moment at which each one appears |
| `+0x20` | pointer | Sizes, four `i32` each: width and height in the font, then as drawn |
| `+0x24` | pointer | Places, two `i32` each, in 1280x720 |
| `0x81468BD4` | pointers | The message history. A name is written 【 】 there |
| `0x814BFC84` | pointer | The scripts' flags: flag n is bit n & 7 of byte n >> 3 |
| `0x8126C8E8` | pointer | The scripts' variables, `u32` each |
| `0x8151EA38` | pointer[] | The loaded scripts |
| `0x812ECA30` | `u32` | Which of them is the phone's |
| `0x812E3110` | struct[521] | The mails, 56 bytes each |
| `0x8146DC40` | `u32` | Number of mails |
| `0x8146DD28` | `u32` | The lit word of the mail on screen, `0xFF` for none |
| `0x8146FC98` | `u8[5][]` | State of each mail: `+4` answered |

The flags, the phone's variables and screens, a mail's record and the mail's grid are those of 比翼恋理のだーりん (`PCSG00146`), number for number. They are listed below.

| Flag | Meaning |
| --- | --- |
| 1213 | A message is up |
| 1251 | It is typed out and waits |
| 1244 | The player has hidden the window |
| 1208, 1223 | The system menu |
| 1237 | A screen of the menu: load, options, TIPS |
| 1810 | The message history |

| Variable | Meaning |
| --- | --- |
| 3338 | Row of the system menu: 0 history, 1 quick save, 2 quick load, 3 save, 4 load, 5 options, 6 TIPS, 8 trophies, 9 back to the title |
| 6404 | How far the phone is slid in, 0 to 20 |
| 6405 | Its screen: 1 mail menu, 2 sent mails, 3 received mails, 4 a sent mail, 5 a received mail, 11 a call, 20 main menu, 22 the draft of a reply, 24 sending, 27 a mail whose words can be answered, 28 the same with 返信する over it, 40 the draft with 送信する over it |
| 6410 | The mail on screen |
| 6416 | First row on screen |
| 6420, 6421 | The draft: its mail, first row |

A mail is drawn on a grid: cells of 24 pixels, 12 rows, the first at (907, 176), 276 wide.

### Pages of text

A text in the window starts at (164, 522). A page starts at (126, 86), and each text on it starts 54 or 92 pixels below the one before. A spoken line can stand alone in the middle of the picture.

The message's list has only the newest text. Between two texts of a page flag 1213 drops for one or two frames, and at the end of the page for about 16. The last text of a page ends with command 8 in place of 3. The profile keeps a text on the page while the next one comes after a short drop, below it and with the same left edge.

## The other MAGES. games on the Vita

This section is for the sister games still to come (`PCSG00434`, `PCSG00555`, `PCSG00673`). It goes with the same section in the notes of `PCSG00146`, which explains the scripts' format, the character table and how each address is found from nothing. Here is what a second game added.

### Start from a game that is read already

The two games share an engine down to the numbers of the scripts. Same in both:

- the layout of the message's record, of a mail's record and of the text commands
- the flags 1208, 1213, 1223, 1237, 1244, 1251 and 1810
- the phone's variables 6404 to 6427, its screens, and the mail's grid

Different in both: every address, the build's NID, the character table and the number of mails. So test the known flags and variables first, and search only for those that fail. The flags of the message and the menu are the most likely to be the same again. The phone belongs to these two games: STEINS;GATE 0 is set with a newer phone, and CHAOS;HEAD NOAH and CHAOS;CHILD choose in other ways, so look for their choices from the beginning.

### Find the addresses by comparing the two programs

This took minutes where a search in memory takes hours.

1. Take the code of both programs from memory (the first segment of each) and disassemble it as Thumb.
2. For an address that the known profile uses, list the functions of the known program that name it. An address is put together by `movw` and `movt`.
3. Write each function as a list of its instructions with registers and numbers left out. Its partner in the new program is the function with the most similar list. Take only partners that are at least 85% alike.
4. Line up the two lists. Where the known function names the address, the new one names the address you want.
5. Several functions should agree. The numbers of flags and variables can be compared in the same way.

Check each result by what it holds. The number of mails came out wrong here (59): the count of records in the mail table was 521, and a search for that number beside the other fields gave the right place. With the wrong count most mails were not read, and nothing reported an error.

### Where the files are

They are not always in `script2.cpk` and `system2.cpk`. Here the scripts are loose files, `gamedata/script/*.scr`, one for each scene, and the font is in `gamedata/system.cpk`: two pictures without a GXT header, 8 bytes and then 2048x1440 pixels of 8 bits. The cells are again 32 pixels, 64 in a row.

The first 524 cells (digits, letters, punctuation, kana) have the order of `PCSG00146`, with a few signs added. The kanji begin after them in an order of their own. Copy the first part, and check it against the picture.

### Commands that were new

| Command | Meaning |
| --- | --- |
| 8 | The end of a text that is the last of its page |
| 0x11, 0x12 | Move the text down or across, two bytes follow. The places in memory have it applied already, and in memory no argument follows |
| 0x1E | Stands at the beginning of a word with furigana (after 9) when the word is emphasised. Its furigana is one `•` for each character |

A reader of furigana that expects the word right after command 9 finds nothing at 0x1E and puts the dots in the text.

### Reach any scene at once

The games have few saves to start from, and Vita3K has no save states. With loose script files a scene is reached by a copy: in the test installation, put the script of the wanted scene in place of the first one, and choose the start of a new game. Search the decoded strings first for a scene that has what you want to see (command 9 for furigana, 0x1E, 8). Keep the original file and put it back.

The skip stops at texts that have not been read. The options have スキップモード 全て, which takes it through everything.

### Things that went wrong here

- A flag can drop for one frame. Asked a few times a second from outside, flag 1213 seemed to stay set through a page. Counted in the profile, frame by frame, it dropped between every two texts.
- `○` does nothing on a question of the system (はい, いいえ) until a direction is pressed, since no answer is lit at first.
- `×` hides the window, and the window stays hidden until the next press. A test that presses `×` once too often sees no text.

## How it was checked

Played in Vita3K on Linux on 2026-12-22: the first scenario from a new game and from a save, and the beginnings of three others (るか, 至 and the later 至), reached by the copy of a script described above.

- 249 messages were read, some of them twice. Each is the same as a line of the game's scripts, but for the emphasised word that showed the dots to be a fault, which was put right and read again. None has a missing character.
- In a new game and in one continued from a save: lines with speakers, furigana, lines of two rows, pages of up to four texts, and a mail with three marked words, from the list to the answer. Their places were compared with pictures. Only in a new game: a phone call, a spoken line alone in the picture, an emphasised word.
- A word was looked up across two rows in a message (店舗) and in a mail (聖戦).
- `tools/lookup-check.py`, which clicks the first and last kanji of every row, had no failure on any kind of page. In the window: 3 lookups on one row, 4 on two rows. On a full page of four texts: 9. On a spoken line alone in the picture: 2. In the phone: 19 in a mail and 7 in its choice, 20 in the mail scrolled, 10 in a draft, 10 in a sent mail. Three characters had no entry, each the second one of a compound (発売, 広告, 屈託). In its pictures the marks are around the words.
- A new game was watched from START on the title without a press. The scenario's name (走査線上のジキル) comes first, as a picture, and then the first line, which is read. There is no narration before it.
- Nothing is left to click over the system menu, the message history, the options, the save and load screens, TIPS and the hidden window: over a line in both kinds of game, and over a page in a new game. The same text comes back after each, and the next one is read.
- Mails: one that the story opens beside a line, one that scrolls, a sent one, a draft, and the one with marked words. The cursor followed the lit word, and the choice went away when 返信する came up and after the answer. While the words are offered, `□` and `L` open nothing.

On Windows with a Radeon 8060S, on 2026-12-24: opening TIPS closed the program until `vita3k/reader/patches/amd-half-conversion.patch`. Since then TIPS opens and closes, by `L` and from the system menu, and the next message is read. The words of the title menu (START, LOAD, EXTRA, SYSTEM) were missing before the patch and are there with it.

Not seen: lookups during a phone call (its lines are ordinary messages), the other scenarios, mails with a picture, a call or an emphasised word after loading a save, and a real Vita.

The recordings `PCSG00250.wrap.rec`, `.covers.rec`, `.mail.rec`, `.scroll.rec` and `.page.rec` hold these rules with made-up text. Their characters come from the character table, so they replay only where it is beside the profile.
