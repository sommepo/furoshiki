# Eien no Aselia: Kono Daichi no Hate de (SLPS-25468)

- **Title:** 永遠のアセリア －この大地の果てで－ (Xuse / Nippon Ichi Software, PS2, 2005)
- **Serial:** `SLPS-25468`, disc version 1.02
- **Build ID:** `14D7297B`
- **Profile:** `pcsx2/reader/profiles/SLPS-25468.lua` (copy in `armsx2/ARMSX2/app/src/main/assets/reader/profiles/`)

## What is read

- Dialogue and narration in the message window, with a cell for each character. A message has up
  to three rows of 28 full-width characters. A row that ends in the middle of a sentence is joined
  to the next one; the space that sets a quotation's later rows in is left out.
- Speakers. The name plate is a picture, so the script has a table of what the 118 plates say.
- Choices of up to four answers, with the cursor.
- The scenes in which the other world's language is spoken: what the game writes on the screen.

The disc's script has no furigana and no codes inside its messages.

## Not read

- The labels of the strategy map and the battles, and their menus.
- The title screen, the system menu, the save, load and settings screens, and the message history.

## Memory map (`14D7297B`)

The game keeps its running parts in a list of objects at `0x00ECF800`, `0x28` bytes each: the
object's function at `+0x20`, its memory at `+0x24`. The first is the story (function `0x134E60`),
and the `s16` at `0x00F137A2` says which one is the message window (function `0x146248`), -1 for
none. The settings screen frees them all and the game makes them again afterwards.

| Story object | Type | Meaning |
| --- | --- | --- |
| `+0x274` | `u32` | 1 while the message window is shown |
| `+0x278` | `u32` | 1 while a name plate is shown |
| `+0x27C` | `u32` | 1 while the system menu is open |
| `+0x280` | `u32` | 1 on the save screen, 2 on the load screen |
| `+0x354` + 0x5C × slot | `s16` | The character in each of 16 slots, the plate's number |
| `+0x1334` | `s16` | The slot of the speaker |
| `+0x140C` | `s16` | The window's top: 360 when shown, 480 when it has slid away |
| `+0x1450` | bytes | The scene's script |
| `+0x11444` | pointer | Where the game is in the script |

| Window object | Type | Meaning |
| --- | --- | --- |
| `+0x0E` | `s16` | The text's sprite: entry of `0x170` bytes from `0x00D5F290`, bit 30 at `+0x154` set while it is drawn |
| `+0x18` | 4 × `0x68` | The answers: `u16` length in characters, then Shift-JIS |
| `+0x1CC` | `s32` | The answers' left edge |
| `+0x1FA` | `s16` | 1 while the message history is open (it turns the text's sprites off too) |
| `+0x216` | 3 × `0x68` | The message's rows, in the same form as the answers |
| `+0x34E` | `s16` | How many rows |
| `+0x35C` | `s16` | Not 0 while the message is being written out |
| `+0x374` | `s16` | 1 while a choice slides in, 2 once it can be answered |
| `+0x38E` | `s16[4]` | Each answer's top; the characters stand 16 pixels above it |
| `+0x396` | `s16` | The cursor from 0, -1 until an answer is lit |
| `+0x3A6` | `s16` | How many answers |

What the script does with them:

- Some messages come twice in a row with the same words (45 times on the disc). A message counts as
  new when the game begins to write it, and its `id` has the place in the script, as the app takes
  a second report with the same `id` for the same line.
- After the settings screen the message is back at once, without being written out, so it is not
  reported again. A choice is closed by that screen and opens again when the player goes on; it
  is not reported again either.
- The system menu and the save and load screens stand over a choice's answers, so the answers
  cannot be clicked under them. The system menu does not reach the message window.

## Controls

- `○`: advance, confirm. At a choice it does nothing until an answer is lit. It also ends auto mode.
- `△`: system menu (save, load, settings, hide the window, title)
- `□`: hide the window; `○` or `×` brings it back
- `R2`: message history (not while a choice is up); `×` closes it
- `L1`: auto mode
- `L2`: goes on to the next message
- `Up` / `Down`: move in menus and choices

## How it was checked

Played in PCSX2 Reader on Linux on 2026-12-22, from the prologue past its three choices (three
answers each) into the first scenes of the other world. About 1,850 lines reported on the way were
compared with the script on the disc: the same words in the same order, and a speaker exactly
where the script shows a plate. One line was missing, the second of two with the same words; the
`id` has had the place in the script since, and two other such pairs were then read. About twenty
lines, six speakers and the three choices were compared with pictures, and the places of the rows
and answers were measured on one. Looking up a word in an answer and a word split across two rows
both worked. The other plates' names were read from the pictures on the disc.

The system menu, the message history, the save, load and settings screens and the hidden window
were opened over a line and over a choice (the history does not open over a choice). Loading a
save state twice gives the line again each time.

The recordings beside the script use made-up text: `wrap` (rows), `repeat` (the same words twice),
`choice`, and `menu` (everything that covers the text).

Not tested: choices of one, two and four answers (their places come from the same fields), the
strategy and battle parts and the story scenes after them, a loaded game save, a tap on an
answer, ARMSX2 Reader, Furoshiki's PS2 core and Windows.
