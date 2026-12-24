# アオイシロ (SLPM-66959)

Script: `pcsx2/reader/profiles/SLPM-66959.lua`, program 4B96D0DD (the disc's serial `SLPM_669.59`,
the regular edition, Success 2008). The same file is in ARMSX2 Reader's assets. Title record:
`titles/aoi-shiro.json` (VNDB v710).

## What is read

- Narration and dialogue in the message box. The game breaks rows itself, often inside a word;
  the text is reported joined, with each character's cell on its own row.
- Speakers: the name tab's text while the tab is drawn (blank on narration).
- Choices on the channel `choice`, with the cursor for playing by touch (`-- reader: touch press`).
  The message under a choice stays up and is not reported again.

## What is not read

- The menus (□ or △: セーブ, ロード, オプション, 分岐図, 用語辞典, ジャンプ, タイトル), the
  glossary, the flowchart, the backlog, the title screen, the notices about the memory card.
- Films (`SFD/*.SFD`).

## The engine

Success's own engine, with CRI's AFS archives on the disc (`SCRIPT/SCRIPT.AFS` holds 1,128
scenario files, not plain Shift-JIS on the disc; `FONT.AFS`, `SYS_MES.AFS`, `VOICE.AFS`...). No
other game read here shares it.

The text on the screen is drawn through text objects. Two of them are found through pointers in
the program's own data, so the places below do not move:

| Place | What |
| --- | --- |
| 0x62863c | Pointer to the message's text object |
| 0x628640 | Pointer to the name tab's text object |
| object +0x36 (u8) | 1 while the object is drawn |
| object +0xb0 | Its text: Shift-JIS, ended by a zero, at most 256 bytes |
| object +0x1b0 (u32) | The text's length in bytes |
| 0x628644 | Pointer to the choice's text object |
| choice object +0xb0 | The answers: each a u16 length in bytes, then its Shift-JIS; a length of 0 ends them |
| choice object +0x1c0 (u16) | The answer lit, from 0; 0xffff until the d-pad first lights one |
| 0x628814 | 1 while the backlog is open |
| 0x628600, 0x628604, 0x628608, 0x6287b8 | Pointers to what the story draws; all four are zero on a full screen opened from the menu |

The whole message is in the buffer from the moment it starts to type out. In it:

- `#crN` (only `#cr0` met) is a row break the game placed. It falls wherever the row is full,
  so it splits words (浮か|んだ in the prologue); it is joined, never a line break.
- `#cNN` is a colour for what follows (`#c31` light blue for names and terms, `#c00` white).

The name object holds 語り手 throughout the narrated prologue but is not drawn there, so its
shown flag decides whether a line has a speaker.

Places in the 640 by 448 picture, measured from pictures: a row's first cell at x 30 (a leading
full-width space takes a cell), cells 23.75 apart, rows 28.2 apart from y 348, cells 24 high.
Half-width characters are given half a cell (none met). A choice's answers are centred on x 320,
one to a row, 55 apart; with two answers their rows' tops are at 147 and 202 (measured). A choice
of three or more is taken to stand around the same middle (not measured).

## Buttons

○ goes on. At a choice ○ picks nothing until the d-pad has lit an answer (seen). △ and □ open
the game's menu; L1 opens the backlog; START is the quick save and SELECT the quick load; L2
switches the game's auto mode on and off. No button was found that hides the message window.

The script takes the places of the text away under the backlog and the full screens opened from the
menu, and gives them back without a new report. The menu itself leaves the text in view. Do not use
0x298524 for this: it goes from 2 to 1 on a full screen and stays 1 back in the story.

## Checks

- **Made-up recordings** beside the script, replayed by the nightly run:
  `SLPM-66959.wrap.rec` (a spoken line whose word 学校 is split by `#cr0`, with a colour code),
  `SLPM-66959.narration.rec` (narration while the name object holds a name it does not draw, a
  speaker, the window closing, a line passed in two frames not reported),
  `SLPM-66959.choice.rec` (a choice of two over a message, the cursor moving, the choice gone;
  a recording does not hold the cursor's reports, only the answers and their cells),
  `SLPM-66959.menu.rec` (a message and a choice under the backlog and a full screen, and back). The
  first two and the last
  were seen to fail with their rule broken (a line break for `#cr0`; the speaker taken without the
  shown flag).
- **The app on Linux, drawn in software** (PCSX2 Reader, 2026-12-21): from a new game through the
  prologue, the opening film, the bus and the walk up to the temple (some 300 messages, most
  passed with ○) to the first choice (覚えがあるのは赤い椿 / 既視感がないことも……) and a line past it:
  - narration in the narrated prologue and after it, with no speaker;
  - spoken lines with their speakers (梢子, 綾代, 葵);
  - colour codes taken out (眉唾, 伊邪那伎命);
  - the cells over pictures: one-, two- and three-row messages and the choice's answers;
  - nothing reported during the opening film or at the title (the window's flag is 0);
  - the choice reported with both answers, the cursor -1 before the d-pad, then 0 and 1 and back;
  - ○ with no answer lit picking nothing, then the d-pad to the second answer and ○ going on
    with that answer's own line (the first answer leads to a different one);
  - going on to the next choice from a few lines before it, stopping with the choice up and
    nothing picked;
  - a click on 浮 in 浮か|んだ, split by the game's row break, looking up 浮かぶ, the mark on
    both rows.
- **The menus** (the app on Linux, 2026-12-22): the backlog, save, options and the flowchart, opened
  and closed over lines and the first choice, with the story read on afterwards; the glossary only
  by its values in memory. In two runs of eleven lines no line in view was taken for covered.
- **Not seen**:
  - a choice of three or more answers (their rows' places are a guess);
  - the game's own skip, a loaded game save;
  - furigana and half-width characters (none met);
  - a tap in play with *Play by touch* on (the presses it sends were sent by hand);
  - anything past the first choice;
  - Furoshiki's PS2 core, Windows, ARMSX2 Reader.
