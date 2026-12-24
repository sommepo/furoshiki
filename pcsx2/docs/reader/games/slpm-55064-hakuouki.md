# Hakuouki: Shinsengumi Kitan (`SLPM-55064`)

- **Title**: 薄桜鬼 〜新選組奇譚〜 (*Hakuouki: Shinsengumi Kitan*)
- **Disc ID**: `SLPM-55064` (Japan, PS2, 2008, Otomate / Idea Factory)
- **Program build ID**: `04130B2F`
- **Profile**: `pcsx2/reader/profiles/SLPM-55064.lua` (no hooks, frame polling)

## Engine and memory layout

The game uses Idea Factory / Otomate's STCM2 scripting engine. Text is stored in Shift-JIS with `#` command tags (`#n` for line breaks, `#Speed[...]`, `#Effect[...]`, `#Scale[...]`, `#Color[...]`, `#Pos[...]`).

- **`S_Window` (`0x010e3720`, stride `0x40c` = 1036 bytes)**: window array; entry 0 (`main_win`) holds the story dialogue box.
  - `+0x00`: `actnum` (`s8`, `6` when active, `-1` on the title screen)
  - `+0x01`: window name (`"main_win"`)
  - `+0x15`: Shift-JIS text with `#` tags
  - `+0x343`: `open` (`u8`, non-zero while open)
  - `+0x370`: visibility (`u8`, `1` while visible, `2` while hidden with Cross or covered by the backlog with L1)
- **`S_Speaker` (`0x001e2590`) / `SPEAKER_STATE` (`0x001e25ae`)**: Shift-JIS speaker name (up to 30 bytes) and `s8` state (`0` when the speaker nameplate is shown, `-1` / `0xff` for narration).
- **`st_SelectProc` (`0x01bb8be0`) / `st_SelectData` (`0x01bb8c80`, stride `0x40` = 64 bytes)**:
  - `SELECT_PROC + 0x08`: choice count (`u16`, 1–8)
  - `SELECT_PROC + 0x0a`: cursor index (`s16`, `-1` before the player moves the cursor, then `0..count-1`)
  - `SELECT_PROC + 0x93` (`0x01bb8c73`): active flag (`u8`, `1` while a choice is open, `0` before or after — the count at `+0x08` stays stale after dismissal)
  - `SELECT_DATA + i * 0x40 + 0x04`: entry active flag (`u8`, `1`)
  - `SELECT_DATA + i * 0x40 + 0x05`: Shift-JIS choice text (prefixed with a full-width space, trimmed by the profile)

## Layout

Measured in `640 × 480` screen space:
- Dialogue box: `{ 8, 344, 624, 118 }`, text at `(48, 360)`, `24 × 22` glyphs, line pitch `30`, 23 full-width columns per row.
- Choices: left-aligned at `x = 221`, `24 × 22` glyphs, row pitch `49`, centered vertically around `y = 231`.

## Verified

- Title screen: nothing emitted.
- Prologue through Chapter 1's first and second choices: spoken dialogue with speaker names (including default protagonist name `雪村　千鶴`), narration without speaker, two-row lines with `#Color[...]` tags, hiding the text box (Cross), opening the backlog (L1), on-character dictionary lookup on dialogue rows and choices, choice cursor tracking (`-1 -> 0 -> 1`), and dismissing choices back to dialogue.
- Not tested: glossary (`覚書`) screens, chapter title cards, and save/load/settings menus.
