# Shoujo Mahou Gaku Littlewitch Romanesque: Aria to Kaya to Kuro no Tou (SLPM-66633)

Script: `pcsx2/reader/profiles/SLPM-66633.lua`, program 841F7E7F (the disc's serial `SLPM_666.33`,
Littlewitch). The same file is in ARMSX2 Reader's assets. Title record:
`titles/littlewitch-romanesque.json` (VNDB v575; Jiten had no deck for it on 2026-12-22).

## What is read

- Speech balloons and the boxes for thoughts and narration, several at once: each has its own
  window (`text0`, `text1`, ...). A character that a later balloon covers cannot be clicked.
- Message windows (the blue band at the foot of the screen, with a face and a name).
- The speaker, as the game shows it: numbered characters without their number, unknown ones as ？.
- Readings over words, which this game uses for its spells (旋風 with テンペロ・アウラ) and for
  魔法院 (グリモワ).
- Rows inside a balloon are joined, so that words and sentences stay whole.

The message history (△) and any other screen drawn over the story take the text away until they
close. The text then comes back without being reported again.

## What is not read

- The opening after はじめから. It is a video, and its balloons are part of the picture.
- The lesson plan, lesson results, the dice game, the map and the menus. Most of their labels are
  pictures. The description of a quest on the map is text of the same kind as the story's
  (under a `CScriptQuestPlan`) and could be added.
- The message history itself.

There are no choices to read: none of the 928 script files on the disc has a choice command. What
the player decides is the week's plan, on the lesson screens.

## The engine

It is a later Littlewitch engine than Quartett!'s and shares no addresses or structures with it.
The program is C++ with its class names left in, and the screen is a tree of objects.

| Place | What |
| --- | --- |
| `0x004e3750` (u32) | Root of the tree |
| object `+0x24` (u32) | `1`; `0` while it is being removed |
| object `+0x60`, `+0x64` (f32) | Place, from the parent's |
| object `+0x84`, `+0x88` (f32) | Width and height |
| object `+0x164` (f32) | Opacity; not in a plain `CDecor` |
| object `+0x260`, `+0x264`, `+0x268` | First child, next sibling, parent |
| object `+0x274` | Class: `0x605718` `CLWTalkDecor` (a story scene), `0x5fe8c0` `CBalloonDecor`, `0x5ff678` `CTextDecor` |
| `CBalloonDecor` `+0x380` | Name of its shape (`RoundRect`, `Cloud`, ...) |
| `CTextDecor` `+0x380` | Text with its tags: pointer, length |
| `CTextDecor` `+0x570`, `+0x574` | Begin and end of the list of parts |
| `CTextDecor` `+0x5b4` | Parts typed so far |
| `0x005ac474` (u32) | Stack of the game's scripts, 0x8000 bytes |

A part is told by its class: `0x5ff7d0` a character (string at `+0x4`, length at `+0x8`, box at
`+0x14` as four i32), `0x5ff770` a pause, `0x5ff750` a row's end, `0x5ff730` and `0x5ff710` the
beginning and end of a word with a reading.

A screen is a branch of the root. The history opens as a branch after the story's, so the script
takes the story as covered while any later branch has something in it.

The speaker is not kept with the balloon. A `CLineTokenizer` (class `0x61ae08`: buffer, size,
position, line number) on the script stack is reading the scene's source. The script takes the
`id` of the last `@balloon` or `@message` before that position whose text is the balloon's.

The scripts are plain Shift-JIS text, compressed with LZSS in `IMAGE.BIN`; the table of files is in
the program (offset and size just before each name).

## Buttons

○ goes on, △ opens the message history, × closes it, R2 skips. The other buttons did nothing over a
line: there is no button that hides the balloons and no system menu in a scene. Save, load and
settings are under System on the week's plan.

## Checks

- **Made-up recordings** beside the script, replayed by `tools/replay.py`:
  - `wrap`: a word split over two rows, a pause, the typing;
  - `multi`: two balloons, the later over the earlier, one fading out, an oval one, a numbered and
    an unknown speaker;
  - `ruby`: a padded reading over a word, narration without a speaker;
  - `message`: two message windows, one after the other;
  - `menu`: the history over a line and closed again, then the next line. It fails when the rule
    for a covered story is taken out of the script.
- **PCSX2 Reader on Linux (software Vulkan)** (2026-12-22), about 4,300 characters from a new game
  into the second week:
  - the prologue's 110 balloons, the first dice lesson and the first quest (塔の探索), all equal to
    the disc's own script files with no line missing;
  - the week's plan, two weeks of lessons, the results and the dice game, with reading going on
    after each;
  - the history over balloons and over a message window; the settings and the save screen;
  - one save state loaded four times in a row: its line was given each time;
  - words clicked in a balloon and in a message window.
- **Message windows** did not come up in the part that was played. They were seen by changing two
  balloon commands to `@message` in the memory of a save state; the game drew them itself.
- **Not seen**: a message window reached by playing, the later weeks and endings, a saved game
  loaded, a word split over two rows clicked in the game, Windows, Furoshiki's PS2 core, ARMSX2
  Reader.
