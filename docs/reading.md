# Reading, popups, and controller controls

[Back to README](../README.md)

## Lookups, character names, and cards

Hover or click a word on desktop (or tap it on Android) to open a dictionary popup with automatic deinflection. Import Yomitan `.zip` dictionaries for definitions, frequency rankings, pitch accents (such as Kanjium), grammar, and per-character kanji entries (such as KANJIDIC). Setup can download Jitendex and KANJIDIC for you; no dictionaries are bundled in the app.

Supported games also include character names dictionaries built from [VNDB](https://vndb.org), shown ahead of general dictionaries. Hovering or tapping a character's name opens a card with their portrait, full name, reading, role, and description.

Inside an open popup, you can also look up words that appear inside a definition (recursive lookup) and go back to the previous word. When a word has multiple entries, select the definition you want before adding a card so that entry comes first (on Android, press and hold the definition).

For connecting Anki, mapping card fields, per-game decks, pending cards, and Lookup records, see [Anki cards and Lookup records](anki.md). For offline spoken word recordings, see [Offline word audio](word-audio.md).

### Desktop keyboard shortcuts

| Key | Action |
| --- | --- |
| `Ctrl+D` | Add sentence card |
| `Ctrl+W` | Add word card |
| `Ctrl+P` | Play word audio |
| `Ctrl+Z` | Undo last card |
| `Ctrl+H` | Open backlog |
| `Ctrl+G` | Pause game |
| `Ctrl+T` | Pause stats |
| `Ctrl+N` | Skip to next choice |
| `Ctrl+Shift+R` | Read on-request OCR boxes |
| `F1` / Right-click | Quick menu |
| `Esc` | Game menu |
| `F2` | Settings |
| `F5` / `F8` | Quick save / Quick load |

### Backlog

The backlog stores every line read in the session (with speaker names when available), lets you look up words in past lines, replay line audio, make cards, and toggle whether a line counts toward your reading stats.

- **Search:** Press `/` or `Ctrl+F` on desktop (or tap **Search backlog** on Android) to filter past lines. Scrolling up past the oldest loaded line loads earlier lines automatically.
- **Multi-line cards (desktop):** Tick several lines with `M`, `Shift`+click, or `L2` and press `D` or `R2` to make one Anki card combining all of them. The card has the game's audio when the lines follow each other and fit the maximum clip length.
- **Remove repeats:** Clear duplicate lines from the backlog so repeated prompts don't skew your stats.

Furoshiki also tracks characters read, play time, and reading speed (characters per hour) locally per title.

<p align="center"><img src="../home/publish/media/title-page.png" width="760" alt="428: Shibuya Scramble title page on the desktop showing box art, reading stats, and character names"></p>

## Controller setup and Lookup mode

Plug in or pair an Xbox, PlayStation, Switch, 8BitDo, or Steam Controller. On first use, Furoshiki asks you to press the button marked A so it knows your controller's face-button layout and shows matching prompts everywhere. The same setup flow binds your reading shortcuts (backlog, pause stats, pause game, Quick menu, add card), flags conflicts, and suggests free buttons.

For pointer control on a gamepad, the Steam Controller and Steam Deck trackpads work automatically. On other controllers, bind any button to *Pointer (hold)* under **Settings › Controls › Button mapping** so the analog sticks move the cursor while held (or turn on **Pointer button toggles**).

On Windows and Linux (and with a controller on Android), you can also read without a pointer in **Lookup mode**. Tap `Select` in-game to drop a cursor onto the first new word in the current line (or its first word that isn't very common) and open its popup:

| Button | Action |
| --- | --- |
| D-pad Left / Right | Previous / next word (hold to repeat). Particles and very common words are skipped (**Settings › Controls › Lookup mode › D-pad frequency limit**, 250 by default, 0 for off). When every word in that direction is that common, D-pad moves to the next word anyway. |
| D-pad Up / Down | Line above / below (swapped in vertical text), to its nearest word above the D-pad limit when it has one |
| `LB` / `RB` | Previous / next new word: not in Anki (or below your **Lookup review limit**) and not among the most common words (**Settings › Controls › Lookup mode › Lookup frequency limit**, 1,000 by default) |
| Right stick Left / Right | Shorten / lengthen word selection by one character |
| Right stick Up / Down | Scroll popup |
| `LT` / `RT` | Previous / next popup tab (*Words*, *Grammar*, *Kanji*, *Names*) |
| `A` | Advance dialogue (sends console confirm; cursor moves to the new line) |
| `X` | Add card with line audio |
| `Y` | Add card without audio |
| `B` | Open or close an entry's "more" |
| `R3` | Focus popup to pick another entry, look up a word inside a definition, switch tabs, or step through kanji (`R3` returns to the game text) |
| `Select` | Exit Lookup mode |

*Button labels above use Xbox layout by position (`A` bottom, `B` right, `X` left, `Y` top); on PlayStation or Nintendo pads, on-screen prompts match your controller.*

When you switch to the *Kanji* tab with `RT` and focus the popup with `R3`, D-pad Left and Right step through each kanji in the selected word. Per-character kanji entries need an imported dictionary with a kanji bank (such as KANJIDIC).

`Start` and the left stick always stay mapped to the game. When a game shows a choice, all buttons pass through to the game until the next dialogue line. Moving or clicking the mouse exits Lookup mode right away. This works in scripted console games as well as OCR-read console games (though OCR can't auto-detect choices).

Customize the activation trigger in **Settings › Controls › Lookup mode › Lookup mode trigger** (`Select`, `L3`, `R3`, combos like `Select + A`, `L3 + R3`, or `LB + RB`, or *Always during dialogue*). You can also toggle **Lookup mode mark** and **Lookup mode hints** there.
