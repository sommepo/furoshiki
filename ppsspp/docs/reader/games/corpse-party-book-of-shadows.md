# コープスパーティー Book of Shadows (PSP)

5pb./Team GrisGris, 2011. Disc **ULJM-05909**; `EBOOT.BIN` checksum `3F80672D`
(`reader.build_id`). Profile: `assets/reader/profiles/ULJM05909.lua`. It hooks nothing.
LunaHook and Agent have no entry for this disc. The engine is the one of STEINS;GATE for the PSP
([steins-gate.md](steins-gate.md)).

## What is read

- **The message window**: each line once it is complete and has been up for four frames, with the
  speaker as the name plate shows it and a cell for every character. The text of examined places
  in the search scenes comes through the same window.
- **Choices**: every answer, their places and the lit one. No answer is lit until the d-pad is
  pressed. The line under the choice can still be pointed at.

## What is not read

- The opening's subtitles: they are part of a film's picture.
- The menu (△), the message log (□), the map (L), items, victims' name tags, the title screen.
- What the player skips through.

## How the game keeps its text

The program is not relocatable, so all of this is at fixed places:

- `0x089852e2` is the line: Shift-JIS, the speaker in front as 【name】, commands that begin with a
  percent sign (`%N` new row, `%K%P` wait and new page, `%K%p` before a choice). There is no
  furigana. The long dash is written with 0x84a5 and 0x84a7.
- `0x0898463c`: the lowest byte is 1 when the line is all there. **When a choice opens, this
  becomes 0 and the line's first byte is cleared while the line stays on screen**, so the script
  keeps the places that it read before.
- `0x08984538` is 0x101 while the window is on screen. Without 0x100 the player has hidden it
  (cross); without 1 the menu or the log is up.
- `0x0913c64e` is the list of drawn characters: 88 bytes each, the code first, the rectangle (left,
  top, right, bottom, two bytes each) at +64. Lines use the records from 704 and from 960 in turn,
  answers the records from 1200. The font is not of one width and the game wraps rows itself, so
  the places have to be taken from here.
- `0x08984650` is the choice: 1 while it is up; the box at +0x0e, +0x12, +0x16, +0x1a; +0x20 is 1
  when an answer is lit, +0x22 which one, +0x24 how many there are; from +0x38, 16 bytes for each
  answer, its first record and its length.
- `0x09c0f502` is the table of name plates, from `DATA.BIN` in `SCENE00.AFS`: 【name in the
  script】, a zero, the text of the plate, a zero. Names that end in Ｎ are thoughts and show the
  plain name; names that end in ？ show ？？？; some ghosts have an empty plate.

## Buttons

Circle goes on, cross completes the line or hides the window, triangle opens the menu, square the
log. In a search scene the d-pad moves the pointer, circle examines and L opens the map.

## How it was checked

- **Furoshiki on Linux** (the real game, 2026-12-26): from the first scene to the first choice (407
  lines, compared with the order of the script on the disc: none missing), the choice, some 60 lines
  after it, then search scenes: the infirmary, classroom 3-A, the wires in the corridor. Lines
  with and without a speaker, thoughts, lines of two rows.
- **The first choice** (謝る/謝らない): the line under it, the cursor, the window hidden and shown
  again, the menu and the log opened over it, a loaded state. It is reported once.
- **Lookups** (`tools/lookup-check.py`): a line of two rows and the choice; the marks sit on the words.
- **Furoshiki on Android** (Lenovo Y700, a test copy of the app): touch goes on and picks the answer
  that was tapped, for both answers of the first choice; a word that runs over two rows is looked up
  and marked on both.
- **Tests**: `ULJM05909.choice.rec` (made-up text): plates from the table, a row that the game
  wraps and one the script begins, the window hidden, a choice of three with the menu over it.
- **Not seen**: a choice of three or more answers and a ？？？ plate in the game itself (the plate's
  text was read from the game's own table), chapters after the first, an ending.
