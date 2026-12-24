# 時計仕掛けのレイライン -陽炎に彷徨う魔女- (PS Vita)

Unison Shift, published by Dramatic Create. **PCSG01015**, version 1.00, build `6692B314`
(`reader.build_id`). Profile: `vita3k/reader/profiles/PCSG01015.lua`, with no hooks.

One program holds four stories, listed on its title menu and unlocked in order: 黄昏時の境界線
(VNDB v10016), 残影の夜が明ける時 (v11093), 朝霧に散る花 (v16212), and 陽炎に彷徨う魔女, which is new in
this edition and has no VNDB entry of its own. The title record goes by the first and names the others.

## What is read

- Dialogue and narration in the window, one event a line, with the speaker and furigana, and a cell
  for each character.
- Text over the full screen (diaries and memories in the later stories): each line is reported as it
  is added, in a window of its own, so that the lines above it can still be looked up.
- Choices on the channel `choice`, with the cursor. The deductions in the investigations use the same
  command as every other choice (135 lists, 328 answers in the scripts), so they are read as choices.
  There is no quiz of another kind.
- The 27 lines of the story that are pictures, faded in over the full screen with no window: the
  letter in the opening minutes, one line in the first story, and scenes in the later ones. Each has
  a window of its own and a cell for each character.

A reading made only of dots (`・`) is an emphasis mark and is left out.

## What is not read

The opening films and other films, titles drawn as pictures, handwriting and signs inside
illustrations (the dialogue reads the notice and the letters aloud), lines that are only spoken and
never on the screen (the history has them), the system menu, the message history,
save, load and options screens, and what the Extra menu opens apart from story scenes.

## The engine

The game is made with HuneX's engine: archives that begin with `mrgd00`, scripts packed with `MZX0`,
and commands of an underscore and four characters: `_ZM` with a line number (a line), `_MTLK` (the
speaker), `_SELR` (an answer) and `_SELD` (show the answers). All text is Shift-JIS. Another game with
these signs should keep its text the same way, at other addresses.

Offsets are from the program's base, `0x81000000` in Vita3K. `reader.module("data")` gives nothing
in Vita3K, so the profile counts from `reader.base`.

| Offset | What |
| --- | --- |
| `0x454F1C` | the line as it was laid out, with its codes |
| `0x455874` | not zero while a line is up |
| `0x455870` | 0 or 1: the line is text layer 4 or 5 (the other one fades out) |
| `0x453724`, `0x455888` | the speaker's name, and whether it is shown |
| `0x44F582` | not zero for text over the full screen |
| `0x140204` | the window's opacity: 0 with the window hidden or the history open |
| `0x0E44DC` | a second opacity: 0 on the save and load screens |
| `0x2416CC` | a cover over the story: above 0 on the save and load screens |
| `0x24181C` | the system menu, with everything opened from it |
| `0x5190B8`, `0x5193E8` | up to 8 answers of 100 bytes, and their count |
| `0x5193F6` | the cursor, -1 before the player moves it |
| `0x4554FC` | state bits: `0x10` while a choice is up |
| `0x127B4C`, `0x5B1180` | the 0x78 text layers: used flags, and records of 0x174 bytes |
| `0x12FDB4` | the pictures of the scene, records of 0x204 bytes: shown, `+0x8` number, `+0x28` opacity, `+0x118` fade |
| `0xBFA60` | the table that the numbers count in, 0x2C bytes for each picture, the name first |
| `0x241824`, `0x24182C` | pointer to the history (800 records of 0x1C04 bytes), and the number of the newest |

A layer's record leads to one record of 0x24 bytes for each token of its string: a two-byte character,
one ASCII byte, or an `@` code with its value. The profile splits the string by the same rule and waits
until the two counts agree, so a line is never matched with the places of another. Rows wrap after 24
characters even inside a word, so a row's end is not reported; `^` is a break that the script wrote.

The codes: `<reading>base|`, `^`, `@wN` and `@hN` (size), `@n` (wait for a key, always last), `@a`.

The window's text is drawn in a space of 640x448, then moved down by 270.1 and stretched 1.3 times in
height. Text over the full screen has the stretch without the move. An answer is centred in its bar;
the bars stand 45 apart around the middle, each 7.5 further right than the one above.

A line that is a picture has three pictures, one for each font of the options (`_XSTX`), and the
script writes its text into the history beside it (`_WHST`, a record with 10 at `+0x1C`, the speaker
at `+0x19C2` and the text at `+0x1A0E`). The profile takes the text from there and the places from a
table of its own, measured on the pictures. A `_WHST` with a speaker is a line that is only spoken.
The history has only the start of 「……久我、三厳」, so the profile has that line itself.

## Buttons

○ goes on and confirms, × hides the window, △ opens the history, □ the system menu, START is the quick
save (and skips the opening film), L is auto play. The cursor of a choice starts on no answer.

## How it was checked

In Furoshiki on Linux, on 2026-12-22, against pictures of the game. The first story was played from a
new game to a little past the second choice, and continued from a save loaded from the title and from
one loaded inside the game, made while a choice was up. Every reported line was compared with the
game's own script files in part of this, and all of them were there with the right speaker.

Seen: lines, speakers, a name with furigana, bigger letters (`@w3`), lists of three and two answers with the
cursor moved and an answer picked, a word looked up in an answer's row and one split over two rows
(歩み寄って), and the skip to the next choice stopping at the first one. The system menu, the history, the
hidden window, the save and options screens left nothing to look up, over a line and over a choice,
and the text came back after each. The load screen did the same over a line.

The full-screen text belongs to the third story. It was seen by putting its scripts first in a test
copy of the game: two diary passages, one in each of the two frames, with the history and the system
menu opened over one, and a passage reached from a loaded save. The game did not save while a page
was up. The letter was seen in a new game and from a loaded save, and the other 26 picture lines by
the same kind of test copy. The system menu over a picture line left nothing to look up.

Words were looked up with `tools/lookup-check.py`, which clicks the first and last kanji of each row,
and each mark was on the character that was clicked:

| Kind of text | Lookups |
| --- | --- |
| window, one row, with a speaker and without | 2 and 2 |
| window, two rows (from a save) | 3 and 3 |
| window, three rows | 5 |
| choice of two answers | 4 |
| full page, new game (a first line, a full page, the other frame) | 1, 10 and 6 |
| full page, from a save | 10 |
| the letter (a picture), new game and from a save | 2 and 2 |
| the other 26 picture lines (the same clicks, made while each was up) | about 40 |

琉 and 久 alone have no entry in the dictionary used; the popup opened for the right character.

Not seen: a menu closed again while a picture line is still up (a made-up recording has it), the other three stories played in order, a list of more than three answers, an answer picked by
touch, a device, and Windows.
