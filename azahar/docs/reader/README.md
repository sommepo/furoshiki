# 3DS games in Furoshiki

This folder holds Furoshiki's 3DS core (a fork of [Azahar](https://github.com/azahar-emu/azahar)),
the 3DS games' scripts and the tools for both. Furoshiki is the program that plays them, on a
computer and on Android; how to read, look words up and make cards is in Furoshiki's own guide.

A game's text can be read only when the game has a **text profile** (see
[supported games](#supported-games)). Other games run as in Azahar.

- [Text profiles: API and rules](profiles.md)
- [Headless harness for writing profiles](harness.md)
- [How it is built](architecture.md)
- [The CRT filter](crt.md)
- Game notes: [Shin Megami Tensei IV](games/smt4.md), [Professor Layton vs. Phoenix Wright](games/layton-vs-ace-attorney.md)

Text in the game's text boxes is covered: dialogue, narration, prompts and selection lists, on both
screens. Menus and other loose text are not. A game's save that save sync keeps the same on several
devices is its **save data** (`title/<high>/<low>/data` on the console's SD card), named by the
game's program ID; its **extra data** (extdata) is not synced.

## Supported games

Furoshiki installs these scripts (*Game scripts*). A script of your own can be installed there too,
and wins over the published one for its game.

| Game | Title ID | Notes |
| --- | --- | --- |
| 真・女神転生IV (Japan) | 0004000000088A00 | [Dialogue, narration and choices, page by page, tappable in the game's picture](games/smt4.md). Movie subtitles and menu text are not covered. |
| レイトン教授VS逆転裁判 (Japan) | 0004000000078B00 | [Dialogue, narration, subtitles and the puzzles' texts, with speakers and furigana, tappable in the game's picture](games/layton-vs-ace-attorney.md). Court was not reached in the harness. |

A profile is tied to one build of a game and says so when it meets another.

## Limits

- No text without a profile for that game.
- Subtitles that are part of a video cannot be read.
- Audio on cards is the game's mixed output, not an isolated voice.
- Hooks need the CPU's JIT; they do nothing under the interpreter.
