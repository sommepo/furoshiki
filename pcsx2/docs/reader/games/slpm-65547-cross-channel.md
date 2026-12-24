# CROSS†CHANNEL ～To all people～ (SLPM-65547)

Script: `pcsx2/reader/profiles/SLPM-65547.lua`, program A4C3A09B (the disc's serial `SLPM_655.47`).
The same file is in ARMSX2 Reader's assets. Title record: `titles/cross-channel.json` (VNDB v66).

## What is read

- Narration and dialogue in the message box, with the game's own row breaks.
- Full-screen pages of narration: each message once, the earlier messages of a page kept in their
  windows, a new page starting afresh.
- Speakers: the text before 「 when a message ends with 」 (the game draws `名「…」` inline, so the
  name's characters are on the screen and are part of the cells).
- Choices on the channel `choice`, with the cursor for playing by touch (`-- reader: touch press`).
- The cells are the game's own glyph places, so a word split across two rows is marked on both.

## What is not read

- The backlog, the menus, the save and load screens, the title screen.
- Films (`MOVIE/*.PSS`).

## The engine

The script commands are KID-style (`%K` wait, `%P` end of page, `%p` the message just before a
choice, `%N`/`%n` newline, `%LC` centre, `%FS`…`%FE` a broadcast style, `%D` a second speaker
in the same message), but the structures in memory are not those of the Ever17, Remember11 or
Never7 scripts. The whole script (`SN.BIN`, compressed on the disc) is unpacked in memory.

All places below are in the program's own data (`.bss`/`.sbss`), so they do not move.

| Place | What |
| --- | --- |
| 0x1e4854 | Pointer to the current message: Shift-JIS with its `%` commands |
| 0x1e4720 (u16) | The newest live glyph entry, 0xffff for none |
| 0x173ad88 | The glyph pool: 160 entries of 40 bytes |
| 0x1e4850 | 1 while a choice waits |
| 0x1e4890 | The number of answers (kept after the choice) |
| 0x1e493c | Script position just past the answers |
| 0x1e47fc (i32) | The answer lit, from 0; -1 until the d-pad first lights one |
| 0x1e48f8 | What is up: 1 a message, 2 one typing out, 3 a choice, 10 the window hidden, 20 the backlog, 30 the menu (□), 50 the skip menu (R1), 100 and up a screen opened from a menu (110 load, 130 options, 140 sound) |

A glyph entry: +0 glyph number (0x10000 set while it fades out), +4 fade value (0 to 0x88, or
0x10000 and above while it waits for the glyphs before it), +8 x and +10 y (u16) in the 640 by
448 picture, +14 the previous entry (u16, 0xffff for none). The fade stops where it is once the
game waits for the button, so a script must not wait for the full value. Box rows start at
(32, 326), 26 apart; full-width glyphs stand 24 apart. A page's first row is at y 100 with the
same pitch.

The answers' glyphs are added to the same list after the message's. In the script, each answer
is a u16 (0x8000 + its number), a u16, a u32 jump target and a zero-ended string, after a
`31 80` command; the script reads them backwards from 0x1e493c.

## Buttons

× hides the window, △ opens the backlog, □ and R1 open menus along the top of the picture.
The script takes the places of the text away while the window is hidden and under the backlog and
the screens opened from a menu, and gives them back without a new report. The menus along the top
leave the text in view, so it can still be looked up there.

○ goes on. At a choice ○ picks nothing until the d-pad has lit an answer (seen). The game
quick-saves at each choice.

## Checks

- **Made-up recordings** beside the script, replayed by the nightly run:
  `SLPM-65547.wrap.rec` (a speaker and a word broken across two rows, the last glyph still
  appearing), `SLPM-65547.page.rec` (a page growing and then cleared), `SLPM-65547.choice.rec`
  (a choice whose answers come after the message, the cursor moving, the choice gone),
  `SLPM-65547.menu.rec` (a message and a choice under the backlog, a hidden window and the options,
  and back).
- **The app on Linux, drawn in software**, from a new game through the first two choices:
  - narration on pages and in the box;
  - a speaker;
  - a `%FS` line, its cells matching a picture;
  - the first choice (two answers), its cells on the answers' rows;
  - ○ with no answer lit picking nothing;
  - presses following the reported cursor, picking the second answer and going on with its
    branch;
  - a word at a row's end clicked and looked up, marked on both rows;
  - going on to the next choice from after the first one to the second (three answers),
    stopping with nothing picked.
- **The menus** (the app on Linux, 2026-12-22): the backlog, the hidden window, the menu and the
  options, over a line and over the second choice; and a state loaded twice, which gives its line
  again.
- **Not seen**:
  - a `%D` message with two speakers;
  - half-width characters (a glyph's width is taken from the next one's place);
  - furigana (none met);
  - the game's skip and auto modes;
  - a loaded game save;
  - anything past the second choice;
  - Furoshiki's PS2 core, Windows, ARMSX2 Reader.

## Notes for the next person

- Going on to the next choice stops on the `%p` message under a choice, as it should. Afterwards
  the development channel's `status` shows no choices, though the choice was reported and the
  cursor works: the shared session clears a choice when the held message is sent again after the
  run. The script therefore reports a choice only after the message under it.
- Windows are closed by their part number. A loop over a Lua table with `pairs` closed them in
  an order that changed between runs, and the recordings did not replay the same.
