# Ar tonelico: Melody of Elemia (SLPS-25604)

- **Title:** アルトネリコ 世界の終わりで詩い続ける少女 (Gust / Banpresto, PS2, 2006)
- **Serial:** `SLPS-25604`
- **Build ID:** `C77C957B`
- **Profile:** `pcsx2/reader/profiles/SLPS-25604.lua` (copy in `armsx2/ARMSX2/app/src/main/assets/reader/profiles/SLPS-25604.lua`)

## What is read

- The story's scenes, in all their layouts: small windows over the characters, the wide window under the large portraits, and flashbacks.
- Talk with people in towns, what shopkeepers say, notices of things found, and the scenes in a character's inner world. All of them use the same five windows.
- Speakers. The game draws a name as a picture with a number, and the script has the list of the 165 names.
- Choices, with the cursor. The whole story has 64 of them, with up to four answers.
- Large and small letters (the size commands), pictures of buttons inside a sentence, and the Latin letters inside `「」`.

A row that the game breaks in the middle of a sentence is joined to the next one, so a word split over two rows is looked up whole. A break after the end of a sentence is kept.

## Memory map (`C77C957B`)

| Address | Type | Meaning |
| --- | --- | --- |
| `0x00C3FB98` | struct[5] | The windows, 480 bytes each |
| `+0` | `u16` | Kind, `0xFFFF` while the record is free |
| `+19` | `u8` | `0` open, `1` opening, `2` closing |
| `+42` | `u16` | Number of the name picture, from 1; 0 for none |
| `+72`, `+76` | `u32` | The first character's place, in 1/16 pixel; the picture's corner is (1728, 1824) |
| `+86`, `+92` | `u16` | A character's width; the space between two rows |
| `+94`, `+95` | `u8` | Characters in a row at most; characters typed out (it goes on counting past the end) |
| `+194` | `u16[]` | The height of each row |
| `+244` | `cstr` | The text, Shift-JIS with commands |
| `0x00C40507` | `u8` | `1` once ○ was pressed on a message that is all typed out |
| `0x00A7A7C8` | `u16` | Number of story events that run |
| stack | struct | The running event's data, 0x8120 bytes. The word at `+4` is the address of the data 23344 further on, which is how the script finds it. In it: `+1110` a choice is open, `+21492`/`+21496` its place, `+21500` the number of answers, `+22546` the cursor, `+22568` the answers (32 bytes each, the text's address at `+4`) |

The commands and the bytes that each takes are in a table at `0x0058DF00`. `CR` is a new row, `IMnn` a picture that takes one column, `SCnn` a size (hexadecimal, in 32nds of the usual one), `VBnn` shakes the window, `#n` changes the font until `##`. A pair of Latin letters that is no command is drawn as one wrong character: the old man's 「あり得ん！」 in the shop has two of them in the game itself.

A closed window's record stays as it was. In an event its state says that it closes. For a notice in the field or a shopkeeper's words no event runs, and only the byte at `0x00C40507` tells that the text has gone.

## Controls

- `○`: go on, answer; `×`: go on, or leave a choice that can be left
- `△`: the main menu, only while walking
- No button opens a menu or a history, or hides the window, over a message or a choice.
- `Up` / `Down`: move in a choice
- `START`: skips a film

This is a role-playing game with walking and battles, so the script has no `touch` line.

## Not read

- Menus, item texts and shop lists, the crafting screens, and battles with their voices and commands.
- The words over the opening films, which are pictures.
- The game's own language (Hymnos) where it is written in its own script.

## How it was checked

Played in PCSX2 Reader on Linux on 2026-12-22, from a new game through the opening in Platina, the airship, the forest and the crash site, until the first free walk there. The lines and speakers on the way were compared with pictures.

The first choice is hours further on. To see choices and later places, a test copy of a save state was changed so that it starts a story event by its number. Read this way: the scene in which Jack joins and the talk and the shop in that place, choices with two and four answers, large and small letters, the crafting lesson, the wide window, and one scene of Misha's inner world. The places of the characters were drawn over the picture for each of these layouts.

Checked over a message and over a choice: every button. In the field: the main menu and its settings screen. In the shop: buying, leaving and coming back. Nothing is left to click once a text has gone, and the next one is read. The same save state loaded twice gives its line, and its choice, both times. `SLPS-25604.menu.rec` holds the rule for texts that close outside of an event.

Not tested: the save screen, which only a save point opens and none was reached, the later story played through in order, talk topics at rest points, ARMSX2 Reader, Furoshiki's PS2 core and Windows.
