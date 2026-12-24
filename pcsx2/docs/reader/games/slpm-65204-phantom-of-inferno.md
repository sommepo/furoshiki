# Phantom -PHANTOM OF INFERNO- (SLPM-65204)

Script: `pcsx2/reader/profiles/SLPM-65204.lua`, program 38E9C24C (the disc's serial `SLPM_652.04`,
Nitroplus / Princess Soft 2003). The same file is in ARMSX2 Reader's assets. Title record:
`titles/phantom-of-inferno.json` (VNDB v45).

## What is read

- Dialogue, thoughts and narration, one to three centred rows. The rows are parts of one sentence
  and are joined.
- Speakers. The game does not draw them: they are the names its script gives for the voices.
  `（…）` inside a name (who is really speaking, or a telephone) and the `Ｍ` that marks a thought
  are left out. The narrator (`Ｎ`) and captions (`テロップ`) have no speaker.
- Choices, with the answer under the cursor, for playing by touch (`-- reader: touch press`).
- The menu, the backlog and L1 or R1 take the text away. It comes back without a second line.

## What is not read

- The title screen, the menu, the backlog and notices.
- Text that is part of a picture or a film, such as the opening film's subtitles.

## The engine

A compiled script of Princess Soft's PS2 version, all in Shift-JIS, so no character table is
needed. On the disc it is in `/PAC/_TAK.PAC`, whose files are packed with LZSS. Every command is
`FF FF E8`, a number and its arguments:

| Command | What |
| --- | --- |
| `12` | A message: a line number (u16), then `［speaker］text` with `#` at a row break |
| `13` | A choice: a count (u16), a target and a length (u16 each) for every answer, then the answers |

| Place | What |
| --- | --- |
| `0x0029a2e4` (u32) | Where the script is in memory |
| `0x0029ff74` (u16) | How far it has been read: just past the message or choice that is up |
| `0x0026fdac` (u32) | The work buffer, with the drawn message at `+0` and drawn answer `i` at `+0xC0400 + i * 0x800` |
| `0x0029a2f0`, `0x0029a2f4` (u16) | Characters queued, and characters drawn |
| `0x01ca9110` | The queue: 256 entries of ten bytes, the character's code at `+2`, second byte first |
| `0x0029a7a2` (u16) | Bit 1 while the text window is on screen |
| `0x002b0822` (u16) | `0` while the backlog, the menu or a choice is up |
| `0x00289d32` (u8) | `1` while the picture is dimmed (a choice, the backlog) |
| `0x00281bd2`, `0x00281cc2` (u8) | One of the two is `1` while the menu is up |

The drawn text begins with a colour code: `#66`, or `#77` for the answer under the cursor.

- The work buffer is filled over several frames, with the end of the line before still in it. A
  line is reported only when the last characters of the queue are the same as the buffer's.
- One byte of an older line can stay behind the text. It is not part of it.
- A row has 21 characters. A longer row goes on in the next one.
- In 640×448 a character is 26 wide and rows are 28 apart. The first row of a message is at 306.
  The answers of a choice are centred on 251.

The script on the disc has 45 choices: 44 with two answers and one with three.

## Buttons

○ goes on and confirms a choice. The first answer is already lit when a choice opens, so ○ picks it
at once. × runs through the text while it is held. △ opens the menu (QUICK SAVE, QUICK LOAD, SAVE,
LOAD, OPTION, RETURN). □ turns auto mode on and off. Up opens the backlog. L1 and R1 hide the text
while they are held.

## Checks

- **Made-up recordings** beside the script, replayed by `tools/replay.py`. Each one was seen to
  fail when a rule it covers was broken. The replay does not compare the cursor.
  - `SLPM-65204.wrap.rec`: a thought with `学` and `校` on two rows.
  - `SLPM-65204.speaker.rec`: the narrator, a voice on the telephone and a caller under another
    name, with the backlog opened over a line.
  - `SLPM-65204.choice.rec`: two answers, the cursor, and the menu opened over them.
- **PCSX2 Reader on Linux (software Vulkan)** (2026-12-22), from a new game to past the second
  choice, about 400 lines:
  - about 30 lines compared with pictures, all the same: one, two and three rows, full-width
    English, and a row of 21 characters that goes on in the next;
  - two of the script's files compared with the log of what was read: no line missing;
  - a word looked up by a click in a line (`与えられる`) and in an answer, the mark on the word;
  - both choices (`捕まっている組織について考える` / `アインという少女について考える`, and `呼び止める` /
    `黙っている`) with the cursor followed, and an answer picked by a click;
  - `next-choice` stopping at the first choice with nothing picked;
  - the menu, the backlog and L1 over a line, and the menu over a choice.
- **Not seen**:
  - furigana (none met), the choice with three answers, and a word split over two rows in the
    game itself (only in the recording);
  - full-width English over two rows: the rows are joined without a space;
  - anything after the scene that follows the second choice, a save loaded from the game's own
    menu, Windows, Furoshiki's PS2 core, or ARMSX2 Reader.
