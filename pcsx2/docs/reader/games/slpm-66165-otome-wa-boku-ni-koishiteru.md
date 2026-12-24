# 乙女はお姉さまに恋してる (PS2, SLPM-66165)

Script: `pcsx2/reader/profiles/SLPM-66165.lua` (the same file in ARMSX2 Reader's profiles).
Program `D1B6EB1D`, disc version 1.00 (`VER = 1.00` in `SYSTEM.CNF`). Recordings beside it:
`SLPM-66165.dialogue.rec`, `SLPM-66165.furigana.rec`, `SLPM-66165.wrap.rec`, and
`SLPM-66165.choice.rec`.

## What is read

The message window (narration and dialogue, with speakers and furigana) and story choices (on
the `choice` channel, with the cursor reported for touch play and *On to the next choice*).
Each character has its cell in the 640×448 picture, including words wrapped across two rows.

Not read: the title screen, the system menu (セーブ, ロード, コンフィグ, ゲームをやめる,
もどる), the backlog screen, and chapter title banners.

## The engine

Alchemist / Caramel Box's PS2 visual novel engine (`/CD.BIN`, `/SLPM_661.65`). The entire
active script is loaded into EE RAM. Text commands have opcode `0x0025` (`+0: u16 opcode`,
`+2: u32 line_id`, `+6: u16 word_count`, `+8: Shift-JIS string`). Each line begins with
`n<speaker>m<body>` (empty speaker `nm` for narration). A trailing `k` keeps the window open
for a continuation `0x0025` command without a new `n...m` header. Furigana is inline as
`<base_ruby>`.

When displaying a line, the engine formats it with its exact visual row wraps into a buffer at
`0x01EA6860`: each row begins with `m` (normal row) or `M` (row containing furigana, shifted
down by 11 px to leave room for the ruby) and ends with `d`.

Key addresses in EE RAM:

| Address | What it holds |
| --- | --- |
| `0x002B3124` | UI mode: `0` normal play, `1` system menu (`□`), `2` backlog (`△`), `3` window hidden (`×`). |
| `0x002B314C` | Pointer to the current `0x0025` text command in the loaded script. |
| `0x002B3238` | `1` while the message window is visible and waiting for input; `0` while typing out or during choices. |
| `0x01EA6860` | Engine's pre-wrapped display buffer (`m`/`M` rows, `d` end, `<base_ruby>` furigana). |
| `0x002B3330` | Pointer to the `0x0023` SELECT payload: `u16[count]` branch IDs followed by `count` entries of `[u16 word_len][Shift-JIS text]` (each advancing by `word_len * 2` bytes). |
| `0x002B3334` | `1` while a choice is active, `0` otherwise. |
| `0x002B333C` | 0-based choice cursor (`0xFFFFFFFF` before the d-pad highlights an answer). |
| `0x002B3340` | Number of answers in the active choice. |

A message is reported once `0x002B3124 == 0`, `0x002B3238 == 1`, and the `(ptr, buf)` key
stays unchanged for four frames (`SHOWN_FRAMES = 4`), so lines passed during a skip are not
emitted. Opening the system menu, backlog, or hiding the window withdraws the layout and
restores it on close without re-emitting.

### Layout (640×448 space)

- **Message window**: box `{ 24, 326, 592, 114 }`, text origin `x = 41`, `y = 334`, full-width
  pitch `21`, half-width `10.5`, row pitch `23`, ruby row extra top padding `11`, glyph height
  `22`. Visual wraps (`dm`/`dM`) omit newlines so split words look up intact across rows.
- **Choices**: centered horizontally around `x = 246`, starting at `y = 110` with vertical step
  `45`, pitch `24`, and glyph height `22`.

## Buttons

○ confirms and advances, × hides the message window (and cancels in menus), □ opens the system
menu, △ opens the backlog, START toggles auto mode, and Up/Down move in menus and choices.

## How it was checked

- **Made-up recordings**, replayed with `tools/replay.py`:
  - `SLPM-66165.dialogue.rec`: spoken line with speaker, 4-frame debounce, system menu /
    backlog / window-hide withdraw and restore without re-emit, skip suppression, inline `k`
    continuation keeping the speaker, and narration.
  - `SLPM-66165.furigana.rec`: `M` ruby row with `<漢字_かんじ>` emitting ruby spans and
    extra row padding.
  - `SLPM-66165.wrap.rec`: `m...dm...d` row wrap splitting `学校` across rows 0 and 1 with
    no newline in the emitted text.
  - `SLPM-66165.choice.rec`: two-answer `0x0023` SELECT payload, cursor `-1 -> 1 -> 0`, and
    hiding under the system menu.
- **Live play in PCSX2 Reader on Linux without a display** (2026-12-21), from a new game on
  chapter 1 through the opening narration, furigana lines, spoken dialogue with speakers, the
  opening movie, and the dormitory scenes to the first choice (`後ろから支えよう` /
  `声を掛けよう`):
  - Narration, speakers (`女生徒`), and furigana (`<基督_キリスト>`) reported and verified
    against screenshots.
  - Live dictionary lookups: split word `湿った` (`湿る`) across rows 0 and 1, furigana word
    `基督教` (`キリストきょう`), and both choice answers (`支えよう` → `支える`,
    `声を掛けよう` → `声を掛ける`), with highlight boxes checked over screenshots.
  - Choice cursor verified (`-1` before d-pad, `1` after Down, `0` after Up), and *On to the
    next choice* (`next-choice`) stopped cleanly on the choice from the line before.
  - System menu (`□`), backlog (`△`), and window hide (`×`) withdrew the overlay and restored
    it on close without re-emitting.

Not seen: choices with three or more answers, inline `k` continuations in live play, later
chapters and endings, Furoshiki (the one program), ARMSX2 Reader on Android, and Windows.
