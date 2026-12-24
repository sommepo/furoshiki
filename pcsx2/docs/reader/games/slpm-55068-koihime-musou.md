# 恋姫†夢想 ～ドキッ★乙女だらけの三国志演義～ (SLPM-55068)

Script: `pcsx2/reader/profiles/SLPM-55068.lua`, program 3074A78D (BaseSon / Yeti, 2008). The same
file is in ARMSX2 Reader's assets. Title record: `titles/koihime-musou.json` (VNDB v369; the PC
original is 恋姫†無双).

## What is read

- Narration and dialogue, in the story, in the visits' scenes and in the endings. Rows are joined
  into one line, each character's cell on its own row. The space that narration begins with is
  left out.
- Speakers, from the name the game keeps with the message.
- The visits between chapters (拠点フェイズ, 誰のところに行きますか？), on the channel `choice`: those who
  can be visited now, then 拠点フェイズを終了する. "On to the next choice" stops there. The screen is a
  grid of portraits, so no cursor and no places are given, and a tap picks nothing on it.
- The one written choice (やっぱり魏なんだろうな / いや、呉なのかもしれない, end of chapter six), with
  its cursor for playing by touch. The game shows it only once it has been finished; on a first
  playthrough it goes on to Wei by itself. It is the only one in the scenario.

## What is not read

- The battles: their labels, orders and messages. The story's lines before and after are read.
- The system menu, the settings, the save and load screens, the history, the title screen, films.

## The engine

BaseSon's PC engine rewritten for the PS2. The disc holds the scenario as 227 plain Shift-JIS
files (`.SN`) of calls such as `MessageFlow(cons_nMsgNo_Main, "speaker@n;text@k;@w;")`, about
21,000 messages, all full width (a half-width space is widened by the game), with no furigana and
no line breaks. The longest is 97 characters.

| Place | What |
| --- | --- |
| 0x66c5c0 | The message, Shift-JIS, whole from its start (256 bytes) |
| 0x66c6c0 | Its speaker, empty for narration |
| 0x66b2f8 | Goes up with each message |
| 0x66c5a0 | Where the running statement stands in the scenario file |
| 0x2c6fd0 | The text typed so far, in the game's rows: `\r` ends a row; inside 「」 the next row begins with an added full-width space |
| 0x268544, 0x268548 | The screen's routine and its step (0 until loaded): 0x1bd130 story, 0x1e58f0 visits, 0x1ec100 choice, 0x1cef20 battle |
| 0x2687a4 | How many routines are stacked: 1, or more under the settings, save and load screens |
| 0x2c55f8 | 10 while the message's text is drawn; not when the window is put away or under the history |
| 0x2c5698 | 13 while an ending's text is drawn |
| 0x66dd70 | The step of the story |
| 0x2329c0 (15 u32) | The visits' places: 1 can be visited, 0 empty, 2 visited in this phase |
| 0x66d540, 0x232b00 (15 u32 each) | Visits made, and the most there are |
| 0x66d530, 0x66d538 | Large balls left (the first three places), small balls left (the others) |
| 0x2333f8, 0x2333fc | Pointers to the choice's two answers |
| 0x66de68 | Pointer to the choice's record, its cursor at +0x14 |

Places that mislead:

- 0x397fe0 looks like the number of the screen, but stays 1 after the settings have been closed.
- 0x2c55f8 stays 10 under the settings, save and load screens.
- A window that opens for a new scene has the last scene's message in its buffers, marked as drawn.
- The visits' places all read 1, with no balls, until the screen has loaded.

In a picture of 512 by 896 units a message's cells begin at x 36, y 698, 16.64 apart, rows 46
apart, 24 characters to a row. The choice's answers begin at x 144, y 356, 15.8 apart, rows 56 apart.

## Buttons

○ goes on, × puts the window away, △ opens the history, □ the system menu, R1 the game's auto mode,
R2 skips, START starts at the title. On the visits' screen × moves to 拠点フェイズを終了する and □ opens
the system menu. At the written choice an answer is lit from the start, ○ picks it at once, and
△, □ and × do nothing. In the endings the text goes on by itself and nothing can be opened.

## Checks

- **Made-up recordings** beside the script, replayed by the nightly run:
  - `wrap`: a word split over two rows inside 「」, and narration;
  - `scene`: the same words twice in a row, a new scene's window with the old text, an ending;
  - `choice`: the visits before they load, with one picked and after it, then the written choice;
  - `menu`: the window put away, and full screens over a line and over a choice.
  Eight rules of the script were taken out one at a time, and each time a recording failed;
  `menu` fails without either of its two hiding rules.
- **The app on Linux, drawn in software** (PCSX2 Reader, 2026-12-22):
  - From a new game to the visits after the first battle, through a visit and back to the list,
    partly with the game's skip. 59 lines of the opening, read one by one, were compared with the
    scenario file: all there, in order, with their speakers.
  - The cells drawn over pictures: messages of one and two rows, the choice and an ending.
  - The history, the hidden window, the system menu, save, load and settings, opened and closed
    over a line: nothing left to click where the text cannot be seen, the places back afterwards
    without a second report, and the next line read after the save and settings screens.
  - The system menu and the settings over the visits: no second report.
  - The same save state loaded twice, on a line and on the visits: given again each time.
  - A click on 蒸 in 蒸|れる, split over two rows, looks the whole word up.
  - "On to the next choice" stops at the visits with everybody listed.
- **Reached with edited copies of a save state**, as a normal playthrough comes to them only after
  many hours: the written choice (both answers, each going on to its own scene) and 関羽's ending
  (its first 42 messages, the same as the scenario file).
- **Not seen**:
  - chapters after the first, the other endings, the extras;
  - messages of three or four rows over a picture;
  - a game save loaded from the memory card;
  - a tap in play with *Play by touch* on;
  - Furoshiki's PS2 core, Windows, ARMSX2 Reader.
