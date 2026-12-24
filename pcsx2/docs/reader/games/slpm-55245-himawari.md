# ひまわり -Pebble in the Sky- (SLPM-55245)

- **Title:** ひまわり -Pebble in the Sky- (Himawari: Pebble in the Sky; Kadokawa Shoten / Regista / blank-note, PS2, 2009)
- **Serial:** `SLPM-55245`, disc version 1.01
- **Build ID:** `EDF50C60`
- **Profile:** `pcsx2/reader/profiles/SLPM-55245.lua` (copy in `armsx2/ARMSX2/app/src/main/assets/reader/profiles/SLPM-55245.lua`)
- **Engine:** Regista's, as I/O (`SLPM-66272`) and H2O+ (`SLPM-66921`), with other addresses

## What is read

- Dialogue and narration in the message window, with the speaker's name apart.
- The second story, which is told on full pages. The parts of a page add up on the screen. Each
  part is a line of its own, and all the lines of the page keep their places until it is cleared.
- Choices, with the lit answer. No answer is lit until the d-pad is used.
- The place of every character, from the game's own tables. A word split by the end of a row is
  looked up whole. The places follow the game's setting for the window's position, also for a line
  that is already up.

The game writes a few readings as text, 西邦《さいほう》. They stay in the line as the game shows
them. There is no furigana.

## Memory map (`EDF50C60`)

| Address | Type | Meaning |
| --- | --- | --- |
| `0x00B04FE4` | `u8[2]` | `+0`: 1 while the window is hidden (✕, also under the menu); `+1`: 1 while the menu, a screen opened from it or the backlog is up. The message and the choice stay in memory meanwhile |
| `0x00B05060` | `u32` | Where in the scenario the current part ends. Tells two parts with the same words apart |
| `0x00B05064` | `cstr` | The current part, Shift-JIS with `%` commands. Empty between messages and under a choice |
| `0x00B63A60` | `cstr` | The same part. It stays under a choice |
| `0x00B5DE6C` | struct | The characters on the screen: `+0x30` how many, `+0x50` how many rows, from `+0x6C` entries of `0x34` bytes with the x in the row at `+0x18` |
| `0x00B63850` | struct[] | The rows, 28 bytes each: first character, count, x, y, width, height, centred. A speaker's name is in no row, so the first row begins after it |
| `0x00B640C0` | struct | The choice: `+0` `u8` 1 while up, `+2` `u8` the lit answer (`0xFF`: none), `+8` `u32` how many |
| `0x00B64674` | `cstr[]` | The answers' texts, 64 bytes apart |
| `0x00B64E74` | struct[] | The answers as drawn, `0x444` apart: `+0x1C` how many characters, `+0x24` `s32` x of each, `+0x42C` width |

The answers are centred on x 336 (picture of 640 by 448), 64 apart around y 156. The lit one
stands 32 to the left. The rows take the new window position a few frames after the settings have
closed.

Commands in a part: `%N` line break, `%K` `%P` `%Q` `%O` waits, `%FS` ... `%FE` drawn at once,
`%Cxxxx` colour, `%Xnnn` position, `%LC` `%LR` alignment, `%IS` `%IE` slanted. `⑳` is a narrow
space.

## Controls

- `○`: go on, take the lit answer
- `✕`: hide the window, cancel
- `□`: menu (title, save, load, quick save, quick load, text log, settings, controls)
- `△`: backlog
- `L1`: auto mode
- `R1` held: skip. It passes over text already read, or all text with スキップ動作設定 in the settings

## Not read

- The title screen, the menu, the save, load and settings screens, the backlog, films.
- Lines passed by while skipping. The line that is up when the skip ends is read.
- After loading a save state in the middle of a full page, the parts that were already on that page.

## How it was checked

Played in PCSX2 Reader on Linux on 2026-12-22, from the beginning past the first choice (two
answers) to the second (three answers) and the line after it. 262 reported lines after the first
choice were compared with the scenario on the disc: 260 are the same letter for letter and in
order, and the other two are lines the comparison leaves out. Three more lines were missed in that
run, which played at high speed: a line passed within four frames is not reported. Places were compared with pictures in
the window, on a full page and at both choices.

The menu, the backlog, the hidden window, the save screen and the settings were opened over a
spoken line and over a choice. Nothing is left to click meanwhile. Afterwards the places and the
cursor come back without a second report, and reading goes on. The same holds for the menu, the
backlog and the hidden window on a full page. A save state loaded again gives its line again.

The full-page story was opened directly, by starting the game with that part of the scenario. It
was not reached by playing.

Five made-up recordings hold the rules: `window`, `page`, `choice`, `menu` and `loaded`. `menu`
fails when the rule for covered text is taken out.

Not tested: later chapters, the game's own saves, lines spoken by two people at once (only in a
recording), a choice of four or more answers, touch play, ARMSX2 Reader, Furoshiki's PS2 core and
Windows.
