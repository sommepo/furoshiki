# ef - a fairy tale of the two. (SLPM-55241)

Script: `pcsx2/reader/profiles/SLPM-55241.lua`, program E25788A9 (the disc's serial `SLPM_552.41`,
disc version 1.03, COMFORT / minori). The same file is in ARMSX2 Reader's assets. No character
table is needed and the script sets no hooks. Title record: `titles/ef.json` (VNDB v88, Jiten deck
152904: the PC game, whose two parts are both on this disc). The program names its saves after
`SLPM-55240`, the other edition, which was not seen. The script refuses a program that is not its
own.

## What is read

- Narration and dialogue in the message window, whole from the moment the game starts typing a
  line, with each character's place. The game breaks rows inside words, so the text is reported
  joined.
- Speakers, as the name plate has them (紘, 景, みやこ, 犬), without its brackets and padding.
- Choices on the channel `choice`, with the cursor for playing by touch (`-- reader: touch press`).
- The voiced lines of the scenes drawn like a film. These scenes have black bars with the
  narration in the lower one, and the game leaves the voiced lines out of the picture. The words
  are in memory all the same, so they are reported without places while the voice speaks.

## What is not read

- The menus, the backlog, the game's yes or no questions, the title screen, the settings, films.
- Readings. The game has no furigana. A few words have their reading in brackets after them, as
  part of the line, and they are reported that way.

## How the game keeps its text

`DATA.BIN` holds the scenario with every byte inverted (XOR 0xFF), so a search of the disc for
Shift-JIS finds nothing until it is inverted back. It is loaded a scene at a time. Its commands are
pairs of 32-bit words; `19 x` pushes a string and `51 28` or `f2 28` shows a message from a name, a
text, a number and a voice. In memory the strings are plain Shift-JIS.

| Place | What |
| --- | --- |
| 0xA104C0 | Pointer to the first sprite of the message, 0 when there is none |
| 0xA104C5 | 1 while the message window is up |
| 0xA10584 | The message's number in the scenario |
| 0xA10588 | The message, ended by 0 |
| 0xA10770 | The speaker in 【】, padded with wide spaces; the first byte is 0 for narration |
| 0xA6AB40 | Pointers to the first sprite of each answer, 0 after the last |
| 0x1CE3EAC | How many answers, on the interpreter's stack |
| 0x1CE3EBC | The answer lit from 0, -1 for none, on the same stack |
| 0x4B10E0 | The sprites, 256 bytes apart |
| 0x4AD388 | The font's cache, 8 bytes a character: its code (u16, so the two bytes are swapped), how many use it, its place in the texture |
| 0x1F1741C | The backlog, 0x344 bytes an entry (not used) |

A sprite:

| Offset | What |
| --- | --- |
| +0 | Flags. Bit 1 of a list's first sprite: the list is hidden |
| +4 | x, y, width, height, 16 bits each, in a picture of 640 by 448 |
| +12 | The colour; the last byte is the alpha, 0 for a line left out of the picture |
| +20 | The character's entry in the font's cache. In a list's first sprite, a record that has that pointer at +32 |
| +24 | The next sprite |

An answer is never copied as a string, so its characters are taken from its sprites.

The codes in a line: `%n` a row break (119 in the whole scenario, most of them inside a word),
`%x02` and `%x01` around a dash drawn at double width (one ― in the scenario, reported as ――),
`%w` and `%h` with two digits for the size of the characters.

A row of the window holds 26 characters, 22 apart; a row of a film scene holds 24, 20 apart. A
break comes one character earlier where the next row would begin with a mark such as a comma.

## Buttons

○ goes on and picks the lit answer. At a choice no answer is lit until the d-pad moves, and ○
picks nothing before that. ✕ hides the window, △ opens the backlog, □ the menu, START saves at
once into the quick save, L1 skips, R1 is the auto mode. The menu does not open in a film scene,
and lines there wait for the voice. Skipping covers only lines already read until *Skip* is set to
未読 on the menu's *System* page. The opening film, after message 445, cannot be passed the first
time.

## Checks

- **Made-up recordings** beside the script, replayed by the nightly run: `SLPM-55241.wrap.rec` (a
  word split by a full row, one split by a row break code, a padded name, the wide dash, the size
  codes, a line passed in eleven frames not reported), `SLPM-55241.window.rec` (a window hidden and
  shown again without a second report, a voiced line of a film scene, the same words as a new
  line), `SLPM-55241.choice.rec` (two answers read from their sprites, the cursor, a menu over the
  choice, the line after it). Each of 13 rules was broken in the script once, and a recording
  failed each time.
- **PCSX2 Reader on Linux, drawn in software** (2026-12-22), from a new game to message 3820, past
  the second choice, much of it with the game's skip:
  - the opening in the church, the first choice (景と話を続ける, 宮村を追いかける), the second
    answer picked and some 80 lines after it, the second choice (景の様子を見に行く, そのまま帰る),
    the second answer picked and the lines after it;
  - 48 lines in a row after the first choice compared with the scenario on the disc: all there,
    in order, letter for letter;
  - the places drawn over pictures of a film scene, the window with two rows, and a choice;
  - the cursor following the d-pad at both choices;
  - going on to the next choice from the first to the second, stopping with nothing picked;
  - a click on 取 in 取|る, split by a full row, looking up 取る, the mark on both rows;
  - no places under the backlog, a hidden window or the menu over a choice, and no second report
    after them (on the save page and the settings only the game's own mark that the window is
    hidden was looked at, in memory);
  - the game's skip: of 40 lines run through, one was reported.
- **Not seen**: a choice of more than two answers, a loaded save of the game's own, the four lines
  with size codes and those with their reading in brackets, a tap with *Play by touch* on, the other
  fonts of the *System* page, anything past message 3820, ARMSX2 Reader, Windows, Furoshiki.
