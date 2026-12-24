# 君が望む永遠 ～Rumbling hearts～ (PS2)

SLPM-65155, disc version 1.05, program C9F682E3 (PrincessSoft, 2003). Both PS2 readers use `SLPM-65155.lua`. It reads
memory once a frame and needs no character table.

## What is read

- Dialogue and narration, once the arrow at the end of a page is up.
- Speakers. The game writes `【名】` before the words; the script takes it out of the text.
- Choices on the channel `choice`, without their numbers, and the cursor for playing by touch.
- The places of the characters are the game's own, so a word split across two rows is marked on
  both.

## What is not read

- The menus, the message history, the title screen, films, and text that is part of a picture.
- The game has a text mode at 0x3e65fc that adds messages to a page instead of clearing the window.
  It was 0 in everything played, and the script does not handle it.
- Furigana: none was seen.
- A message longer than three rows goes on to another page, sometimes in the middle of a word. Each
  page is read when it is shown, so the two halves of such a word cannot be looked up as one.

## How the game keeps its text

The text is Shift-JIS with three codes: `\w` is a pause, `\n` a new row (always after the end of a
sentence in what was seen) and `\p` the end. All places are in the program's own data.

| Place | What |
| --- | --- |
| 0x2e2800 | u32, how many entries the list of shown messages has. It stops at 500; then the oldest entry makes room |
| 0x3efa00 | the entries, 1032 bytes each: the string (1024), then the voice's number. A page that goes on with a message is an entry with what is left of it |
| 0x2e2838 | u32, the characters drawn since the window was cleared |
| 0x2ab950 | the characters' sprites in drawing order, 232 bytes each: x and y as u16 at +12, the state at +34 (1 shown, 3 while the window is hidden) |
| 0x3ee0d8 | twelve marks of 12 bytes: u8 at +1 in use, u16 at +2 which. 1 is the arrow, 0 the message history, 2 the menu, 3 the quick save notice |
| 0x47c948 | u16, how many answers the choice has, 0 while there is none |
| 0x47c94a | u16, the answer the cursor is on, from 0 |
| 0x46d9b8 | the answers, 1224 bytes each: u8 at +1 always offered, the text at +3 |
| 0x3e69e8 | a bit for each answer that is offered, 16 to a 4-byte word |
| 0x4c7778 | u8, which list is up. The menus put theirs on the story's, which is 0 (0xefa0 bytes a list) |
| 0x63e87c | u32, the buttons pressed in this frame; 0x5000 is up and down |

A row holds 21 characters 26 apart, from (33, 326) with 30 between rows. The game moves some
characters to keep a row from starting with a small kana or a stop, so the script takes the
places from the sprites.

No answer is lit when a choice comes up, and ○ then picks none. Only the program's stack says
whether one is lit, so the script looks for a press of up or down. In a state loaded with
the first answer lit, the cursor is reported as on none until the next direction.

The limited edition, SLPM-65154, is another program. It was not looked at.

## Buttons

○ goes on, △ hides the window, □ opens the message history, SELECT the menu, START makes a quick
save, R1 is auto mode, and L2 skips while held. The title screen wants START.

## How it was checked

Four made-up recordings beside the script: `wrap` (a word on two rows, a new row), `page` (a
speaker kept on a second page, then none), `window` (the history over a page, a page skipped, the
same words twice with a full list) and `choice` (an answer that is not offered, the history, the
menu and the hidden window over a choice). Each rule was broken once and its recording changed.

In PCSX2 Reader on Linux, drawn in software:

- The opening from a new game, about 60 lines, then held skip to the first choice (the sports day,
  July 6). Nothing was reported while skipping.
- 24 lines after the first answer and 18 after the second choice (the fireworks), with 12 and 13 of
  them compared with pictures: words, speakers, row breaks and pages.
- Both choices with the cursor on none and on each answer; ○ with none lit picks nothing. After
  the menu, the history and the hidden window, the choice and its cursor came back.
- 平常心 looked up in an answer, and やがる across two rows with both parts marked.
- Going on to the next choice from shortly before the first one, which stopped with it up.
- Auto mode.

The second chapter and later, the routes, Windows, Android and playing by touch were not tried.
