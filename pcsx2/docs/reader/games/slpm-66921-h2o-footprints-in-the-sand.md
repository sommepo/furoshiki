# H2O+ -FOOTPRINTS IN THE SAND- (SLPM-66921)

- **Title:** H2O+ -FOOTPRINTS IN THE SAND- (Kadokawa Shoten / Regista / Makura, PS2, 2008)
- **Serial:** `SLPM-66921`, disc version 1.00
- **Build ID:** `24103057`
- **Profile:** `pcsx2/reader/profiles/SLPM-66921.lua` (copy in `armsx2/ARMSX2/app/src/main/assets/reader/profiles/SLPM-66921.lua`)

## What is read

- Dialogue and narration lines in the bottom message window (plain Shift-JIS with Regista `%` control codes).
- Proportional per-character glyph cells read directly from the game's drawn layout table (`0x00DBD910`), wrapping seamlessly across rows so split words look up intact.
- Speaker names parsed from the prefix before `「`, `『`, or `（`, skipping the speaker's glyphs at the front of the layout table.
- Full-screen `%FS ... %FE` pages (such as the opening visual-effect notice), reported without glyph cells.
- Choices (`0x00DC3B60`), including all answers, per-answer glyph x-offset tables, live cursor tracking (`0xFF` unlit -> `0..count-1`), and the 32 px left shift of the highlighted bar.

## Memory map (`24103057`)

| Address | Type | Meaning |
| --- | --- | --- |
| `0x00D88890` | `cstr` | Current message buffer (Shift-JIS with `%` control codes, empty during transitions and choices) |
| `0x00D88814` | `u8[2]` | `+0`: `1` while the window is hidden (`×`, also under the system menu); `+1`: `1` while the system menu or the backlog is open. The message and the choice stay in memory meanwhile |
| `0x00DBD910` | struct | Drawn glyph layout table: `+0` `x0`, `+4` `y0`, `+0x30` char count, `+0x68` entries of `0x34` bytes (`+0x10` in-use flag, `+0x18` signed `x`, `+0x20` bearing, `+0x21` width) |
| `0x00DC3B60` | struct | Choice state: `+0` `u8` active (`1` while up), `+2` `u8` cursor (`0xFF` unlit), `+3` `u8` answer count |
| `0x00DC3DF4` | `cstr[8]` | Choice Shift-JIS answer strings, 64-byte stride |
| `0x00DC4174` | struct[8] | Per-answer glyph x-offset objects, `0x240`-byte stride (`+0x1C` char count, `+0x24` `s32[]` x offsets) |

## Controls

- `○`: confirm / advance
- `×`: hide message window / cancel
- `□`: system menu (Title / PowerOff / Save / Load / QuickSave / QuickLoad / TextLog / Option / Help)
- `△`: backlog (`TextLog`)
- `START`: auto mode
- `Up` / `Down`: move in menus and choices

## Not read

- Title screen, system menu, save/load screens, backlog screen (`△`), CG/scene gallery.
- No furigana markup was encountered in the prologue through the first choice.

## How it was checked

The coordinator of the PS2 batch played it in PCSX2 Reader on Linux on 2026-12-22, from save states
in the first part of the game: about eleven lines, three speakers and the choice of two answers matched the picture. With the system menu (□), the backlog (△) and the hidden window (×)
opened over a line and over the choice, nothing is left to click, and the places and the cursor
come back afterwards without the line being reported again. `SLPM-66921.menu.rec` holds that rule.

Not tested: a loaded game save, ARMSX2 Reader, Furoshiki's PS2 core and Windows.
