# Reading, popups, and controller controls

[Back to README](../README.md)

## Lookups, character names, and cards

Hover or click a word on desktop (or tap it on Android) to open a dictionary popup with automatic deinflection. Import Yomitan `.zip` dictionaries for definitions, frequency rankings, pitch accents (such as Kanjium), grammar, and per-character kanji entries (such as KANJIDIC). Setup can download JMdict, KANJIDIC, and Jiten for you; no dictionaries are bundled in the app.

Supported games also include character names dictionaries built from [VNDB](https://vndb.org), shown ahead of general dictionaries. Hovering or tapping a character's name opens a card with their full name, reading, and role. Open **Profile** on the card to see the character's voice actor, birthday, age, height, and blood type, when VNDB has them. Select the voice actor to see their other supported games and the characters they play. If two characters in the same game share a voice actor, the card leaves out the actor's name so it won't give away a hidden character.

Furoshiki updates names dictionaries automatically along with the list of game scripts. Updates take effect the next time you start the game. On Android, open **Settings › Game scripts** to check for updates.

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

The backlog keeps every line you've read in a game, with the speaker's name when the script reads it. Open it with `Ctrl+H` on desktop, or from the Game menu. Look up words in earlier lines, hear a line again, make a card, or choose whether a line counts toward your statistics.

- **Search:** Press `/` or `Ctrl+F` on desktop (or tap **Search backlog** on Android). Scroll up past the oldest line to load earlier ones.
- **Clear duplicates:** Removes any line that repeats the line right before it, so it doesn't count twice in your statistics. A line you read again later stays.

These features are on desktop only:

- **Cards from several lines:** Select lines with `M`, `Shift`+click, or `L2`, then press `D` or `R2` to make one card from all of them. The card includes the game's audio when the lines follow each other and fit within the maximum clip length.
- **Starred lines:** Press `S` or `L3` to star or unstar a line. **More › Show starred lines** shows only starred lines.
- **New words:** **More › Show new words** shows only lines from this session that have a word not in Anki, with the word marked. Press `L1` or `R1` (`Page Up` or `Page Down`) to go to the previous or next new word. A word leaves the list when you add a card for it or ignore it with `Select` (`Delete`). It follows the same frequency setting as Lookup mode and needs Anki and at least one dictionary set up.
- **Export:** Export all lines or only starred lines from **More**. Text files are for reading. CSV files open in a spreadsheet with the time, speaker, text, character count, and whether each line is counted or starred. Exports are saved in your Downloads folder.

Open **More** with `O` or `R3`.

### After you quit (desktop)

Select **Backlog** on a game's page to open the same backlog without starting the game. Lookups, cards, and **More** all work. **Show new words** then covers your last session.

Lines from the session you just finished keep their pictures and audio until you start another game or close Furoshiki. Make cards that need them before then. Older lines have text only.

Furoshiki also tracks characters read, play time, and reading speed (characters per hour) locally per title.

<p align="center"><img src="../home/publish/media/title-page.png" width="760" alt="428: Shibuya Scramble title page on the desktop showing box art, reading stats, and character names"></p>

## After a session (desktop)

You can save a session in two ways: as a page to read again, or as audio to listen to again. Both cover the lines read since you started the game.

1. Quit the game. Its page in the library now shows **Save reading log** and **Save audio**.
2. Select one or both. The buttons stay until you start another game or close Furoshiki.
3. When a file is saved, the button changes to **Open reading logs** or **Open audio folder**.

You can also save both while you play, from **More** in the Backlog.

### Reading log

A reading log is a web page with every line from the session in vertical text, read from right to left. It shows who is speaking, a picture where the scene changes, and readings above the words you looked up. A small circle marks each line with recorded sound: click the line to hear it. In a game without voices, that is the music and effects. In games that display text over the whole screen, the pictures include that text too.

<p align="center"><img src="../home/publish/media/reading-log-dark.jpg" width="760" alt="The reading log of Tsukihime with a dark background: vertical text beside a picture of Aoko in the meadow"></p>

- **Look up words:** Saving a log doesn't open it. Select **Open reading logs** to open a list of your logs in your browser. Dictionary extensions such as Yomitan work there only while Furoshiki is running. If you open the file directly, most browsers block extensions.
- **Background:** The first time you save a log, Furoshiki asks whether you want a light or dark background. Change it later under **Settings › Display › Reading log background**. Logs you've already saved keep theirs.
- **Keep or move it:** Each log is one `.html` file with its pictures and sound inside, so you can copy it to another device.

### Condensed audio

Condensed audio is one file with only the voiced lines of the session. Pauses, music between lines, and lines without a voice are left out. Next to it is a text file (`.lrc`) with the same name. Copy both to your phone, and a music player that supports `.lrc` lyrics shows each line as you hear it.

- It requires **Record game audio** in **Settings › Anki**, which is on by default.
- To save it after every session, turn on **Save condensed audio after quitting** in the same section.
- The line on screen when you quit isn't included.

### Where the files are

| | Windows | Linux and Steam Deck |
| --- | --- | --- |
| Reading logs | `%LOCALAPPDATA%\Furoshiki\Reading logs` | `~/.local/share/Furoshiki/Reading logs` |
| Condensed audio | `%LOCALAPPDATA%\Furoshiki\Condensed audio` | `~/.local/share/Furoshiki/Condensed audio` |

Furoshiki never deletes these files. Delete any you no longer need.

### Going over a session

Here is one way to use these together:

1. While you play, press `S` on lines in the Backlog that you want to come back to.
2. After you quit, open **Backlog** on the game's page and use **More › Show new words** to make the cards you skipped. They still get their picture and audio.
3. Save the reading log, then select **Open reading logs** to read through the scenes again in your browser.
4. Save the condensed audio and listen to it on the way to work or while you cook.

## Replay a line (desktop)

*Play line audio* replays the voice for the current line and marks the text as it plays. Press it again to start over. No button is set by default: choose one in **Settings › Controls › Button mapping**. It also requires **Record game audio** in **Settings › Anki**.

## Guides from VN Guide

For visual novels with a complete guide on [VN Guide](https://github.com/kanjieater/VN-Guide), Furoshiki shows the next step over the game, such as which answer to choose or when to save. Open **Guide** in the Game menu, choose a route, and check steps off as you go. **All guide steps** shows the whole route. Furoshiki downloads the guide the first time you open it, and it works offline after that. Games without a guide have no **Guide** row.

## Desktop keyboard shortcuts

You can play without a controller. These keys control the game:

| Key | Button |
| --- | --- |
| Arrow keys | D-pad |
| `Space` | Confirm button (depends on the console) |
| `Z` / `X` / `A` / `S` | Bottom / right / left / top face buttons |
| `Q` / `W` | `L1` / `R1` |
| `1` / `2` | `L2` / `R2` |
| `3` / `4` | `L3` / `R3` |
| `Enter` / `Backspace` | Start / Select |

In the dictionary popup, the mouse wheel moves to the next or previous entry (long entries scroll first). Right-click a word or definition to copy it.

Furoshiki shortcuts:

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
| `Ctrl+Shift+G` | Show or hide the guide step |
| `Ctrl+Shift+N` / `Ctrl+Shift+B` | Check off the guide step / go back a step |
| `F1` / Right-click | Game menu (opens to **Reading**; in NScripter games, right-click opens the game's own menu; in other PC engine games, it opens the Game menu to **Resume**) |
| `Esc` | Game menu |
| `F2` | Settings |
| `F5` / `F8` | Quick save / Quick load |
| `F11` | Full screen |
| `Ctrl+C` | Copy the word or definition |
| `Ctrl+Q` | Quit Furoshiki |
