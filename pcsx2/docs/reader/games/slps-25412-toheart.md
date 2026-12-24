# ToHeart (PS2, SLPS-25412)

Disc version 1.03, program F83244ED. No character table is needed.

## Reading a page

The interpreter keeps a pointer to the current scenario at `0x338d08` and
a position in 16-bit words at `0x454a90`. The pointer changes between
scenes. Each character is a Shift-JIS code stored as a little-endian word.
The font uses `0x86a2` for a horizontal bar. The five sets of name commands
starting at `0x44d` insert individual characters from the player's name
fields. Empty positions take no space.

The interpreter stops on `0x3ea` within a page or `0x3ec` at its end. Read
back from that position, skipping timing, voice and drawing commands. The
second argument of voice command `0x47e` identifies the speaker. The picture
has no nameplates. The profile assigns あかり, 志保, レミィ and 雅史 from
their voices and leaves unvoiced and unidentified lines without a speaker.

The grid at `0x3375c0` has ten rows of 21 slots. In each 28-byte slot
the first three words give occupancy, x and y. In a 640 by 448 picture the
first cell starts at (47, 40) with steps of 26 across and 36 down. An
indent takes a slot. A visual wrap adds no character. The script's explicit
break between waits is `0x3e8`. Each part has its own window, so the older
lines of a page stay available for lookup. The visibility word at
`0x3375b4` and modes 10 and 11 at `0x344d28` let the reader withdraw the
cells while the page is hidden, the options are open or the backlog is up.

## Choices

Command `0x50` has pairs of offsets to branches and labels in the current
scenario. The labels start with a speed command. Match them to the last
occupied slots of the page and keep the letter and space of each answer.
The first slot's colour at byte 20 turns red (`0x8000007f`) when selected.
Initially no answer is selected. The profile reports the prompt before
the answers, which share one choice window with a line break between them.

## Checks in PCSX2 Reader on Linux

Started a new game with the default names. Compared the alarm, the bedroom
pages and the walk to school with the picture. Checked the difference
between the given name and nickname in Akari's and Shiho's speech.
Looked up 布団 and the word つき合い split after つき. The dictionary
highlight followed both rows. In the introduction to Akari the reading
of her surname is printed in parentheses on the line. No separate ruby
was seen. Opening the backlog and options removed the cells, and closing
each brought them back.

Used On to the next choice and checked two and three answers, including
the cursor before and after moving it. On March 3 chose A to walk home
with Akari, then B in the conversation on the way. On March 4 chose A
for Serika's fortune telling. On March 7 chose B at the arcade and
checked Masashi's reply. The runs between these points used fast advance.
Individual lines throughout those runs were not all checked.

The title, name entry, system menus, backlog and minigames are outside
the profile. Other routes, later choices, custom names, Windows and
Android were not checked. The synthetic page recording covers timing,
a wrap, voice and name insertion, hiding and restoring the page and
clearing it. The choice recording covers a prompt and three answers.
