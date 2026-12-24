# planetarian ～ちいさなほしのゆめ～ (PS2, SLPM-66472)

Script: `pcsx2/reader/profiles/SLPM-66472.lua` (the same file in ARMSX2 Reader's profiles).
Program CEEAC600, disc version 1.01 (`VER = 1.01` in `SYSTEM.CNF`). Recordings beside it:
`SLPM-66472.wrap.rec` and `SLPM-66472.menu.rec`.

## What is read

The message window: narration and dialogue, one report a message, with the speaker on the lines
that have a voice (ゆめみ, 屑屋). Each message's characters have their cells, so a click or tap
finds its word, also a word the script broke across two rows.

Not read: the opening's lines centred over black (before the first message window), the title,
the system menu, the options and the table of contents. The game has no choices: its script has
no text besides the messages, so there is nothing for the `choice` channel, and *On to the next
choice* has nothing to stop at.

## The engine

The program is built on the same library as Kanon's PS2 port (its classes are named `CCyb...`,
its sources `cybelle/...`), but the game layer is its own: a script of binary commands
(`SCRIPT.PAK`) rather than Kanon's plain text, a message window object (`Obj_MessageWin`), and
pages of several messages. Nothing of Kanon's script carried over beyond the idea of reading a
Shift-JIS message and counting columns. The disc's files: `SCRIPT.PAK`, `FONT.PAK`, `BGCG.PAK`,
`CHARCG.PAK`, `OTHCG.PAK`, `CG_PARTS.PAK`, `VOICE/*.RBB`.

## How the game keeps its text

The whole of `SCRIPT.PAK` is loaded into memory and messages are drawn straight from it. The
script is a list of 32-bit words. A message is the word 7, a word for its kind, then the text in
Shift-JIS, ended by a zero and padded to four bytes. `$n` is a row break. The kinds:

| Kind | What follows |
| --- | --- |
| 0 | The text ends with its own `$n`; the next message begins a new row of the same page. |
| 1, 2 | The next message goes on in the same row. |
| 3 | The last message of the page; the page is cleared after it. |
| 4 | A line of the opening, centred over black, outside the message window. |

The command before a voiced message is 6, who, number. Who is 0 for ゆめみ, 1 for 屑屋 and 2 for
voices from the past (several people, so no speaker is given for them). The game draws no names;
the script takes the speaker from this command. A spoken line without a voice (the first
「おめでとうございますっ！」) has no speaker.

The script breaks every row itself. A row holds 24 characters; it is broken one character early
when the next row would otherwise begin with 、 or 。 (かぶ / せ、). Across the script, 1438 breaks
come after 24 characters and 279 after 23; of those 23, most end a sentence. So a break after
。」』）？！… is a line break, a break after 23 or 24 other characters joins the rows (the word goes
on), and a shorter row is a line break. Rows set in under 「 begin with ideographic spaces, which
are left out of the text; so are spaces that begin a message in the middle of a row.

The message window's state, in the program's data:

| Address | What it holds |
| --- | --- |
| 0x27C7AC | Pointers to the text of the page's messages, one word each, zero after the last. |
| 0x27C79C | How many characters the page has so far. |
| 0x27C76C | How many characters come before the message being typed. |
| 0x27C770 | How many characters of that message are typed (not updated when a press shows it whole). |
| 0x27C778 | Rows used on the page, of six. |
| 0x27D680 | 1 while the game waits for the button, 0 while it types and outside the window. |
| 0x29723C | 0x10 while the system menu is up; 0x20 or 0x40 while reading. The history and the d-pad gave 0x80 and 0x1000 with the window still up. |

A message is reported once the game has waited for the button for four frames. Every message on
the page that was not reported yet is reported then, each in a window of its own (`message1` to
`message6`...). Under the system menu the cells are taken away and come back when it closes,
with nothing reported again.

Characters stand 24 apart from x 31, rows 25.1 apart from y 276, in a picture of 640 by 448
(measured on a full page).

## Buttons

○ goes on (and shows a message whole while it is typed). △ opens the system menu: the table of
contents and bookmarks to load, a bookmark to save, options; up and down move in it, ○ chooses,
× backs out. □ turns the text yellow and back; what it is for was not found.

## How it was checked

- Made-up recordings, replayed by `tools/replay.py`: `wrap` (a spoken line of 屑屋, a message
  that goes on in the same row, 学校 broken across a full row, a row of 23 broken early before
  、, ゆめみ's line of two rows with the second set in, a message up for two frames that is not
  reported); `menu` (the cells taken away under the menu and put back). Each fails when its rule
  is broken on purpose.
- The PS2 app on Linux without a display (2026-12-21), from a new game through the opening at
  the planetarium's door to ゆめみ's self-diagnosis, about 90 messages: narration, ゆめみ's and
  屑屋's lines with their speakers, pages of up to six rows, messages that go on in the same row.
  A click on て (襲ってきた) and on 説 (解説員) marked those glyphs and opened the popup. 噴出 was
  looked up from 噴 at the end of a row; the popup had 噴出 and the marks covered 噴 and 出 on
  the next row. The system menu took the cells away and gave them back.
- The rule for rows of 23 was found after a live run reported かぶ⏎せ with a line break; it was
  checked against every row break in the script and by the recording, not seen live again.

Not seen: the later scenes and the ending, the voices from the past (who 2) in play, the
history's own screen, a bookmark saved and loaded, Furoshiki (the one program), ARMSX2 Reader,
Windows.

In the app without a display, the first scenes' pictures were drawn as flat grey; later ones
(the planetarium's seats, ゆめみ) were drawn.
