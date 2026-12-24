# あやかしびと －幻妖異聞録－ (PS2)

SLPM-66491, disc version 1.02, program 09AAEAD1. Both PS2 readers use
`SLPM-66491.lua`. No character table is needed.

## Reading the message window

The HuneX engine is a relative of CLANNAD's (SLPM-66302). The message at 0x23F138 is the script's
own text in Shift-JIS, 400 bytes. `【name】^` comes before what somebody says, `^` begins a new
paragraph, `<word,reading>` is furigana and `@n` marks a wait. The reader takes the name out as the
speaker and leaves out the space that sets a paragraph in. A `・` as a reading is a dot printed over
a character for emphasis, so it is not reported as furigana.

0x23F790 is 1 while a message is up, and 0x23F78C changes between 0 and 1 with each message. In the
state at 0x23F608, bit 1 is typing, 0x40 the wait for the button and 0x10 a choice. The script stops
in the middle of a sentence in two ways. A wait for the button (`_WTKY`) ends a part, and what follows
is reported as the next part. A pause that keeps pace with the voice (`_WTVT`) can come after a single
character, so the reader waits until the sentence is whole. Bit 0x40 is also set for one frame
between two such pauses, which is one reason a message has to stand for three frames.

The engine draws each text from an object with one entry for each step of its string: every
character, bracket, comma, paragraph and command takes one. The objects begin at 0x4C0E78, 300 bytes
each, with the message in object 4 or 5 and the answers from object 20. An entry has the row, the
width and the horizontal place. The object has the height of each row, which is larger where there
is furigana, so the cells are the game's own.

Answers are at 0x23F2D0, 100 bytes each, with their count at 0x23F600. The halfword at 0x4E8754 is
the lit answer from 0, or 0xFFFF before a direction is pressed, when circle picks nothing. A choice can
stand without a message under it. One question comes back with the answers already picked taken out.

Two floats at 0x1D15E4 and 0x1D15E8 are 0 while the message is out of sight behind the log or the save
screen. The message comes back afterwards without another report. The system menu leaves the message
in sight, and its words can still be looked up.

## Buttons

Square or right opens the system menu, left the log, up the bar with auto mode, skipping and
quick save. Select makes a quick save. The title screen wants START.

## Checks in PCSX2 Reader on Linux

From a new game through the prologue, the opening film, the first choice (two answers) and the
questions to すず (three answers, then two, then one), and some way beyond. About 50 messages were
compared with pictures, with every cell drawn over them. A program then compared 223 messages with
the raw text in memory and found no difference in text, speaker or number of cells.

Also seen: furigana at the start of a row, names, messages that go on after a wait, auto mode, going on
to the next choice (it stopped with nothing picked), the cursor in both directions, and a savestate
loaded in the middle of a message. Clicking 髪 at the end of a row opened 髪の毛, with 毛 on the next
row marked too.

The three synthetic recordings check a wrapped word, paragraphs, furigana, emphasis dots and the log;
speakers, waits and pauses with the voice; and choices with the cursor, with and without a message.

The menus, the log, the save screens, the opening film and texts drawn as pictures are outside the
script. The later chapters and the heroines' routes, a choice of more than three answers, Play by
touch, Windows and Android were not tested.
