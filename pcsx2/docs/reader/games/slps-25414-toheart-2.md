# ToHeart2 (SLPS-25414)

Tested in the Linux PS2 reader with the Japanese version 1.11, CRC 2BB1650D.
Keep the default names and use R1 at the after-school map to reach the gate,
then Circle to go home with Konomi. Repeat on March 2 to reach the three
suggestions on the way home. Press Down to highlight the first answer.

## Where the words come from

The first ToHeart profile uses a different layout. LunaHook helped locate
the current text buffer at 0x20ab10, but it lacks the earlier rows and
the answers. The pointer at 0x208450 leads to the rendered page instead.
Offsets below are hexadecimal.

- Follow the head at +500 via each node's +1c. The byte length and pointer
  at +2c and +30 describe Shift-JIS. Floats at +70 and +74 give the origin
  in 640 by 448. Full-width characters advance 26 units and rows advance 39.
  Bit 100 at +20 ends a passage. A blank node can carry the break.
- Keep one window per passage. At a regular wait +510 is 1. The menu
  and history set a bit in the second byte of +28. Withdraw the layouts
  until the page returns. The reader waits for the text to finish printing.
- In state 4 at page minus a0, the count and zero-based cursor are at
  minus 90 and minus 88. All ones means no highlight. Check +538 bit 100
  for visibility even when the menu is closed. Answer runs have bit
  1000000 at +20. Empty separators divide answers. Skip numbering and
  indentation but retain the original cell positions on wrapped rows.
- The game prints no speaker tags. The page history pointer and size
  are at 0x900640 and 0x900644. Starting four bytes in, each voice ID
  precedes a terminated string aligned to four bytes. Count every
  inline wait to line up voices with passages. Voice ID minus 1047
  indexes 32-byte entries after the eight-byte header at *0x27f830.
  Suffix 001 identifies Konomi and 007 identifies Yuma. Leave other voices
  and unvoiced lines unnamed. The shared 099 suffix is ambiguous.

## Checks and limits

Compared the opening pages, the bedroom, Konomi at the door and the
walk home with screenshots. A lookup of 這い出て highlighted both rows.
The three answers followed the prompt, including a two-row second answer.
Checked all cursor positions and looked up 遊園地 in the first answer.
Selected the second answer and read on through the climbing conversation.
Checked Triangle history, Square menu, save screen and Cross hide/restore
over both story and choice. No in-game save was written.

Continued through lunch and into Yuma's bicycle confrontation. Checked
a full nine-passage page and Yuma's next replies. The game draws F040
as ⁉ and F041 as ‼, each in one cell. Other private codes may remain.
After fast advance some earlier passages on a long page were missing
from status until the profile was reloaded.

The destination map, menus, history and name entry are outside the profile.
Parenthesized readings appeared inline. No separate furigana was seen.
Other routes, endings and Android were not tested. The synthetic recordings
cover wrapping, page growth, hiding, choices, punctuation and voice alignment.
