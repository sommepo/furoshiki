# リトルバスターズ！ Converted Edition (PS2, SLPM-55203)

Script: `pcsx2/reader/profiles/SLPM-55203.lua` (the same file in ARMSX2 Reader's profiles).
Program `72ACBFBB`, disc version 1.00 (`VER = 1.00` in `SYSTEM.CNF`). Recordings beside it:
`SLPM-55203.dialogue.rec`, `SLPM-55203.wrap.rec`, and `SLPM-55203.choice.rec`.

## What is read

The message window (narration and dialogue, with speakers) and story choices (on the `choice`
channel, with the cursor reported for touch play and *On to the next choice*). Each character
has its cell in the 640×448 picture, including words wrapped across two rows.

Not read: battle minigame status and log text, the title screen, the system menu (環境設定,
音量設定, ステータス, セーブ, ロード, タイトルへ戻る), the backlog screen, and the date badge.
The script has no furigana.

## The engine

Prototype's LucaSystem (`SCRIPT.PAK`, `FONT.PAK`, `BGCG.PAK`, `CHARCG.PAK`, `EVENTCG.PAK`,
`OTHCG.PAK`, `PARTS.PAK`, `BATTLE.PAK`, `GM.PAK`, `PT.PAK`, `SOUND/VOICE1.PAK`). Although
Prototype also ported planetarian (`SLPM-66472`), Little Busters! Converted Edition uses a
different script and memory layout (compressed Shift-JIS in a static expanded buffer rather
than plain Shift-JIS pages in `SCRIPT.PAK`).

## How the game keeps its text

`SCRIPT.PAK` is loaded into EE RAM. Instructions are variable-length word-aligned bytecode
(`0x18` and `0x19` are `TALK` / voiced `TALK`; `0x1C` is `SELECT`). When a line runs, the
engine copies it into a static buffer at `0x0049DCB0` with speaker IDs (`` `1 ``, `` `2 ``...)
expanded to `$t<speaker>$d` and string variables (`$1`, `$2`) substituted.

The message buffer uses Prototype's compressed Shift-JIS:
- Single bytes `0xA1..0xDF` map to hiragana and Japanese punctuation (`。`, `「`, `」`, `、`,
  `・`, `を`, `ぁ..っ`, `ー`, `あ..ん`, `゛`, `゜`).
- Double-byte Shift-JIS (`0x81..0x9F`, `0xE0..0xFC`) encodes kanji, dakuten/handakuten kana,
  katakana, and full-width symbols.
- `$t<name>$d` at the start gives the speaker; `$S<nnn>` sets text speed/size.

Key addresses in EE RAM:

| Address | What it holds |
| --- | --- |
| `0x0049DCB0` | Static buffer of the current expanded line (compressed Shift-JIS, NUL-terminated). |
| `0x00410EE8` | Pointer to the current line inside loaded `SCRIPT.PAK` (distinguishes repeated lines). |
| `0x00410FB4` | `1` while the message window is visible and waiting for input; `0` while typing out, in battles, under the backlog, during choices, and on the title screen. |
| `0x004136F0` | Non-zero while the system menu (`START`) is open (also covers choices). |
| `0x00412800` | Number of answers while a choice is up (`0` when no choice is active). |
| `0x0041281C` | 0-based cursor index of the active choice. |
| `0x004129C4` | Float top Y coordinate of the first choice bar in 640×448 space (`170.0` for two choices). |
| `0x004129E4` | Choice answers in plain Shift-JIS, separated by `$d`. |

A message is reported once `0x00410FB4 == 1` and the `(ptr, raw)` key stays unchanged for four
frames (`SHOWN_FRAMES = 4`), so lines passed during a skip are not emitted. Opening the system
menu or backlog withdraws the layout and restores it on close without re-emitting.

### Layout (640×448 space)

- **Message window**: box `{ 8, 340, 624, 104 }`, text origin `x = 18`, `y = 351`, full-width
  pitch `24`, half-width `12`, row pitch `28`, glyph height `24`, 25 full-width characters per
  row. Wrapped rows start at column 0 (including dialogue starting with `「`), and visual wraps
  omit newlines so split words look up intact.
- **Choices**: each answer bar is staggered `+16` px in X and `+44` px in Y from the previous
  one, starting at `x = 92`, `y = top_y + 10`, with pitch `24` and height `24`.

## Buttons

○ confirms and advances, × cancels, START opens the system menu, □ opens the backlog, L1 steps
back one line, and Up/Down move in menus and choices.

## How it was checked

- **Made-up recordings**, replayed with `tools/replay.py`:
  - `SLPM-55203.dialogue.rec`: compressed Shift-JIS decoding, `$t<speaker>$d` extraction,
    `$S020` stripping, 4-frame debounce, system menu hide/restore without re-emit, and backlog
    hide/restore.
  - `SLPM-55203.wrap.rec`: 25-character row wrap splitting `学校` across row 0 and row 1 with
    no newline and row 1 starting at column 0.
  - `SLPM-55203.choice.rec`: two-answer choice in plain Shift-JIS separated by `$d`, staggered
    layout cells, cursor movement `0 -> 1`, and hiding under the system menu.
- **Live play in PCSX2 Reader on Linux without a display** (2026-12-21), from a new game on
  May 13 through the dormitory opening, the cafeteria scenes and Kengo/Rin vs. Masato battles,
  to the first choice on May 14 (`しばらく見守る` / `声をかける`) and the following cat scene
  with 鈴:
  - Narration and spoken dialogue with speakers (`声`, `恭介`, `鈴`) reported once each and
    verified against screenshots.
  - Live dictionary lookups: `帰ってきた` (`帰ってくる`), split narration word `覚める` across
    rows 0 and 1 (`が…続いて聞こえてきた喜びに打ち震える声で目が覚め` / `る。`), split
    quoted dialogue word `猫じゃらし` across rows 0 and 1 (`猫じゃら` / `しだ」`), and both
    choice answers (`見守る` in `しばらく見守る`, `声をかける` in `声をかける`), with highlight
    boxes checked over screenshots.
  - Choice cursor verified (`0` on `しばらく見守る`, `1` on `声をかける` after Down), and
    *On to the next choice* (`next-choice`) stopped cleanly on the choice from the line before.
  - System menu (`START`) and backlog (`□`) withdrew the overlay and restored it on close
    without re-emitting.

Not seen: choices with three or more answers, `$1`/`$2` variable substitutions in live play,
later routes and endings, baseball/battle minigame text, Furoshiki (the one program), ARMSX2
Reader on Android, and Windows.
