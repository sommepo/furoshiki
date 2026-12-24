# Canvas2 ～虹色のスケッチ～ (SLPM-66264)

Script: `pcsx2/reader/profiles/SLPM-66264.lua`, program 7341CBBF (the disc's serial
`SLPM_662.64`, disc version 1.03, the DX Pack, Kadokawa Shoten / F&C FC01 2006). The same file is
in ARMSX2 Reader's assets. Title record: `titles/canvas-2.json` (VNDB v174, Jiten deck 151950, the
2004 PC game this port was made from). The regular edition is another disc (`SLPM-66265`), not
seen: the script refuses a program that is not its own.

## What is read

- Narration and dialogue in the message window, whole from the moment the game starts typing a
  line, with the player's name filled in. The game breaks rows inside words; the text is reported
  joined, with each character's cell on its own row.
- Speakers, as the name plate has them (エリス, 女の子, two at once with ＆).
- Choices on the channel `choice`, with the cursor for playing by touch (`-- reader: touch press`).
  The message under a choice keeps its places.
- The story pages (a story one of the characters wrote, told on pages of its own): the text is
  reported; the page itself is a picture, so there are no places on it.

## What is not read

- The menus (START), the backlog (L1), the name entry, the title screen, the settings, the notices
  about the memory card, films.
- The small pictures inside a line (a heart, a sweat drop): left out of the text, their room kept.

## How the game keeps its text

The scenario (`DATA/CANVAS.BIN`) is loaded whole, uncompressed, as 16-bit little-endian words. A
character is its Shift-JIS code, so its two bytes are swapped in memory and a search for ordinary
Shift-JIS finds nothing. From 0xff00 up a word is a command, with small numbers after it:

| Word | What |
| --- | --- |
| 0xff0a n, 0xff0b n | Narration begins |
| 0xff0c n | A spoken line begins; n is the speaker's number |
| 0xff01, 0xff6d | Wait for a press: the message ends |
| 0xff61 to 0xff68 | An answer of a choice, ended by 0xffff |
| 0xff2b 0xff2c | The choice comes up |
| 0xff4a to 0xff4e | The story pages |
| 0x81f1 | A row break (the character ‰). It stands inside words too, so it is not reported |
| 0x8197 four times, 0x8196 four times | The player's surname, first name |
| 0xf007 to 0xf020 | A small picture, as wide as a character |

| Place | What |
| --- | --- |
| 0x3465e0 | The message as far as it is typed, 192 bytes at most, 0xffff after it |
| 0x29fe34 | Pointer to the next free place in it; a press puts it back to the start |
| 0x29fe3c | Pointer to the next word of the scenario: what is left of the line is read from here |
| 0x3465c0 | The speaker, all 0xffff for narration |
| 0x3468c0, 0x3468d0 | The player's first name, surname, four characters each |
| 0x29fe30, 0x29fe2c | How many answers, the one lit from 0 |
| 0x3466a0 | The answers, 64 bytes apart |
| 0x3439e0 | The backlog: 50 entries of 224 bytes, +8 the speaker, +0x20 the text (not used) |
| 0x343880 | The game's state, a bit each, number n in byte n / 8 |

The bits used: 53 the message window is up, 107 the menu, 1125 a story page, 1453 a choice, 1470
the backlog.

Every character is 22 by 22. The message begins at (24, 352) of 640 by 448 and a row holds 26
characters, with no rule for stops. The answers begin at x 32, on bars 34 apart, the first at
158 - 17 times their number.

## Buttons

○ goes on, and at a choice picks the lit answer at once (the first is lit from the start; the
d-pad wraps round). ✕ hides the window, □ is the game's auto mode ("Drama"), R1 its skip, L1 the
backlog, START the menu (only once a line is typed out).

## Checks

- **Made-up recordings** beside the script, replayed by the nightly run:
  `SLPM-66264.wrap.rec` (a word split by a full row, one split by a row break, a break straight
  after a full row, a small picture left out, a line reported whole while it is typed),
  `SLPM-66264.speaker.rec` (two speakers at once, the player's names from the name entry, a line
  passed in two frames not reported, narration), `SLPM-66264.window.rec` (the menu, the backlog and
  a hidden window over a line, which comes back without a second report; the same text again as a
  new line; a story page), `SLPM-66264.choice.rec` (a choice of three, the cursor, a menu over the
  choice, the line after it). The row width, the names, the time a line must stay, the backlog, the
  hidden window, the story page, the answers' places and the small pictures were each broken in the
  script once, and a recording failed each time.
- **The app on Linux, drawn in software** (PCSX2 Reader, 2026-12-21), from a new game through the
  prologue and the first day to the first choice, an answer picked, and on to the second choice:
  - every one of the 316 lines noted on the way is a line of the scenario, letter for letter;
    lines, speakers and cells were compared with pictures at some fifteen of them;
  - narration without a speaker, spoken lines with theirs (浩樹, 霧, 柳, エリス, 女の子);
  - both choices with three answers and their cells; at the first the cursor followed the d-pad and
    the second answer was picked;
  - going on to the next choice from the first, stopping at the second with nothing picked and the
    message under it reported;
  - a click on 良 in 良くな|い, split by a full row, looking up 良い, the mark on both rows;
  - no places while the menu, the settings or the backlog is open, and a line or choice not
    reported again after them.
- **The app, with a scene set by hand** (a saved state with the scenario's pointer moved): the first
  two story pages, a line with a row break of the scenario's own, and a line with the player's
  surname in it, the last two with their cells over a picture.
- **Not seen**:
  - a story page in play (its pictures were the wrong ones in the test above);
  - a choice of two answers or of four and more (their places follow the game's own drawing code);
  - the game's own skip and auto mode over many lines, a loaded game save, another player's name;
  - a tap in play with *Play by touch* on;
  - anything past the second choice;
  - Furoshiki's PS2 core, Windows, ARMSX2 Reader.
