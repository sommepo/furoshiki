# コープスパーティー ブラッドカバー リピーティッドフィアー (PSP)

5pb./Team GrisGris, 2010. Disc **ULJM-05704**; `EBOOT.BIN` checksum `AFAE5C9E`
(`reader.build_id`). Profile: `assets/reader/profiles/ULJM05704.lua`. It hooks nothing.
LunaHook and Agent have no entry for this disc.

## What is read

- **The message window**: each message once all of it has been typed and it has been up for four
  frames, with the speaker of the name plate (joint names such as 結衣・あゆみ and ？？ as the
  plate has them) and a cell for every character. The text of examined objects comes through the
  same window, without a speaker.
- **Choices**: both answers, their places and the lit one. The game's choice window has room for
  two.
- A word that the game spaces out for emphasis (歩　い　て) is joined, so that it can be looked up.
  This happens from four characters on.

## What is not read

- The menu (△), the item and name tag lists and their descriptions, the title screen and the save
  screens.
- What the player skips through.

## How the game keeps its text

The windows are objects at fixed places in the program, which is not relocatable:

- `0x08dc3580` is the interface. The word at `+0xa4 + 4*i` is 1 while window `i` is open (2 the
  message, 3 the choice, 4 the name plate). The timers at `+0xd4 + 4*i` count to 12 as a window
  opens. The pointers to the windows are at `+0xfc + 4*i`.
- The message window (`0x08dc4500`): the text typed so far at `0x08dc4998`, Shift-JIS, with `/n`
  at a row's end; its state at `0x08dc4aa0` (0 empty, 1 about to type, 2 typing, 3 complete).
- Strings are objects with a pointer and a length. The name plate's is at `0x08dd68f8`, the
  answers' are at `0x08dcf3fc` and `0x08dcf40c`, and the choice's cursor is at `0x08dcf420`.
- The font has one width: 14 pixels for a full-width character. Rows begin at (59, 217) and are
  16 apart. Answers are centred on x = 240, from y = 74, 18 apart. The choice window slides in
  from the right by 20 pixels, so a picture taken early shows it out of place.
- The chapter scripts are plain text with Japanese commands (`文字表示:`, `選択肢:`). They are
  compressed on the disc (`image.bin`), and the current chapter's is in memory.

## Buttons

Circle goes on and examines, cross cancels, triangle opens the menu while walking (not during a
message). Walking uses the d-pad.

## How it was checked

- **Furoshiki on Linux** (the real game, 2026-12-26): from a new game through chapter 1's opening
  to the ruined classroom (some 230 messages), then the plank, the door and 世以子's first scene.
  Speakers, joint names, ？？ and thoughts in （） match the pictures. The はい/いいえ choice from a
  start of the program and from a saved state, with the cursor and the second answer taken.
- **Lookups** (`tools/lookup-check.py`): the first and last kanji of
  each row of a two-row message with a spaced-out word and of the choice; the marks sit on the words.
- **Furoshiki on Android** (Lenovo Y700, a test copy of the app): a message and the choice from saved
  states, the next message by circle, a word in each looked up by touch.
- **Tests**: `ULJM05704.choice.rec` (made-up text): a spaced-out word on a second row, the speaker,
  a message with a choice, the cursor.
- **Not seen**: a message of three rows, a choice met while walking, the later chapters, an ending.
