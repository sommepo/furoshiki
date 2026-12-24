# ダンガンロンパ１・２ Reload (PS Vita)

Spike Chunsoft, 2013. One program with two games, chosen on its first menu: ダンガンロンパ
希望の学園と絶望の高校生 and スーパーダンガンロンパ2 さよなら絶望学園.

| Title ID | `eboot.bin` (`reader.build_id`) | Version | Profile |
| --- | --- | --- | --- |
| **PCSG00202** | `CD9F0072` | 1.00 | `reader/profiles/PCSG00202.lua` |

The profile installs no hooks. It reads the data segment once a frame.

**Surface sync has to be on.** Furoshiki turns it on for this game when it starts and says so; the
player's own setting stays as it is. With it off, ○ does nothing
while the player looks around a room, and the first game does not go past its first
investigation. With it on, both games play.

## What is read

- **Messages** in both games: dialogue, narration, thoughts, investigation talk and the
  explanations in green, each once it is typed out, with its speaker and a cell for every
  character. A row that ends a sentence starts a new line. Any other row goes on in the next, so
  that a word split over the two is looked up whole.
- **Class trial talk** in the first game, also the lines in the middle of a debate.
- **Choices**: the answers as one event of the channel `choice`, with cells and the cursor, for
  two and three answers. The question above them is read as a message.

## What is not read

- The statements that fly across the screen in a nonstop debate, the bullets, and the other
  minigames of the trials.
- The handbook, the message log, help, options, the save and load questions, the main menu, the
  introduction cards of the students and films.
- No furigana was seen over the text of a message in either game.

## Memory

Addresses are Vita3K's, where the data segment is at `0x81270000`. Each game has its own code and
its own copy of these; the header of the profile has the offsets.

| | First game | Second game |
| --- | --- | --- |
| Script object, 0 while the other game runs | `0x8128edf4` | `0x812a833c` |
| Message: speaker at +2, rows from +4 | `0x8133044c`, 5 rows of 0x6c | `0x8136d746`, 4 rows of 0x38 |
| 1 while the line waits | +0x331 | +0x790 |
| Flags | `0x8131b434` | `0x8136d518` |
| Choice: number, state, cursor, answers | +0x776c, +0x7774, +0x7778, +0x796c | +0x7b30, +0x7b34, +0x7b38, +0x7d74 |

- **The speaker is one byte.** The byte after it is sometimes 4, at the start of a trial for one.
- **A message stays in memory** after its window has closed. It is shown only while it waits, and
  not under a page of the menus. At the main menu the last line still counts as waiting; the flags
  0x80 (after a load) and 0x400 (chosen from the handbook) tell that apart.
- **The second game's question** does not wait while its choice is up, so the choice's state is
  looked at as well.
- **Answers are placed by their text layers** (60 bytes each from `0x8137f2f8`): their place moves
  with the cursor, and in a trial it is another one.
- **The second game has three windows**, chosen by two words at `0x8136d6f8`: the box, text on a
  full picture or on black (rows 51 apart, not 46), and a third that starts further left.
- The second game's students have the numbers of their order in the handbook, 日向 being 0. 41 is
  ？？？, 39 is ウサミ, and 63 is nobody in both games.

## How it was checked

Vita3K inside Furoshiki on Linux, each point against a picture of the screen.

- **First game**: the prologue with all sixteen students, the gym, the first chapter's first room,
  and the trial version with its class trial, in which two debates were solved.
- **Second game**: the prologue to the tour of the first island: the beach, the market and the
  hotel. Its class trials were not reached.
- Over a line, in both games: the window hidden with L, help, the handbook, its system page, the
  log, save, options, leaving to the main menu, and the title. Nothing is left to click, and
  reading goes on after them. Over a choice neither game opens anything.
- **Lookups** (`tools/lookup-check.py`): 182 on the first and last kanji of the rows, in a new game
  and after a load, on every kind of text that is read: the message window with one row and two, the
  second game's lines on black and over a full picture, the choices of both games, and the first
  game's class trial with its three-answer choice, unlit and lit. None failed. Six began in the
  middle of a word or name and had no entry. The trial's two-answer choice was not looked up in.
- **Not seen on the screen**: the second game's third window, whose place is from the drawing
  code, and a word split over two rows, which only a recording checks. Of the second game's
  students, numbers 2 to 6, 8 to 12 and 15 were not met speaking under their own name; their names
  follow the handbook's order, which was right for 0, 1, 7, 13 and 14.

The recordings `PCSG00202.message.rec`, `PCSG00202.choice.rec` and `PCSG00202.second-game.rec`
hold made-up text and the rules above.
