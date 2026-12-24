# キラ☆キラ ～Rock'n'Roll Show～ (PS2)

SLPM-55132, disc version 1.01, program D07AA8E8. Both PS2 readers use
`SLPM-55132.lua`. No character table is needed. The script sets no hooks.
SLPM-55133, another edition of the game, was not looked at.

## How the game keeps its text

The text covers the whole screen. Messages are added to a page until the
game clears it. The disc and the way text is drawn resemble Kimi ga Nozomu
Eien (SLPM-65155), at other addresses.

| Address | What |
| --- | --- |
| 0x192640 | A ring of 484 entries of 8 bytes, one for each character: the sprite's number, the Shift-JIS code and the flags (u16 each). The flags' low bits are 3 in a message and 0 in answers and in the text log |
| 0x18E4C4 | Where in the ring the next text begins (u16) |
| 0x1731E0 | The sprites, 136 bytes each. x and y come first. The state at +18 is 1 when shown, 0 before the character is typed and 0xFF00 when cleared |
| 0x1872D2 | 1 while the arrow after a message is up (u8) |
| 0x1871C2 | 1 while the yellow bar behind the lit answer is up (u8) |
| 0x18F9B4 | The message's number in the script (u16). All parts of one message have the same number |
| 0x18F9BC | The lit answer, from 0 (u16) |

A cell is 22 by 22 in a picture of 640 by 448, and rows are 24 apart. The
script has no line breaks inside a message. The game breaks rows itself and
sets the next row in by one space, which the reader takes out. Where the
ring starts over exactly at a row break, that space stays at the end of the
old row. The reader takes it out there too.

A message is reported when its arrow has been up for three frames, so one
that is skipped faster is not reported. Each message on the page has its own
window, and earlier ones can still be looked up. The text log clears the
page's sprites, writes over the ring and restores the same sprites when it
closes. For that reason a message is forgotten only when the next one is
reported. After a state is loaded, the last message on the page is found by
its paragraph indent.

The first answer is lit as soon as a choice opens. The message above the
answers is reported first, then the choice.

## Buttons

Circle goes on and picks the lit answer. Square opens the menu, triangle the
text log, L1 starts auto mode and R1 skips while held.

## Checks in PCSX2 Reader on Linux

Played from a new game to the second choice, partly by skipping. Pages were
compared with pictures in the opening concert, in the summary scene after
it, at both choices and in the 24 messages after the first one. Two
stretches of 34 and 35 messages were compared with the scene's script in
memory. All were there and in order, except two whose scene had already been
unloaded, so they could not be compared.

At both choices the cursor followed the d-pad and wrapped from the last
answer to the first. Picking an answer closed the choice, and the next line
was read. The menu and the text log hid the first choice and brought it
back. *Next choice* stopped at both choices and picked nothing. There the
message above the answers follows the choice in the backlog, because the
reader passes on the last line it held back only then.

Looking up 約束 in an answer marked both characters. 語り, broken over two
rows, was marked on both and opened its entry.

The four made-up recordings check wrapped rows and the ring starting over,
several messages on a page with the text log opened over them, a choice, and
a loaded state. Each of 11 rules of the script was broken on purpose, and
at least one recording changed every time.

## Not read and not seen

The game draws no speaker names, so none are reported. The menus, the text
log, the title screen, films and text inside pictures are not read.

No furigana, no choice with more than two answers and no answer longer than
a row was met. The script has an untested rule for such an answer. Later
chapters, the game's own save and load, playing by touch, Windows, Android
and Furoshiki were not tested.
