# Soul Link EXTENSION (SLPM-66437)

- **Title:** Soul Link EXTENSION (Interchannel / Navel, PS2, 2006)
- **Serial:** `SLPM-66437`, disc version 1.00
- **Build ID:** `C35083A5`
- **Profile:** `pcsx2/reader/profiles/SLPM-66437.lua` (copy in `armsx2/ARMSX2/app/src/main/assets/reader/profiles/SLPM-66437.lua`)

## What is read

- Dialogue and narration lines in the bottom message window (pure Shift-JIS, pre-wrapped with ASCII `'d'` (`0x64`) marking visual row breaks; continuous text is emitted without newlines so words wrapped across rows look up intact).
- Speaker names via the 1-based speaker ID table at `0x001F0B10` (0 = narration).
- Choices (all answers, centered box origin read from RAM, and live 0-based cursor tracking including unlit `-1`).
- Layout withdrawal and non-re-emitting restoration across the system menu (`□`), backlog (`△`), and hidden message window (`×`). A choice is withdrawn under the menu and the backlog too; `×` does not hide it.

## Memory map (`C35083A5`)

| Address | Type | Meaning |
| --- | --- | --- |
| `0x01E14A00` | `u32` | Message state: `0` = closed/cutscene, `1` = typing out, `2` = waiting for input |
| `0x01E14A1C` | `u32` | 1-based speaker ID (`0` = narration) |
| `0x01E14A30` | `u32` | Pointer to current script command |
| `0x01E14A3C` | `cstr` | Pre-wrapped Shift-JIS display text (`'d'` = row break) |
| `0x001F0B10` | `u32[]` | Speaker name Shift-JIS pointer table (index 0 = NULL) |
| `0x01E3229C` | `u8` | Message window visible (`1` = shown, `0` = hidden with `×`) |
| `0x01E322B8` | `u8` | System menu (`□`) open (`0` = closed, non-zero = open) |
| `0x01E5035E` | `u8` | Backlog (`△`) idle (`1` = normal play, `0` = backlog open) |
| `0x01E506E4` | `u32` | Choice active flag (`1` = on screen, `0` = closed) |
| `0x01E506E8` | `u32` | Choice answer count |
| `0x01E506F0` | `u32` | Choice text area left X (640x448 space) |
| `0x01E506F4` | `u32` | Choice text area top Y (640x448 space) |
| `0x01E0C8B4` | `u32` | Choice 0-based cursor (`0xFFFFFFFF` = unlit) |
| `0x01E0C8B8` | `cstr[8]` | Choice Shift-JIS answer strings, `0x100`-byte stride (not cleared after closing) |

## Text format and layout

- Script text is pure Shift-JIS with no ruby/furigana markup (readings appear inline in parentheses).
- Narration indents by one fullwidth space (`　`), which is kept for cell column alignment and omitted from the start of emitted text.
- Message window cells (640x448): `left = 29`, `top = 328`, `pitch = 21` (`10.5` narrow), `row_pitch = 24`, `height = 22`, `box = { 16, 316, 608, 120 }`.
- Choice cells (640x448): origin `(CHOICE_X + 2, CHOICE_Y + 2)`, `pitch = 21.5` (`10.75` narrow), `step_y = 24`, `height = 22`.

## Controls

- `○`: confirm / advance
- `×`: hide message window / cancel
- `□`: system menu (SAVE / LOAD / OPTION / EXIT GAME / BACK)
- `△`: backlog
- `START`: auto mode
- `Up` / `Down`: move in menus and choices

## Not read

- Title screen, system menu, save/load screens, backlog screen, CG/scene gallery.
- No furigana or full-screen NVL pages were encountered in the prologue through the first choice.

## How it was checked

The coordinator of the PS2 batch played it in PCSX2 Reader on Linux on 2026-12-22, from save states
in the first part of the game: about thirteen lines, two speakers and the choice of three answers matched the picture. With the system menu (□), the backlog (△) and the hidden window (×)
opened over a line and over the choice, nothing that is covered is left to click, and the places and the cursor
come back afterwards without the line being reported again. `SLPM-66437.menu.rec` holds that rule.

Not tested: a loaded game save, ARMSX2 Reader, Furoshiki's PS2 core and Windows.
