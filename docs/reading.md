# Reading, popups, and controller controls

[Back to README](../README.md)

## Lookups, names, and Anki cards

Hover or click a word on the desktop (or tap it on Android) to open a dictionary popup with automatic deinflection. Import your own Yomitan `.zip` dictionaries for definitions, frequency rankings, pitch accents (such as Kanjium), grammar, and per-character kanji entries (such as KANJIDIC); none of those dictionaries are bundled.

Supported games also have character names dictionaries built from [VNDB](https://vndb.org), prioritised ahead of general dictionaries. Hovering a character's name opens a card with their portrait, full name, reading, role, and description.

Your card template (Settings › Anki › Anki setup) controls what Anki receives. Furoshiki fills it in by the names of your note type's fields: a *Word*, *Reading*, *Sentence*, *Meaning*, *Picture*, or *Sentence Audio* field gets the word, its reading, the full sentence, the definition, a screenshot, or the line's recording. Choose *Add to Anki with audio* to include the line recording (optionally trimmed to the voice). [Offline word audio](word-audio.md) from Anki's Local Audio Server add-on can be added too. On Android, card buttons are inside the popup; on the desktop, you can use the popup buttons or these keyboard shortcuts:

| Key | Action |
| --- | --- |
| `Ctrl+D` | Add sentence card |
| `Ctrl+W` | Add card for the word looked up |
| `Ctrl+Z` | Undo last card |
| `Ctrl+H` | Open backlog |
| `Ctrl+G` | Pause game |
| `Ctrl+T` | Pause reading timer |
| `Ctrl+N` | Skip to next choice |
| `F1` / Right-click | Quick menu |
| `Esc` | Game menu |
| `F2` | Settings |

The backlog stores every line read in the session (with speaker names when available), lets you look up words in past lines, toggle whether a line is counted, and create multi-line cards. Furoshiki also tracks characters read, play time, and reading speed (characters per hour) locally per title.

<p align="center"><img src="../home/publish/media/title-page.png" width="760" alt="428: Shibuya Scramble title page on the desktop showing box art, reading stats, and character names"></p>

## Controller setup and reading mode

Plug in or pair an Xbox, PlayStation, Switch, 8BitDo, or Steam Controller. On first use, Furoshiki asks you to press the button marked A so it knows your controller's face-button layout and displays matching prompts everywhere. The same setup flow binds your reading shortcuts (backlog, pause reading timer, pause game, Quick menu, create card), flags conflicts, and suggests free buttons.

For pointer control on a gamepad, the Steam Controller trackpad works automatically; on other controllers, bind any button to *Pointer (hold)* under Settings › Controls › Button mapping so the analog sticks move the cursor while held.

On the desktop (Windows and Linux), you can also read without a pointer at all, in Lookup mode. Tap `Select` in-game to drop a cursor onto the first new word in the current line (or its first word that is not very common) and open its popup:

| Button | Action |
| --- | --- |
| D-pad Left / Right | Previous / next word (hold to repeat). Particles and other very common words are passed over, in Anki or not (Settings › Controls › *D-pad frequency limit*, 250 by default, 0 for off). When every word that way is that common, the D-pad goes to the next word anyway. Both limits compare the rank the popup shows |
| D-pad Up / Down | Line above / below (swapped in vertical text), to its nearest word that is not that common when it has one |
| `LB` / `RB` | Previous / next new word: one that is not in Anki and is not among the most common words (Settings › Controls › *Lookup frequency limit*, 1,000 by default) |
| Right stick Left / Right | Shorten / lengthen word selection by one character |
| Right stick Up / Down | Scroll popup |
| `LT` / `RT` | Previous / next popup tab (*Words*, *Grammar*, *Kanji*, *Names*) |
| `A` | Advance dialogue (sends console confirm; cursor moves to the new line) |
| `X` | Add card with line audio |
| `Y` | Add card without audio |
| `B` | Open or close an entry's "more" |
| `R3` | Focus popup to pick another entry, tab, or kanji (`R3` returns to the text) |
| `Select` | Exit Lookup mode |

*Button labels above use Xbox layout by position (`A` bottom, `B` right, `X` left, `Y` top); on PlayStation or Nintendo pads, on-screen prompts match your controller.*

When you switch to the *Kanji* tab with `RT` and focus the popup with `R3`, D-pad Left and Right step through each kanji in the selected word. Per-character kanji entries require an imported dictionary with a kanji bank (such as KANJIDIC).

`Start` and the left stick always stay mapped to the game. When a game presents a choice, all buttons pass through to the game until the next dialogue line. Moving or clicking the mouse exits Lookup mode immediately. This works in scripted console games as well as OCR-read console games (though OCR cannot auto-detect choices).

Customize the activation trigger in Settings › Controls › *Lookup mode with* (`Select`, `L3`, `R3`, chorded combos like `Select + A` / `L3 + R3` / `LB + RB`, or *Always during dialogue*). You can also toggle the on-screen *Lookup mode mark* and *Lookup mode hints* there.
