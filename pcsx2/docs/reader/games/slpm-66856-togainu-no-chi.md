# 咎狗の血 True Blood (SLPM-66856)

Script: `pcsx2/reader/profiles/SLPM-66856.lua`, program 9D9C0DB5 (the disc's serial `SLPM_668.56`,
Kadokawa Shoten / Nitro+CHiRAL 2008). The same file is in ARMSX2 Reader's assets. Title record:
`titles/togainu-no-chi.json` (VNDB v434).

## What is read

- Narration and dialogue in the message box, including messages split into parts by `k` waits
  (each part reported once complete) and explicit `r` line breaks.
- Automatic line wraps: the game wraps words across rows without inserting `r`, so wrapped words
  stay joined in one text with each character's cell on its own row.
- Speakers: the speaker index (0 to 54, `0xFFFFFFFF` on narration) resolved through the program's
  speaker name table.
- Furigana: `b<reading>.<<base>>.` annotations reported as ruby offsets on the base text.
- Choices on the channel `choice`, with the cursor for playing by touch (`-- reader: touch press`).
  The message underneath stays up and is emitted before the choice.
- Hiding the message window (`×`), opening the backlog (`△`), or opening the system menu (`□`)
  withdraws the overlay layouts and restores them when closed without duplicating the line.

## What is not read

- The title screen, opening movie, backlog (`△`), and system menus (`□`: セーブ, ロード, 環境設定,
  ゲーム終了).

## The engine

Same engine family as ひぐらしのなく頃に祭 カケラ遊び (`SLPM-66913`). The disc's ISO directory
holds only `SYSTEM.CNF`, `IOPRP310.IMG`, and `SLPM_668.56`; game archives sit in raw sectors.
The script is held in memory: each message command begins with opcode `0x86` (11 bytes before
the string), followed by a 2-byte message ID, `0x00 0x01`, a 4-byte speaker/face header, and a
2-byte string length.

Text is Shift-JIS with single-byte kana and punctuation (`0xA0`..`0xDF`) indexing a 64-entry
16-bit Shift-JIS table in the program, plus one-letter control codes: `!` (literal ASCII byte),
`b<ruby>.<<base>>.` (furigana), `k` (wait for button), `r` (line break), `v<path>.` (voice file),
and `w<frames>.` (wait).

The scene object is reached through a static pointer in the program:

| Place | What |
| --- | --- |
| `0x0021afa8` | 64-entry u16 Shift-JIS table for bytes `0xA0`..`0xDF` |
| `0x00214540` | 55-entry speaker table (`{ u32 name_ptr, u32 color }`, 8 bytes each) |
| `0x0022d3b4` | Pointer to the scene object |
| scene `+0xcb4` (u32) | Speaker ID (`0..54`, `0xFFFFFFFF` on narration) |
| scene `+0xcbc` (u32) | Pointer to the current message string in the script |
| scene `+0x1bbc`, `+0x1bc0` | Message box left and top in the 640 by 448 picture (`32`, `303`) |
| scene `+0x1be0`, `+0x1be4` | Begin and end of 48-byte glyph layout entries (`+4` `x0,y0,x1,y1` floats, `+44` reveal time in ms; entries shorter than 15 px are ruby glyphs) |
| scene `+0x1c0c` (u32) | 1 while the message box is open |
| scene `+0x1c10` (u32) | Message box alpha (`100` open, `0` closed) |
| scene `+0x1c14` (u32) | Visibility alpha (`100` visible, `0` while hidden, backlog, or menu is up) |
| scene `+0x1c54` (u32) | Message clock in ms |
| scene `+0x1cf8` (u32) | Pointer to `CSelectWindow` while a choice is up (`0` otherwise) |
| scene `+0x1dd4` (u32) | Active command vtable (`0x001f3e78` for choices) |
| scene `+0x1de8` (u32) | Number of answers in the active choice |
| scene `+0x1dec` | Array of u32 pointers to plain Shift-JIS answer strings |
| `CSelectWindow` `+0x58`, `+0x5c` | Begin and end of choice item pointer array (each item holds 28-byte glyph boxes at `+0x00`/`+0x04`) |
| `CSelectWindow` `+0x68` (u32) | Lit answer index (`0..count-1`), `0xFFFFFFFF` until the d-pad is pressed |

Choice bars stand centred around `y = 158` in the 640 by 448 picture, 40 px apart (rows at `y = 126`
and `y = 166` for two answers, measured from screenshots), with each item's glyph boxes offset by
`x + 57`.

## Buttons

○ advances text and confirms a lit choice (with no answer lit, ○ picks nothing). × hides/restores
the message window and cancels menus. △ opens the backlog. □ opens the system menu. L1 skips text.
START skips movies.

## Checks

- **Made-up recordings** beside the script, replayed by `tools/replay.py`:
  - `SLPM-66856.wrap.rec`: spoken line with speaker lookup, 1-byte kana, `!` ASCII escape, `v`
    voice tag, furigana (`b...<...>.`), ruby glyphs filtered out, and a word split across two rows.
  - `SLPM-66856.parts.rec`: narrated multi-part message with `k` wait and `r` line break, hiding
    and restoring the window (`VIS_ALPHA` 0 -> 100) without duplicating the line, and closing.
  - `SLPM-66856.choice.rec`: message underneath a 2-answer choice emitted strictly before the
    choice, choice glyph cells, cursor movement, and choice closing.
- **PCSX2 Reader on Linux (software Vulkan)** (2026-12-21): from a new game through the narrated
  prologue, opening movie, Bl@ster introduction, interrogation room, and Keisuke's arrival to the
  first choice (`やっぱりダメだ` / `…………`) and picking an answer:
  - multi-part narration with `k` pauses (`国家、` -> `それは集合的なアイデンティティの担い手。` -> `国民、`);
  - furigana (`-The 3rd division-` with `ザ　サード　デヴィジョン`, `Bl@ster` with `ブラスター`);
  - spoken lines with speakers (`エース`: `「いよーっす、アキラー」`);
  - hiding (`×`), backlog (`△`), and system menu (`□`) withdrawing and restoring cells without
    duplicating the line;
  - split-word click lookup on `集` in `集ま|る`, opening `集まる` with highlights on both rows;
  - first choice reported with both answers, cursor `-1` before d-pad (○ picks nothing), moving
    `0` / `1` / `0`, click lookup on `やっぱり`, picking answer `0` clearing the choice;
  - `next-choice` from several lines before the choice stopping at the choice with nothing picked;
  - nothing reported on the title screen or during the opening movie.
- **Not seen**:
  - choices with three or more answers (all 19 choices scanned in the script have two answers,
    though the layout formula centres any count around `y = 158`);
  - full-screen text pages (none met in the opening);
  - anything past the first choice, saved game loads, Windows, Furoshiki's PS2 core, or ARMSX2 Reader.
