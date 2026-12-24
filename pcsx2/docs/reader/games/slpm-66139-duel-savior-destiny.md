# デュエルセイヴァー デスティニー (Duel Savior Destiny, PS2)

SLPM-66139, disc version 1.02, program EDAF602D. Both PS2 readers use `SLPM-66139.lua`. No
character table is needed. The game is GIGA's, published by Alchemist, and its program is a C++
version of the PC engine with the class names left in it. It is the first game of this engine here.

## Reading the message window

Every text on the screen is an object of its own. The pointer at 0x262FAC gives the message's, and
is 0 when there is none. At +0x58 of a text object is a list of its characters: a list has its
first node at +4 and its last at +8, and a node has the next node, the one before and the
character. A character has its place at +0x1C and +0x20 on a 640 by 480 picture (18 by 24 for each
cell), how it is drawn at +0x3C (0 waiting, 1 appearing, 2 shown, 5 hidden), its Shift-JIS code at
+0x58, and 1 at +0x74 when it is a small picture, such as a drop of sweat.

0x253228 is the message's number, and 0x252EB8 the speaker's name in Shift-JIS, which is set in
scenes whose window shows no name too. The game has no furigana. Unusual readings stand in brackets in
the text, as in 救世主（メサイア）.

The message as the script has it is at 0x252DB8, 256 bytes with codes: `@v` a voice, `@h` a face (four
digits and two letters), `@g` a small picture, and other letters with or without a number. It is
needed in two cases:

- Where the face changes in the middle of a message, the rest of the characters come into the list
  only after a pause for the voice. The script reports the whole message at once and adds the places
  as they come.
- After `@k` a message is added to the one before it (ぼこっ！ and then がつっ！). Only the new part is
  reported.

The log, the save and option screens and the hidden window put every character in state 5. The places
are taken away then and come back afterwards without another report. The system menu leaves the message
in sight, and its words can still be looked up.

## Choices

A menu of answers is the object at 0x263024 (it begins with 0x386EF0). It has up to ten pointers from
+0x58, the pointer of the lit answer at +0x80, and each answer has its text object at +0x68. No answer is
lit while the system menu has the buttons.

The map, where the player picks a place to go to, is the object at 0x263020 (0x386E00). It has a
pointer for each of the 15 places from +0x58, 0 for a place that is not on offer, and the lit one at +0x94.
The names are at 0x25E840, 0x108 bytes each. The game draws only the lit place's name, so all names are
reported as answers and only the lit one can be clicked. A place keeps its old pointer after it is no
longer lit, so that pointer is not to be followed. The directions move by where places are on
the map, not by the order of the list.

Both are reported on the second frame that they exist, before they are drawn. Going on to the next
choice presses the button every eight frames, and a choice that waited as long as a message does was
answered before it was reported.

## Buttons

Circle goes on and picks the lit answer. Cross or L2 hides the window. Square opens the system menu,
as does down from the last answer. Up shows the log, triangle is auto mode. START skips the opening film.

## Checks in PCSX2 Reader on Linux

Read from a new game through the prologue, the opening film, the first fight (won), the first map (four
places), a fight that was lost, a third fight, a map of ten places and the first menu of answers, and on
past it: about 4,000 messages, with pictures compared at more than a dozen places. A program compared
about 400 messages with the script's own text; that comparison found the two cases above, which were
then mended and read again. Most of the 4,000 were read before that, with the ends of about one message
in a hundred missing.

Also seen, with a picture of each:

- The system menu, the log, the save screen, the option screen and the hidden window, over a message and
  over the answers. Over the map: the system menu, the option screen and the hidden window. Reading went
  on after a full screen was closed.
- The cursor in both directions, and an answer picked.
- One savestate loaded twice, with the message and the answers given again.
- Going on to the next choice, which stopped at the answers with nothing picked. It was not tried up to a map.
- 態度, broken over two rows: a click on 態 found the word and marked both characters.

The synthetic recordings check a wrapped word with a picture and spaces after it, messages passed too
soon, a hidden message, a message in two parts, a message added to another, the map, the answers, and a
choice that comes at once.

The fights' labels, the menus, the log, the films and texts drawn as pictures are outside the script. The
later chapters and the heroines' routes, a menu of more than two answers, Play by touch, Windows and
Android were not tested. The hardware renderer was drawn wrongly by a software Vulkan driver
(outlines without letters), so the game was read with the software renderer; no
graphics card was tried.
