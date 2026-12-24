# Canvas ～セピア色のモチーフ～ (SLPS-25223)

Script: `pcsx2/reader/profiles/SLPS-25223.lua`, program 476050AA (the disc's serial `SLPS_252.23`,
disc version 1.02, Cocktail Soft / NEC Interchannel 2003). The same file is in ARMSX2 Reader's
assets. Title record: `titles/canvas.json` (VNDB v175, Jiten deck 131658). The engine is not
Canvas 2's: nothing of that script applies here.

The script needs its character table, `SLPS-25223.charset`, beside it for some fifty kanji (see
"The font"). Without the table those characters are reported as 〓 and the rest reads as usual.

## What is read

- Narration and dialogue in the message window, whole from the moment the game starts typing a
  line, with the player's name filled in. The game breaks rows inside words; the text is reported
  joined, with each character's cell on its own row.
- Speakers: the game writes them at the head of the line as 【name】. The name is taken out of the
  text and reported as the speaker.
- Choices on the channel `choice`, with the cursor for playing by touch (`-- reader: touch press`).
  The message under a choice keeps its places.

## What is not read

- The menus (START), the backlog (□), the help (△), the notice about printing (SELECT), the name
  entry, the title screen, the day changes, films.
- The small pictures inside a line (hearts, drops of sweat, a puff of breath): left out of the
  text, their room kept.
- A full-width space that falls on a row break: the game drops it itself.

## How the game keeps its text

The scenario (`SCRIPT.PAK`) is uncompressed Shift-JIS. `$N` and `$A` in it stand for the names of
the player and of 美咲, and `$n` is a row break. The game copies a line to a buffer with the names
filled in, then gives it to the window, which types it out.

| Place | What |
| --- | --- |
| 0x1c8f08 | 0 once the message is given to the window |
| 0x1c8f0c | The message, `$n` at its row breaks, a zero after it |
| 0x1c8ff4 | Pointer to the state of the story: +0x6e5cc the scene's number, +0x6e5dc the address of the line shown |
| 0x1c92c8 | 1 while the window is up (0 in the backlog and between scenes) |
| 0x1b9480 | Not 0: the texts are hidden |
| 0x1b953c, 0x1bae3c, 0x1ac858, 0x24dbe0 | Not 0: the help, the notice about printing, the menu, a page of the menu is up |
| 0x1c7c00, 0x1c7c14, 0x1c7c24 | A choice is up, the answer lit from 0, the first answer shown |
| 0x1c7cc0, 0x1c7cc4 | How many answers, the answers, 50 bytes apart |

The scene's number and the line's address together make the report's id, so the same words said
again are a new line, and a line paged back to is the same one.

Every character is 24 wide (half that for one byte), a row 28 high, in 640 by 448. The message
begins at (44, 348). A row holds 22 characters, and some punctuation hangs over as a 23rd. The
last answer's row ends at y 312, with the others above it, from x 44.

## The font

The font has the kanji of Shift-JIS's first level at their own codes. The few others that the story
needs are drawn at the codes from 0x989f to 0x98e6, in an order of the game's own, so plain Shift-JIS
gives a wrong kanji there. The table was read from the font by drawing every one of those codes in
the message window; the words they stand in all over the scenario agree with it. 0x98dd to 0x98e5
are the small pictures. The scenario uses no code of this range that the table lacks.

## Buttons

○ goes on, ✕ goes on and cuts effects short; at a choice both pick the lit answer at once (the first
is lit from the start; the d-pad wraps round). ↑ pages back, R1 is the mode for paging back, L1
skips, L2 pages fast, R2 shows the picture alone, □ is the backlog, △ the help, START the menu,
SELECT prints.

## Checks

- **Made-up recordings** beside the script, replayed by the nightly run: `SLPS-25223.wrap.rec` (a word
  split by a full row, three rows, a line not yet given to the window, one-byte characters, a small
  picture, a code the table lacks), `SLPS-25223.speaker.rec` (names, narration, brackets inside
  narration, a bracket never closed), `SLPS-25223.window.rec` (each page over a line, which comes
  back without a second report; the same words as a new line; a line passed in two frames not
  reported; a line paged back to), `SLPS-25223.choice.rec` (three answers, the cursor, the menu over
  them, nine answers with the first scrolled away). They replay the same with the table and without
  it. Twenty rules were each broken in the script once: a recording failed for nineteen. The
  cursor's number is not kept in a recording, so that rule was checked in the app alone.
- **The app on Linux, drawn in software** (PCSX2 Reader, 2026-12-22), from a new game through the
  prologue to the first choice (three answers) and the second (four), an answer picked, and 24 lines
  further:
  - 304 different lines noted: 302 are lines of the scenario as they stand, two lack only a space
    that the game drops at a row break. That comparison cannot show a wrong kanji of the font's own
    codes, so those were read from pictures. Two of the lines have a small picture and none has a
    kanji of the table. The lines after the second choice were read again with the table;
  - lines, speakers and cells compared with pictures at some forty lines;
  - at the first choice the cursor followed the d-pad and wrapped round;
  - no places while the help, the backlog, the menu, the save page or the notice about printing is
    open, and the line or choice not reported again after them;
  - going on to the next choice from after the first, stopping at the second with nothing picked;
  - a click on 繰 in 繰|り返される, split by a row, looking up 繰り返す, the mark on both rows.
- **The app, with a line set by hand** (a saved state with another line of the scenario in the
  buffer): eight lines with the font's own codes (珈琲, 華奢, 綺麗, 涎, ゔ, the small pictures),
  each the same as on the picture.
- **Not seen**:
  - a kanji of the table in ordinary play (only in the lines set by hand);
  - the game's own skip and automatic modes over many lines, a loaded game save, another player's
    name;
  - a choice of five answers or more, or one that scrolls (their places follow the game's own code);
  - a tap in play with *Play by touch* on;
  - anything past the lines after the second choice;
  - Furoshiki's PS2 core, Windows, ARMSX2 Reader.
