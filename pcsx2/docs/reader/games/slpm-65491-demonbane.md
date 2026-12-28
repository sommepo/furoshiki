# 機神咆吼デモンベイン (SLPM-65491)

Script: `pcsx2/reader/profiles/SLPM-65491.lua`, program AC5F56F2 (the disc's serial `SLPM_654.91`,
Nitroplus / Digiturbo / Kadokawa Shoten, 2004). Title record: `titles/demonbane.json` (VNDB v231;
its Jiten deck is the PC original's, 斬魔大聖デモンベイン). The DX Pack (SLPM-65490) and the budget
reissue (SLPM-66379) are other discs, not seen: the script refuses a program that is not its own.

## What is read

- Narration and dialogue, in every one of the ten text windows. A page that grows with each press
  is reported a part at a time, and each part keeps its own places.
- Speakers. The game draws no names; they come from the voice tag before a speech. A note in
  brackets after the name (アル（通信）) is left out. A speech without a voice has no speaker.
- Furigana, as the game shows it. Dots beside characters are stress and are left out.
- Choices on the channel `choice`, with the cursor for playing by touch (`-- reader: touch press`).

## What is not read

- The menus, the backlog, the memory card's screens, films, chapter titles and other words that are
  part of a picture.
- Lines passed with the game's own skip (R1 held): they do not stay long enough to be read.

## How the game keeps its text

The scripts are in `SCRIPT/SCRIPT.PCK` (396 files), enciphered on the disc by a repeating key of 32
bytes that is subtracted from each byte. In memory a script is whole and plain: Shift-JIS with tags.

| Tag | What |
| --- | --- |
| a blank line | The message ends |
| `<K>` | Wait for a button; what follows is added to the same page |
| `<R TEXT="...">` ... `</R>` | Furigana |
| `<VOICE NAME="..." SRC="...">` | The voice of the speech after it, with who speaks |
| `<BOX type="n">` | Which text window |
| `<CHOICE HREF="..." TEXT="...">` | An answer and where it leads |
| `//` | A comment to the end of the row |

| Place | What |
| --- | --- |
| 0x7c1980 | What the game is doing (below); the one before at +1 |
| 0x7c19c2 | The script file's name |
| 0x7c1a60 | The script's text, 0x14000 bytes at most |
| 0x7d5a60 | Pointer: how far it has been read |
| 0x7d5a64 | Pointer: where the message on the page begins |
| 0x7dd27c | How many characters have been typed out |
| 0x7dd872 | The page's characters, 0x10a apart, 300 at most: +4 how solid, +5 set where the page ends, +8 the two bytes, +10 its furigana |
| 0x202f48 | Pointer to the text window in use; the ten are at 0x7dc700, 0x124 apart: +0 number, +2 shown, +4 x, +8 y, +0xc width, +0x10 height, +0x14 to +0x16 margins |
| 0x7dc480 | How many answers; from +4, 0x7c apart: +0 lit, +4 x, +8 y, +0x1a the text |
| 0x202f38 | The routine the controller goes to: 0x138340 once a choice's answers are up |
| 0x91eb80 | The settings: +0xa skip, +0xc auto, +0x2b the place of the windows (1 4:3, 2 wide: windows 0 and 5 are 10 higher, window 8 is 8 lower) |

What the game is doing: 1 loading a script, 2 main menu, 3 running, 4 waiting for a button, 6 to 8
waiting for something else, 9 text hidden, 10 choice, 12 options, 13 system menu, 14 to 18 extras,
19 memory card, 20 loading, 21 backlog, 22 voice settings, 50 ending.

A character is 22 wide and a row 30 high, on a picture of 640 by 448. A row wraps when the next
character would pass the right margin; 、。, small marks and closing brackets stay at the end of a
full row. The script also breaks rows inside sentences, so those are reported joined.

The game reads a script in two loops, and the script here follows both. Between texts (at the start
of a page and after a `<K>` or `<WAIT>`) it carries out any tag and passes over blank lines, and the
next text goes on the same page. Inside a text a blank line ends the message, and so does any tag
but `<K>`, `<R>`, `<SE>`, `<VOICE>` and `<WAIT>`. About 75 pages go on past such a tag.

The program on the disc has its symbols, which is where the names of these places came from.

## Buttons

○ goes on, ✕ hides the text, △ the options, □ auto mode, SELECT the system menu, L1 the backlog, R1
held skips, START skips a film.

## Checks

In Furoshiki on Linux, with the console's own picture and the cells drawn over it:

- From a new game to the first choice: all 294 pages are the script's text, each with the right
  speaker. Later scenes up to the second chapter were reached by skipping.
- Text windows 0 to 3 and 5 to 9, with one row and with several, with portraits, a word split over
  two rows, furigana, a page that grows, and a page that goes on past a tag. Window 4, which the
  game uses eight times, was not seen.
- Words looked up by clicking: on three pages and in the first choice, one word across two rows.
- The text hidden, the backlog, the options and the system menu over a line and over a choice:
  nothing can be clicked, and the text comes back without being reported again.
- Auto mode, loading a state, and the windows moved in the system menu while a line stands.

Not seen: chapters 3 and later, the endings, Windows and Android.

Recordings beside the script, all made up: `page`, `wrap`, `menu`, `choice` and `tags`.
