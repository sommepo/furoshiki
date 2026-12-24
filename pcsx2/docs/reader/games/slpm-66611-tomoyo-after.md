# 智代アフター ～It's a Wonderful Life～ CS Edition (PS2)

SLPM-66611, disc version 1.01, program 42E05BAF. Both PS2 readers use
`SLPM-66611.lua`. No character table is needed.

## Reading the message window

The HuneX engine shares CLANNAD's script state and answer format. Here the
name is a separate picture. The halfword at 0x2FF484 selects the nameplate,
with 0xFFFF for narration. Unknown plates are left blank. The message at
0x2FF228 is Shift-JIS. The script position at 0x2FFCFC distinguishes two
successive lines with identical wording. The window flag is at 0x22EEDC.
Bit 0x40 at 0x2FFA10 is the wait after typing. The square menu sets
0x58E6F8 and the triangle backlog sets 0x22661E. Both leave the text
in memory. Closing either restores the cells without another report.

The default window has 26 columns. A line beginning with 「 indents its
continuation one column. A stop can hang in the margin, and a small kana
can carry the preceding character to the next row. These are changes of
position only. On June 28, looking up 用 at the right edge highlighted
用 and 意 on separate rows and opened 用意.

Bit 0x10 replaces the message with choices. The count at 0x2FFA08 follows
eight 100-byte slots starting at 0x2FF6E8. The halfword at 0x599E7E is
0xFFFF before a direction is pressed, then the zero-based answer. Up
from no selection goes to the last answer. Circle confirms it.

## Checks in PCSX2 Reader on Linux

From a new game, compared samples of narration, dialogue and wrapping with
pictures, including the lines leading to the June 28 choice, the three
June 30 quiz questions, the two July 1 coffee choices and the July 7 choice
about luggage. Checked both
two and three answers, the cursor, skipping to the next choice and a
lookup of ダイヤフラム in the middle answer of the third quiz question.
The opening movie produced no message cells. On July 7 the nameplates
included the joint 智代・朋也 and the change from 女の子 to とも.

The five synthetic recordings check window visibility and restoration,
speaker changes on repeated text, a word across two rows, punctuation and
small kana at the margin, and switching from dialogue to separate answers.
The choice recording supplies cursor movements. Cursor reports were checked
live with the control channel.

Menus, backlog contents, films and Dungeons & Takafumis are outside the
profile. No full-screen prose or furigana was seen. Alternate fonts,
later routes, Windows and Android were not tested.
