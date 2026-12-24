# CHAOS;HEAD らぶChu☆Chu! (PSP)

5pb./Nitroplus, 2011. Disc **ULJM-05821**; `EBOOT.BIN` checksum `667BCE2C`
(`reader.build_id`). Profile: `assets/reader/profiles/ULJM05821.lua`. It hooks nothing.

## What is read

- **The message window and the lines the game shows in the middle of the screen**: each line
  once it has stood for four frames, with **furigana** and a cell for every character where
  the game drew it.
- **The line on screen after a state is loaded**, or when the script starts with a line up: the
  list on screen is found by the line's plain text (below).

## What is not read

- **The speaker.** The profile does not report the name over the window. It is in the line's
  plain text (below).
- Choices and the delusion triggers (none was met), the TIPS, the backlog, the menus.
- What the game's skip runs through.

## How the game keeps its text

The engine is the one STEINS;GATE for the PSP has ([its notes](steins-gate.md)).

- **Two lists of what was drawn**, at `0x090b0c8e` and `0x090b648e`, used in turn from line
  to line: 88 bytes to a record, one for everything in the line: a character (its
  Shift-JIS code first, its rectangle on the 480x272 screen at +64: left, top, right,
  bottom), the brackets of a word with a reading (`{`, `}`, `[`, `]`) and the reading's
  characters between the square ones, and the commands (a percent sign and a letter: `%N` a
  new line, `%K` wait for the button, `%P` the end of the line, others for where the line
  stands). **A line is the records up to its `%P`**; what lies after is an older line's
  rest. On a real PSP (Adrenaline on a Vita, 2026-10-26) a line ends `%K %O` and `%P` never
  comes, and a fresh list is filled with FFFF: the profile ends a line at `%P`, `%O` or FFFF
  (the same lines in the harness either way). A character's place is settled when it comes up on screen, so the profile sends the
  places again whenever they change.
- **Whether the message is shown** is two values. `0x09a25e58` (32 bits) is how far down the
  window has slid: 0 to 2 while it is shown, since it sways, and about 0x11d to 0x120 when the
  player has hidden it (cross) or while the game slides a new line in. It also has the hidden
  value for a frame or two while a line is drawn, so the script waits four frames. `0x09a2fb21`
  is 2 in the story and 1 under the main menu, the save list and Tips. Found on 2026-12-21 by
  comparing 36 memory dumps in those states, then counted on every frame.
- **Until 2026-12-21 the script used `0x08c9bbad` for this, which is a byte of a sound buffer.**
  When the last sound left a negative sample there it read 255, the script took the message for
  hidden, and nothing more was read until another sound changed it. A line is now reported
  whether or not the window counts as shown; only its places depend on it.
- The list that changed last holds the line on screen. A variable that says which was
  looked for (all of memory compared over twenty presses) and not found.
- **The line on screen as plain text** is at `0x09eb2454`, in the program's own data: Shift-JIS as
  the script has it, ended by a zero, with the speaker in front (`【拓巳】「…………」%K%P`), a word
  with a reading as `{word}[reading]` and commands such as `%B1S`. A second copy at `0x09e6f1ac`
  loses its first byte in some states. The first search missed both because its dumps ended
  at 0x09800000. The script uses the text only when neither list has changed since it
  started or a state was loaded: the list with the same two-byte characters is the one on screen.

## Buttons

Circle advances, cross hides the window, square is the menu (with Tips on L).

## How it was checked

- **Harness** (the real game, from a new game): 118 lines read while pressing through the
  first scenes, none twice, none in parts; four lines with readings; the cells drawn over a
  screenshot of a line with two readings; nothing read with the window hidden.
- **Not looked at**: choices and delusion triggers, lines of three rows, a line with
  half-width characters, the middle-of-the-screen lines' cells over a screenshot.
- **In Furoshiki on Linux** (2026-12-21, PPSSPP 2.0): from a save on the container's roof and from
  a new game, the same lines as before the change. Hiding the window, the main menu, Tips, auto
  mode and triangle, each followed by more lines, with the old byte at 255.
- **After a loaded state** (Furoshiki on Linux, PPSSPP 2.0): states of six different lines, among
  them one in the middle of a dark screen, and four lines in a row saved and loaded, with either
  list on screen: each line read, with its places, and the next one after it.
- **Tests**: `ULJM05821.window.rec`, a made-up line that is hidden, shown and put under a menu;
  `ULJM05821.loaded-state.rec`, a made-up line with a speaker and a reading that is up when a state is
  loaded. **Device**: on a PS Vita in Adrenaline Reader (2026-10-26), the first nine
  lines of a new game, whole and once each (`../../adrenaline/AGENTS.md`).

## Tapping an answer (2026-10-16)

Looked for, for playing by touch on a phone: from `later.state`, some 5,400 presses of circle in
the harness went through several chapters (with the pink delusion scenes) without the game
stopping at a choice or a delusion trigger. So nothing is reported for a tap to pick; the
buttons stay (`-- reader: buttons up down circle cross square`).
