# Reading, popups, and controller controls

[Back to README](../README.md)

## Lookups, character names, and cards

Hover or click a word on desktop (or tap it on Android) to open a dictionary popup with automatic deinflection. Import Yomitan `.zip` dictionaries for definitions, frequency rankings, pitch accents (such as Kanjium), grammar, and per-character kanji entries (such as KANJIDIC). Setup can download JMdict, KANJIDIC, and Jiten for you; no dictionaries are bundled in the app.

Supported games also include character names dictionaries built from [VNDB](https://vndb.org), shown ahead of general dictionaries. Hovering or tapping a character's name opens a card with their portrait, full name, reading, role, and description.

Inside an open popup, you can also look up words that appear inside a definition (recursive lookup) and go back to the previous word. When a word has multiple entries, select the definition you want before adding a card so that entry comes first (on Android, press and hold the definition).

For connecting Anki, mapping card fields, per-game decks, pending cards, and Lookup records, see [Anki cards and Lookup records](anki.md). For offline spoken word recordings, see [Offline word audio](word-audio.md).

## Lookup mode

Lookup mode is for reading with a controller, without a pointer. Tap `Select` in a game to place the cursor on the first new word in the line (or the first word that isn't very common) and open its popup. It works on Windows, Linux, and Steam Deck, and on Android with a controller.

<p align="center"><img src="../home/publish/media/lookup-mode-popup.gif" width="760" alt="Lookup mode in CHAOS;CHILD: the popup for 擦り切らしていた opens its inflections one by one (causative, ongoing state, past), a word inside the definition is looked up, and the selection is then shortened and moved to 切らしていた"></p>

### Move through the text

| Button | Action |
| --- | --- |
| D-pad Left / Right | Previous / next word (hold to repeat). Skips particles and very common words. |
| D-pad Up / Down | Line above / below (swapped in vertical text) |
| `LB` / `RB` | Previous / next new word (not in Anki and not very common) |
| `A` | Close the popup. When no popup is open, advance the dialogue and move the cursor to the new line. |
| `Select` | Leave Lookup mode |

### Change what is selected

If the popup shows a longer or shorter word than you want, adjust the selection one character at a time. The popup updates to match.

| Button | Action |
| --- | --- |
| Right stick Left / Right | Shorten / lengthen the selection at the end |
| Left stick Left / Right | Move the start of the selection one character earlier / later |

For example, 擦り切らしていた looks up 擦り切る. Move the start two characters later to look up 切らす.

### Read the popup

| Button | Action |
| --- | --- |
| Left stick Up / Down | Previous / next entry |
| Right stick Up / Down | Scroll |
| `LT` / `RT` | Previous / next tab (*Words*, *Grammar*, *Kanji*, *Names*) |
| `B` | Open the entry's "more" |
| Hold `B` | Open or close the inflections of a conjugated word |
| `L3` | Play word audio |
| `R3` | Move the cursor into the popup, or back to the game text |
| `X` / `Y` | Add a card with / without line audio |
| `A` | Close what `B` opened last, then the popup |

**Inflections.** Under a conjugated word, the popup lists its forms, such as "past « progressive or perfect « -te « causative". Hold `B` until the ring fills to split the word into its parts, each with a short explanation. `LB` and `RB` step through the parts.

**Inside the popup.** Press `R3` to move the cursor into the popup (an outline appears around it):

- D-pad Up / Down moves between entries. Left / Right moves through an entry's dictionaries and links, or through each kanji on the *Kanji* tab.
- The right stick moves to any word in a definition.
- `B` looks up the selected word or link, and `A` goes back.
- `Start` chooses the selected definition for your card.

Kanji entries need a dictionary with a kanji bank, such as KANJIDIC.

*Buttons are named by their position on an Xbox controller (`A` bottom, `B` right, `X` left, `Y` top). On other controllers, the on-screen prompts match yours.*

### What the game receives

While there is text to read, Lookup mode uses the whole controller, so `Start`, `Select`, the stick clicks, and both sticks don't reach the game. When a game shows a choice, all buttons go to the game until the next line. Moving or clicking the mouse leaves Lookup mode. OCR-read console games work too, but OCR can't tell when a choice is on screen.

### Settings

These are under **Settings › Controls › Lookup mode**:

| Setting | What it does |
| --- | --- |
| **Trigger** | How Lookup mode opens: `Select`, `L3`, `R3`, a combo (`Select + A`, `L3 + R3`, `LB + RB`), or *Always during dialogue*. If you choose `L3` or `R3`, the other stick click moves the cursor into the popup, and no button plays word audio. |
| **Skip words more common than** | How many of the most common words `LB` and `RB` skip (1,000 by default) |
| **D-pad skips words more common than** | How many of the most common words the D-pad skips (250 by default, 0 turns it off). If every word in that direction would be skipped, it still moves one word. |
| **Skip words reviewed at least** | How many Anki reviews a word needs before `LB` and `RB` skip it |
| **Mark** / **Hints** | Show or hide the Lookup mode label and the button hints |

## Controller setup

Plug in or pair an Xbox, PlayStation, Switch, 8BitDo, or Steam Controller. On first use, Furoshiki asks you to press the button marked A so it knows your controller's face-button layout and shows matching prompts everywhere. The same setup flow binds your reading shortcuts (backlog, pause stats, pause game, Quick menu, add card), flags conflicts, and suggests free buttons.

For pointer control on a gamepad, the Steam Controller and Steam Deck trackpads work automatically. On other controllers, bind any button to *Pointer (hold)* under **Settings › Controls › Button mapping** so the analog sticks move the cursor while held (or turn on **Pointer button toggles**).

## Backlog

The backlog stores every line read in the session (with speaker names when available), lets you look up words in past lines, replay line audio, make cards, and toggle whether a line counts toward your reading stats.

- **Search:** Press `/` or `Ctrl+F` on desktop (or tap **Search backlog** on Android) to filter past lines. Scrolling up past the oldest loaded line loads earlier lines automatically.
- **Multi-line cards (desktop):** Tick several lines with `M`, `Shift`+click, or `L2` and press `D` or `R2` to make one Anki card combining all of them. The card has the game's audio when the lines follow each other and fit the maximum clip length.
- **Remove repeats:** Clear duplicate lines from the backlog so repeated prompts don't skew your stats.

Furoshiki also tracks characters read, play time, and reading speed (characters per hour) locally per title.

<p align="center"><img src="../home/publish/media/title-page.png" width="760" alt="428: Shibuya Scramble title page on the desktop showing box art, reading stats, and character names"></p>

## Desktop keyboard shortcuts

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
| `F1` / Right-click | Quick menu (right-click opens the game's own menu in NScripter games, and the Game menu in other PC engine games) |
| `Esc` | Game menu |
| `F2` | Settings |
| `F5` / `F8` | Quick save / Quick load |
