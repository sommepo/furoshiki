# I/O (SLPM-66272)

Script: `pcsx2/reader/profiles/SLPM-66272.lua`, program 88ADAF64 (the disc's serial
`SLPM_662.72`, disc version 1.02, Regista / GoodNavigate 2006). The same file is in ARMSX2
Reader's assets. Title record: `titles/i-o.json` (VNDB v96, Jiten deck 123719).

## What is read

- Narration and dialogue in the message window. The game breaks rows itself, often inside a
  word; the text is reported joined, with each character's cell on its own row. A line break of
  the scenario's own (`%N`) is reported as one.
- Speakers: the name in front of the opening 「 (the game draws it in a tab above the window).
  Narration in 『』 and 【】 has no speaker.
- The opening's English epigraphs (drawn over the whole screen), without cells.
- Choices on the channel `choice`, with the cursor for playing by touch (`-- reader: touch press`).
  The message under a choice stays up and is reported once, before it.

## What is not read

- The menus (□), the backlog (△), the glossary, the title screen, the notices about the memory card.
- Films (`MOVIE/*.PSS`).

## The engine

Regista's own engine, with CRI's AFS archives on the disc (`BG.AFS`, `CHR.AFS`, `EV.AFS`,
`MAC.AFS`, `VOICE.AFS`...) and ADX sound. No other game read here shares it. The places below
are in the program's own data and were the same after a fresh start.

| Place | What |
| --- | --- |
| 0xed0608 | The message: Shift-JIS with `%` commands, ended by a zero; empty with no window and while a choice is up |
| 0xed0590 | Two bytes: +0 is 1 while the window is hidden (×, also under the system menu), +1 is 1 while the system menu or the backlog is open; the message and the choice stay in memory meanwhile |
| 0xf06390 | The table of the characters drawn: +0 and +4 the box's corner, +0x30 how many characters |
| table +0x68 | One entry of 0x34 bytes a character: +0x10 1 while in use, +0x18 its x from the corner, +0x20 its glyph's bearing, +0x21 its width |
| 0xf42550 | The choice: +0 1 while up, +2 the answer lit from 0 (0xff until the d-pad first lights one), +3 how many answers |
| 0xf427e4 | The answers: Shift-JIS, 64 bytes apart |
| 0xf42b64 | Each answer's object, 0x240 apart: +0x1c its length in characters, +0x24 each character's x |

The commands in the message:

- `%N` a line break; `%K`, `%P`, `%O` waits (the buffer holds the message without its last
  `%K%P`).
- `%TSnnn ... %TE` a term of the glossary: the text between is read, the command left out.
- `%Cxxxx`, `%ASnn`/`%AE`, `%WSnnn`/`%WE`, `%LC`, `%LR` colour, animation, alignment: left out.
- `%FS ... %FE` text over the whole screen (the epigraphs): reported without a layout.

The font is proportional. The table has no row numbers: a new row begins where x goes back. A
speaker's name is drawn first, in its tab, and its entries come first in the table: the script
skips as many entries as the name has characters. A character's cell is as wide as the step to
the next one on its row. Rows are 26 apart (measured). Where the table does not match the text
(never met) the cells fall back on a grid of 24 by 26 from (34, 344), 23 to a row.

A choice's answers are boxes in a row going down to the right. Measured with two and four
answers: the boxes step right by 98 / count from x 89.2, their rows 64.2 apart around y 146.1,
and the lit answer moves 34 to the left. A choice of three is taken to follow the same rule (not
measured).

Under the system menu, the backlog and with the window hidden the script takes the places of the
message and the choice away, and gives them back afterwards without a new report.

## Buttons

○ goes on. At a choice ○ picks nothing until the d-pad has lit an answer (seen); the d-pad wraps
round. □ opens the system menu, × hides the message window, L1 starts auto mode. △ opens the
backlog; □ in the backlog lists the choices made. While auto mode is on, a button may only end it.

## Checks

- **Made-up recordings** beside the script, replayed by the nightly run:
  `SLPM-66272.wrap.rec` (a glossary term 学校 split across rows, a `%N` line break, a spoken
  line with the name's entries skipped), `SLPM-66272.narration.rec` (narration, 『』 without a
  speaker, a line passed in two frames not reported, a bracket inside narration that is not a
  speaker, the window empty for a while, an epigraph), `SLPM-66272.choice.rec` (a message, the
  window empty for a moment before a choice of two, the cursor moving, the choice gone, the next
  line), `SLPM-66272.menu.rec` (a message and a choice under the system menu, a hidden window and
  the backlog, and back). Each was seen to fail with a rule of the script broken (the row pitch, the answers'
  step, the time a message is kept while the buffer is empty, the check for a menu).
- **The app on Linux, drawn in software** (PCSX2 Reader, 2026-12-21): from a new game through
  the epigraphs, the prologue, the first choice (four answers), the opening film and the
  morning scene to the second choice (two answers), some 230 messages:
  - narration, with no speaker, also in 『』 and 【】;
  - spoken lines with their speakers (イシュタル, 真佑実, 真佐実, エージェント, 浩介, ？？);
  - the cells over pictures: a narration of three rows, a spoken line in the red window with
    its name skipped, the answers of both choices with the lit one moved;
  - nothing reported during the opening film;
  - the first choice reported with four answers, the cursor -1 before the d-pad, then following
    it, an answer picked and the choice gone;
  - going on to the next choice, stopping at the second choice with nothing picked and the
    message under it reported;
  - a click on 選 in 選ばれ|て, split by the game's row break, looking up 選ばれる, the mark on
    both rows;
  - the places the same after the app was started anew.
- **Not seen**:
  - a choice of three answers (its places follow the rule above);
  - furigana and half-width text in the window (none met);
  - the game's own skip, a loaded game save;
  - a tap in play with *Play by touch* on;
  - anything past the second choice;
  - Furoshiki's PS2 core, Windows, ARMSX2 Reader.
- **The menus, the backlog and the hidden window** (the app on Linux, 2026-12-22): each opened and
  closed over a line, a spoken line and the second choice; nothing was left to click while open, and
  the places and the cursor came back without a second report.
