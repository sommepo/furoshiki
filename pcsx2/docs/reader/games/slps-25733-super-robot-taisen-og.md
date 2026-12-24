# Super Robot Taisen: Original Generations (SLPS-25733)

- **Title:** スーパーロボット大戦OG ORIGINAL GENERATIONS (Banpresto, PS2, 2007)
- **Serial:** `SLPS-25733`, disc version 1.04
- **Build ID:** `81BF0DFE`
- **Profile:** `pcsx2/reader/profiles/SLPS-25733.lua` (copy in `armsx2/ARMSX2/app/src/main/assets/reader/profiles/SLPS-25733.lua`)

## What is read

- The story's messages, in scenes and on the map, with the speaker.
- The lines pilots say in battle animations, with the speaker. They go on by themselves after about 2 to 10 seconds at normal speed. That is enough to look up one word in most lines; for more, pause the game.
- The narration that scrolls up the picture before a chapter, one paragraph at a time. The places of the characters follow the rows.
- The page with the scenario's title and the conditions for victory, defeat and the skill point (熟練度).
- The glossary entries (用語解説) that `□` opens from a message with green words, also an entry opened from another entry. The whole entry is reported at once; the five rows on the screen can be clicked.

A row that the game breaks in the middle of a sentence is joined to the next one, so a word split over two rows is looked up whole. A break after the end of a sentence is kept.

## Memory map (`81BF0DFE`)

| Address | Type | Meaning |
| --- | --- | --- |
| `0x0072F6C4` | `u32`, every 16 bytes, 32 slots | The open windows, 0 for a slot not in use. Slots in use can have gaps between them |
| window `+0` | `u32` | Kind: `0x57A9A0` a message, `0x57C2F0` the conditions |
| window `+0x3C` | `u32` | `1` in front, `0` covered by another screen |
| message `+0x44` | `u32` | `1` the wide window of a scene, `0` the window on the map |
| message `+0x1550` | `u32` | What lies over the message: its first word is `0x57E830` for the glossary, `0x57F270` for HELP |
| message `+0x2620` | `cstr[3]`, 0x80 each | The rows, Shift-JIS. `<` and `>` stand around a glossary term |
| `0x00735C28` | `u32` | Counts the messages of a scene |
| conditions `+0x460`, `+0x5E0`, `+0x760` | `cstr[3]`, 0x80 each | Victory, defeat, skill point |
| conditions `+0x96A` | `cstr` | The scenario's title |
| `0x00604750`, `0x006070E4` | `u32` | Both `1` while a battle is shown |
| `0x006864DC`, `0x006864E4` | `u32` | Addresses of the speaker's name and the line in a battle, 0 while the box is empty. `/` begins a row, `v` ends the line |
| `0x0088D404` | `u32[]` | The glossary entries opened, one over another; how many is at `0x00582BA0` |
| `0x0088B16C` | `u32` | `0` the entry is in the upper half of the picture, `1` the lower half |
| `0x0088B160` | `u32`, 0xB8 for each half | The first visible row of the entry |
| `0x00BF207C`, `0x00BF20F4`, `0x00BF210C` | `u32` | Addresses of the tables `KeyW` (entries, 10 bytes each), `Expl` (an entry's rows), `Sent` (the text of a row) |
| `0x007321E8` | `u32` | `6` while the narration scrolls. Its list stays in memory afterwards |
| `0x007321E8` | 0x18 bytes a row | The narration's rows: height at `+8` (`f32`), text's address at `+12`, `4` at `+16` while shown, brightness at `+24` (`f32`, up to 128) |

Characters are 20 apart in a picture of 640 by 448, except on the conditions page, where kanji are 19.9 wide and the rest 14.3.

## Controls

- `○`: go on; `R1` + `○`: fast forward; `R1` + `START`: skip the scene
- `△`: message history; `□`: glossary; `SELECT`: help
- `L3`: marks the glossary terms in green or not. The places of the characters stay the same.
- `R3`: messages go on by themselves
- No button hides the message window.

This is a strategy game with maps and commands, so the script has no `touch` line.

## Not read

- Choices of a route. The first one, between リュウセイ and キョウスケ at the start of a new game, is made of pictures. The program also has names for later ones (地上ルート, 宇宙ルート, ヨーロッパルート, 極東ルート). They were not reached, and how they look is not known.
- Menus, the help pages, the message history, and the notices of experience and money.
- The libraries of characters, robots and terms (図鑑), and the pages of units and pilots.
- Labels, numbers and names on the map.

## How it was checked

Played in PCSX2 Reader on Linux on 2026-12-22, on リュウセイ's route: a new game, the whole first chapter 「セカンド・コンタクト」 (its scenes, a map of six turns and about 30 battle lines), the intermission, the narration, and chapter 2 「パーソナルトルーパー」 up to the first talk on its map. A save made after chapter 1 was also loaded from the title and played on.

The lines and speakers were compared with pictures, and the places of the characters were drawn over the picture for every kind of page. Words were looked up on messages of one, two and three rows, a battle line of two rows, the conditions, glossary entries and the narration. No lookup failed. Nothing can be clicked under the message history, the help page, the map, the menus or the save screen, and skipping a scene sent no line that was not shown.

Not checked:

- キョウスケ's route, OG2, and the part called OG2.5
- the conditions page with more than one condition in a part: the distance between its rows (24) is a guess
- messages that go on by themselves (`R3`)
- ARMSX2 and Windows
