# Rewrite (PS Vita, PCSG00414)

Script: `vita3k/reader/profiles/PCSG00414.lua`. Program `4EADE0C6`, version 1.00, loaded at
`0x81000000`. Recordings beside it, all with made-up text: `PCSG00414.dialogue.rec`,
`PCSG00414.wait.rec`, `PCSG00414.choice.rec` and `PCSG00414.memory.rec`.

## What is read

- The message window: dialogue and narration, with the speaker, and a cell for each character, so
  a word that goes on in the next row is found whole.
- Choices, on the `choice` channel, with the answer the cursor is on. Both places of the options
  (選択肢の位置: 中央 and 下) are read.
- The pages of メモリー, the game's notes on its people, creatures and words. A page is one text in
  a window of its own.

The game has no small readings above words. It writes a reading in the line, in brackets after the
word (`神戸（かんべ）`), and the line is reported as it is written.

## What is not read

- Films, among them the prologue before the title screen: its words are part of the picture.
- The map (Mappie): the names in the balloons, the help and the date bar are pictures. The lines
  and choices that come up over the map are read.
- The list and the headings of メモリー.
- The menus, the options, the save and load screens, the message history, and the date badge.
- No mail or other screen of the phone came up in the part of the game that was played, so it is
  not known how the game keeps one.

## How the game keeps its text

The scenario is plain Shift-JIS once it is loaded. Two codes were found in the 1,580 lines that
were in memory: `\n` starts a row, and `\f` waits for a press before the rest of the line is typed.
Each part before a wait is reported as its own text, in its own window, because all of them stay on
the screen: `message`, then `message+N`, where N is how many characters came before.

The program keeps no pointer to the objects below, only one to its heap. The heap's list of blocks
gives them by size and class. Offsets from the program's base:

| Offset | What it is |
| --- | --- |
| `0x13A888` | Pointer to the heap. Its `+0x1C` and `+0x20` are the start and end of the list of blocks, 16 bytes each: address, size, used, alignment. |
| `0x133B08` | Class of the scenario task, `0x3910` bytes. A second block of this class runs the system's scripts and has 0 at `+0x3724`. |
| `0x12FB00` | Class of the system task, `0x2000` bytes. |

In the scenario task:

| Offset | What it is |
| --- | --- |
| `+0xEC` | The line, Shift-JIS. While a choice is up it holds the answers. |
| `+0x4EC` | The speaker, empty in narration. While a choice is up it holds an answer. |
| `+0x3724` | The scene. Its `+0x220` is a list of 64 texts: the first is the message, the 33rd the speaker's name. |
| `+0x3728` | The choice screen. Its `+0xEC` is the texts of its eight rows. |
| `+0x3830` | The answer the cursor is on, from 0, or -1. |
| `+0x38B0`, `+0x38B4` | Start and end of the list of answers, `0x20` bytes each. |

The system task's block also holds small objects, which go wherever there is room. A メモリー page has
ten objects of the class at `0x133A38`, one for each paragraph: `+4` is its text, 0 once メモリー is
closed, `+8` the text's shadow, and `+0xC` and `+0x10` its place on the page. **They have no fixed
place in the block**: the first was seen at `+0x1060`, `+0x1140` and `+0x1580`, and the tenth is not
always next to the ninth. The script looks for the class in the block, takes the
objects whose text is shown, and puts them in order from the top.

A text on the screen:

| Offset | What it is |
| --- | --- |
| `+0x11` | 1 while it is shown. It is 0 under the menu, the history, and the save, load and options screens. |
| `+0x80`, `+0x84` | Where its picture is, two floats, in 960×544. |
| `+0xEC` | How many characters are typed out, or -1 for all. |
| `+0xF0` | Where the characters start in the picture, two 16-bit numbers. |
| `+0x11C` | The characters set in rows: `+8` and `+12` are their start and end, 10 bytes each (Shift-JIS code, x, y, width, row). |

The message starts at 156, 414. A character is 32 high and a row is 42. Full rows are stretched to
the window's edge and punctuation is narrow, so a cell's width is cut at the next character. The
places come from the game, so its four fonts need no table.

A line is reported when the characters on the screen are those of the scenario's line. The two
differ for a moment when a line starts, and as long as a choice is up. The same words typed out
again are a new line.

## Buttons

○ and × go on, △ opens the menu, □ the history, SELECT is auto mode, START a quick save. R skips
and L goes back while held. A swipe up from the bottom also opens the menu, and a finger held on the
screen is auto mode. No button or gesture that hides the message window was found: the four
directions were held and pressed, and the window, the wheel and the picture were swiped, tapped and
held. The options have none either.

## How it was checked

In Furoshiki on Linux, between the start and just after the second choice (4 October), with parts
skipped:

- About 200 lines read in order with their speakers, of which about 50 were compared with
  pictures: lines of several rows, lines with waits, and lines over the map. Lines
  that skipping runs past are not reported.
- Two choices with two answers each, the first at both places of the options. A choice with more
  answers was not seen in the game (`PCSG00414.choice.rec` has three).
- 包んだ, split across two rows after 包, was looked up: 包む was found and both rows were marked.
  Also 苦手 on an answer and 癒し系 on a メモリー page.
- The menu, the history, and the save, load, options and メモリー screens over a line, and all of
  these but load over a choice: nothing was left to click, and the line or the choice came back
  when they were closed.
- The メモリー page was read, looked up on, and gone once closed, in a new game and in a game continued
  from a save. In the second it was also read after the history, save and load screens had been
  open, and over a choice. The title screen (Start, Load, Config) does not lead to メモリー.
- A save loaded at a choice.

Only the default font (ゴシック) was seen with the script. Each rule of the script was taken out in
turn, and at least one recording then no longer replayed the same.
