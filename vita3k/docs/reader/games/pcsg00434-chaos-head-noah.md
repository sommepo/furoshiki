# CHAOS;HEAD NOAH (PS Vita, PCSG00434)

Script: `vita3k/reader/profiles/PCSG00434.lua`. Program `49BF73A7`, version 1.00, loaded at
`0x81000000`, data at `0x811A6000`. Recordings beside it, all with made-up text:
`PCSG00434.dialogue.rec`, `.middle.rec`, `.covers.rec`, `.chat.rec`, `.online.rec`,
`.typing.rec` and `.load.rec`.

## The engine

This game does not use the engine of the other games of the series on the Vita. It is rUGP, the
engine of Muv-Luv, and its files are `ChaosHNVita.rio`, `.rio.ici`, `.rip` and `.rfr`. Text is plain
Shift-JIS in memory, so there is no character table. Nothing of `PCSG00146` (addresses, flags,
script format) holds here.

The program names its classes, with a description in Japanese beside each name
(`CACD051ChatWnd`, 専用チャットウインドウ). The list of those names says which windows a game of this
engine can have.

## What is read

- The message box: dialogue and narration, at the bottom and in the middle of the screen, set from
  the left or centred, with a cell for each character.
- A message that a press adds to: each added part is a text of its own, in the windows `message`,
  `message2` and so on, because the first part stays on the screen.
- Furigana (`楠`, `優` and `愛` at message 974, `優` and `愛` at 980).
- The chat room on the desktop, with `：` after the names: each line as it comes, with who wrote it, in
  a window of its own (`chat1` to `chat64`). The cells follow the lines as they move down.

The message box never says who speaks: the game shows no name, and the field for one is empty.

## Choices

The game has no choice in words, so the script sends nothing to `choice`. Its manual lists two kinds:

- **Delusion triggers.** The picture gets a torn black edge and grain while the message goes on as
  usual. The right stick to the left asks for the positive delusion (the picture turns green), to the
  right for the negative one (red), and reading on without it asks for none. No word is shown. The
  lines of each branch come in the message box and are read. The first trigger is at message 728.
- **YES or NO.** Two pictures with those words, left and right, then `○`. The question is the message
  under them and is read. The first is at message 134.

## What is not read

- **The chat of the online game that the characters play, with `＞` after the names. It is left out on
  purpose**: no text is sent for it and there is nothing to click in it.
- Films. The first one comes a minute into a new game, and its narration is part of the video.
- Words in pictures: YES and NO, the news page, a notepad, a blackboard, the character's figures in
  the online game.
- The notice that a word was added to the TIPS, at the top of the screen for a few seconds.
- The TIPS, the message log, the system menu and its screens, the red dialogs.
- Lines that fly past while the game skips.

## How the game keeps its text

| Address | What it is |
| --- | --- |
| `0x811ECBAC` | Pointer to the root object. Its `+0xC4` points to a reference to the message box. |
| `0x811DCE60` | 1 while the menu, one of its screens, or the message log is up. It stays 0 when `L` opens the TIPS. |
| `0x811C3644` | A reference to nothing points here. |

A reference is the address of a pointer to the object.

The message box (`CMsgSelBox`, class at `0x811A4144`):

| Offset | What it is |
| --- | --- |
| `+0x3C` | State. `0x40000` is set while another window is over the box: the menu or the TIPS, but not the log. |
| `+0x50` | x, y, width, height, 16 bits each. The window at the bottom is 0, 530, 1280, 190; the lines in the middle are in 0, 326, 1280, 384. y is 0 on most frames while a message is typed out. The height stays, so the script takes the y last seen with that height. |
| `+0x431` | 1 while the player has hidden the window. |
| `+0x2148` | 1 while rows are centred in the box. |
| `+0x2154`, `+0x2158` | Start and end of the rows, 8 bytes each: height, number of the row's last character, 0, width. |
| `+0xA218` | The log: 512 entries of `0x34` bytes. |
| `+0xA230` | Number of the message on screen, counted from the start of the game. |

An entry of the log has the name at `+0x0C` (empty in everything seen), the text at `+0x28` and
the readings at `+0x2C`. The text is a 16-bit count, two bytes of no use, then the values:

| Value | What it is |
| --- | --- |
| 0 | A part begins |
| 1 | New row |
| 2 | End |
| 4 | More of the message follows after a press |
| 10, n | A part begins, with its number |
| from `0x20` | A character, Shift-JIS, first byte high |

- The text is complete before the first character is typed out. The rows are not: what follows a row
  break (value 1) has none until the typing is there, 1 to 2 seconds later. The game also makes the
  list again on every frame of the typing, so a read can find the first full rows alone, sometimes
  for as long as the typing lasts. The script starts with the rows there are and adds the cells of
  the others when they come.
- One message can follow another with no empty message seen between them. So the old text goes when
  the number or the text changes, before the new one has rows.
- The first character is at 80, 17 in the box, a character is 34 wide and 36 high, and a row is 45.
  A wide space that would start a message is not drawn.
- The box leaves the screen by getting an empty message. The number goes up for those too.
- The readings are `word:reading;` for each word. One that begins with `$` is a link to the TIPS, whose
  word is blue on the screen and has no reading above it.

## The chat window

The game's objects are in a tree. A node has the node before it at `+4`, its parent at `+0xC`, a table
of its children at `+0x10` (the last child at the table's `+0x30`), an ID at `+0x20`, and the object
at `+0x2C`. An object has at `+4` the address of the node's `+0x2C`. The chat window is found from the
message box: two parents up, then down through `A2FC7EF1`, `A2FCA1FF` and `A2FCA1FE`.

The window (class at `0x811A15F0`):

| Offset | What it is |
| --- | --- |
| `+0x10` | Reference to the object that shows it. **It is a reference to nothing in a game continued from a save**, so the script does not use it. |
| `+0x1C` | x, y, width, height: 540, 134, 621, 484 in the chat room, 0, 0, 820, 200 in the online game. |
| `+0x24` | Space between two lines: 10, or 9. |
| `+0x30` | Reference to the font. |
| `+0x40` | Space under a row: 8. |
| `+0x42` | Font size of its own: 0 in the chat room, 26 in the online game. |
| `+0x4C`, `+0x50` | The lines, as pointers to strings, the newest first, and their number. The oldest go when there are more than 20. |

**Whether it is on the screen.** The object that shows it is found through the tree: from two parents
above the message box, down through `A2FC7E3E`, `A2FC7F87` and `A2FC82BB`. Its `+0x184` is a
reference to what is shown, or to nothing while the chat is off the screen. The lines stay in the
window after that. With 20 lines the reference is to nothing on the screen too, also in a game continued from a save made then,
so the script goes by what it was before, and takes a window that starts full as shown.

**Which chat it is.** The online game's chat is the same object with a font size of its own at `+0x42`.
The script leaves the window alone while that is not 0. It is so after a load too. Should that chat
be wanted one day: its place counts from `+0x17C` (x, y, 32 bits) of what the reference above leads
to, and its widths come from the characters' cells, `+0x0B` in the cache.

**Its font** has its height at `+0x4C` (20), the space between characters at `+0x4E` (2) and a cache of
characters at `+0x48`: 256 lists by first byte at `+0x4C`, each character with its second byte at
`+6` and its width at `+7`. A character is `(width + 2) × 4 / 3` wide, rounded down.

A row is broken before a character that would reach the right edge; one that may not begin a row
(、。」っ and the like) stays, once a row. The list of those is in the program at `0x8117F232`.

The name is before `：`.

## Buttons

`○` or a direction goes on, `×` hides the window, `△` is the message log, `□` the menu, `L` the TIPS,
`R` skips, `START` skips what was read before, `SELECT` goes on by itself. The right stick answers a
delusion trigger.

## How it was checked

In Furoshiki on a computer, each text against a picture of the screen, up to message 1246 (chapter 1):

- A new game from its first screen without a press, and the first chat in it.
- Games continued from saves: the bottom window, and the chat room with 7 and with 20 lines. The chat
  room is read after a load from the title right after a start of the program and from inside the
  game, with the window shown and hidden.
- The online game's chat gives nothing in a new game, after both kinds of load, and with the window
  hidden, and the chat room is read when it comes after it.
- 30 messages in a row from message 1044, sampled while they were typed: the old text was gone within
  0.01 seconds of the change, and the new one there within 0.25 seconds of it, but for one that the
  game itself shows only after a change of scene.
- A line of the bottom window with one, two and three rows, a word on two rows, half-width signs in a
  face (`(　ﾟдﾟ)`), lines in the middle from the left and centred, both delusions of the first trigger.
- Nothing is left to click over the menu, the message log, the TIPS (from `L` and from the menu), the
  save, load and options screens and the hidden window, over a line, over a line with the chat and
  over a YES or NO question. A hidden window leaves the chat to click, because it is still on the
  screen. The same text comes back after each.

Not checked: anything after message 1246, a real Vita.

## For the next games of the series

- Look at the files first. `.rio` is rUGP. `gamedata/*.cpk` is the engine of `PCSG00146`, and only
  such a game gains from its notes.
- In a rUGP game, start from the class names with their descriptions, then from the tree of objects:
  an object has the same ID in every scene and after a load, while its address may change.
- `tools/lookup-check.py` clicks the cells that the script gives, so it passes when they are in the
  wrong place. Look at its pictures: the mark must be on the word.
- Look at the picture for furigana, or record the line with the `record` command: `status` does not
  list readings.
- Try a save right after a start of the program. What a session has shown before can leave references
  behind that a load alone does not make.
- Sample `status` while a message is typed, not only when it stands.
- `mem-read` gives at most 48 KB at a time.
- The game's manual, in `sce_sys/manual` of the installed game, shows each kind of choice.
