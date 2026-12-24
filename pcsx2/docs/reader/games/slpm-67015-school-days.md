# School Days L×H (PS2)

SLPM-67015, disc version 1.01, program 5EEDFFC5. Both PS2 readers use
`SLPM-67015.lua`. No character table is needed. The script sets no hooks.

## How the game keeps its text

The game is a film played from the disc. The subtitles are not part of the
picture: the game draws them itself from Shift-JIS strings in each scene's
file, which also has their times and speakers. The one on screen is kept in
a slot of its own.

| Address | What |
| --- | --- |
| 0x1D06AA0 | The subtitle: shown (0 or 1), pointers to the speaker, the first row and the second row (0 when there is none), its start and its end on the scene's clock (u32 each) |
| 0x24EC8C | The scene's clock, 60 to a second |
| 0x24ECCC | What is on screen: 0 the film, 1 the pause bar, 7 the answers come in, 6 a choice, 8 the answers go, 20 the text log, 100 the save screen, 110 the load screen, 150 the question about leaving for the title |
| 0x24ED64 | 1 while the subtitles are switched on |
| 0x24EC18 | How many answers a choice has |
| 0x1D06B00 | Pointers to the answers. Each text begins after a number of two bytes |
| 0x24EB1C | The lit answer, from 0, and -1 while none is lit |
| 0x24EBB0 | The frames left to answer |

The picture is 640 by 448. A full-width character is 24 by 24 and a
half-width one 12 by 24. Rows are centred: a single row at y 374, two rows
at y 350 and 374. Answers share the row at y 374, each centred in its part
of the width.

A subtitle is reported once it has been the same for three frames, with its
speaker, and nothing is left to look up when it goes. The game shows the
speaker only by the colour of the text. A line without a speaker is a
thought or narration.

The two rows of a long subtitle are separate strings. All 809 of them on
the disc were read, and each is parted between phrases, so no word runs over
two rows. The reader keeps the row break.

## Choices

A choice has one or two answers and stays for five to seven seconds. With a
single answer the player says it or stays silent. No answer is lit at first.
Left and right light one, and circle picks it. Circle does nothing while
none is lit. When the time runs out the story goes its own way.

No button opens a menu during a choice, and the time cannot be stopped with
the game's own pause. To look up a word in an answer without losing time,
pause the game from the reader.

## Buttons

Square stops the film and opens a bar with the save screen, the load screen
and the title. The voice and the clock stop with it, and the subtitle stays
on screen, so it can be looked up for as long as needed. Triangle opens the
text log, select switches the subtitles off and on, start turns on auto
mode, which answers at random, L1 goes back in the scene, R1 goes to the
next scene, and L2 and R2 change the volume. Circle does nothing while the
film plays.

Playing by touch uses circle, so a tap picks an answer. The other buttons
the game needs are added on screen.

## Checks in PCSX2 Reader on Linux

Played from a new game past the first choice. The lines were compared with
the disc's own scene files: all 95 subtitles of the four scenes before the
choice were reported, with their speakers, and nothing else was. Subtitles
with one and two rows were compared with pictures, and their places fit the
drawn text.

The first choice was answered both ways and also left until the time ran
out. The three led to different lines, and all were read. The lit answer
followed the d-pad.

Over a subtitle, the pause bar left it in place. The text log, the save
screen, the load screen, their questions and the question about the title
took it away, and it came back without a second report. The next subtitles
were read after the save and load screens were closed. With the subtitles
switched off nothing was left to look up. Eight buttons were tried during
the choice, and none opened anything over it.

A state loaded several times over the same subtitle or the same choice gave
it again each time. Going back in a scene does too.

Looking up それから and 彼女 in the two rows of one subtitle and 違う in an
answer opened their entries.

*Next choice* gives up after 15 seconds without a line. The film is silent
for longer than that before the first choice, so it stopped on the way.
Asked again, it stopped at the choice and picked nothing. 29 of the 750
scenes with subtitles have a silence of that length.

The four made-up recordings check subtitles of one and two rows, menus over
a subtitle and over a choice, choices with two answers and with one, and a
loaded state. Each of 20 rules of the script was broken on purpose. 18
changed at least one recording. The other two are about the lit answer,
which a recording does not store, and were checked in the game.

## Not read and not seen

1,175 short lines, such as sighs and announcements, are written only in the
game's text log and never drawn as subtitles. They are not read, and neither
are the text log itself, the menus, and text that is part of the film's
picture.

A choice with one answer was checked only with a recording. The game's code
has another kind of choice, drawn as pictures, that was not met. Later
episodes, playing by touch, Windows, Android and Furoshiki were not tested.
