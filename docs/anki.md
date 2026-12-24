# Anki cards and Lookup records

[Back to README](../README.md)

Furoshiki can send vocabulary and sentence cards directly to Anki while you play, complete with the Japanese sentence, definition, screenshot, line audio, and offline word audio.

## Connecting to Anki

### Windows and Linux

1. Install [Anki](https://apps.ankiweb.net/) and add the [AnkiConnect](https://ankiweb.net/shared/info/2055492159) add-on (*Tools › Add-ons › Get Add-ons…*, code `2055492159`), then restart Anki.
2. Keep Anki open, then open **Settings › Anki › Anki setup** in Furoshiki (or choose *Set up Anki* during Setup). If Anki isn't open yet, Anki setup shows the add-on code with a **Copy code** button.
3. Furoshiki connects to `http://127.0.0.1:8765`, picks a mining deck (or your first non-Default deck) and its note type, and maps recognized field names automatically. Review the fields and choose **Save**.

### Steam Deck

Install Anki from **Discover** in Desktop Mode, open it once to sign in and install AnkiConnect (`2055492159`), then close it. In Game Mode, Furoshiki starts Anki in the background when you launch Furoshiki and closes (and syncs) it when you quit. See the [Steam Deck setup guide](steam-deck.md#4-anki--ankiconnect-in-game-mode) for launch options.

### Android

Furoshiki supports two ways to add cards on Android under **Settings › Anki › Anki setup › Add cards to**:

- **AnkiDroid** (on the same device): Install [AnkiDroid](https://github.com/ankidroid/Anki-Android), tap **Connection**, and allow access when prompted.
- **Anki desktop (AnkiConnect)** (over your local network): Enter your computer's AnkiConnect address (for example `http://192.168.1.50:8765`), set `webBindAddress` in AnkiConnect's add-on config on that computer so it accepts LAN connections, and tap **Connection**.

## Field mapping

In **Settings › Anki › Anki setup**, tap **Auto-fill fields** to match standard mining note types automatically, or select any field to insert placeholders:

| Placeholder | What Furoshiki fills in |
| --- | --- |
| `{expression}` | Dictionary form of the word (or the matched text) |
| `{reading}` | Reading in kana |
| `{furigana}` | Word with ruby furigana |
| `{sentence}` | Full line of dialogue |
| `{context}` | Previous lines before the current sentence (set count under *Context lines*) |
| `{glossary}` | Definitions from all enabled dictionaries |
| `{glossary-first}` | First dictionary's definition (or the entry you picked in the popup) |
| `{name-glossary}` | Character profile from the game's VNDB names dictionary |
| `{screenshot}` | In-game screenshot |
| `{audio}` | Recorded line audio from the game |
| `{word-audio}` | Japanese word pronunciation from [offline word audio](word-audio.md) or online sources |
| `{pitch-accent-positions}` | Pitch accent drop numbers |
| `{pitch-categories}` | Pitch accent pattern labels |
| `{frequencies}` / `{frequency-harmonic-rank}` | Frequency badges or combined rank |
| `{source}` | Game title |

You can also target individual dictionaries with their own placeholders (shown under *More markers…*) or group dictionaries into *Monolingual* and *Bilingual* categories under **Settings › Dictionaries**.

When a word has several dictionary entries, you can pick which definition goes first on the card: select the entry in the popup on desktop (or press and hold it on Android) before adding the card. On desktop, you can also open the backlog (`Ctrl+H`), tick several lines with `M`, `Shift`+click, or `L2`, and press `D` or `R2` to make one card combining all of them. The card has the game's audio when the lines follow each other and fit **Maximum clip length**.

## Audio and screenshots on cards

Settings under **Settings › Anki** control card media:

- **Card audio:** Choose *Always*, *Ask each time*, or *Never*.
- **Trim audio to the voice:** Trims leading and trailing silence from recorded line audio.
- **Record game audio:** Keeps a rolling buffer of recent game audio so lines can be attached to cards or replayed from the backlog.
- **Maximum clip length** and **Clip lead-in:** Limit clip duration and start recording slightly before the line appears.
- **Screenshots kept**, **Maximum screenshot width**, **Screenshot format** (JPEG or WebP), and **Crop screenshots to:** Control card screenshots and backlog image cache.

To attach spoken dictionary recordings alongside or instead of game audio, see [Offline word audio](word-audio.md).

## Decks and tags per console or game

By default, every card goes to the deck and tags set in **Settings › Anki › Anki setup**. You can override them for one console or one game:

- **Per console:** Open **Settings › Cores**, choose the console, and open its options (on Android, open the console's settings) to set **Deck** or **Extra tags** under Anki.
- **Per game:** Open a game's page or in-game settings to set a **Deck** (including a one-tap *New deck: …* option nested under your main deck) or **Extra tags** for that title alone.

A game inherits its console's deck if set, and otherwise uses Anki setup's deck.

## Pending cards when Anki isn't open

If Anki isn't running or reachable when you make a card with AnkiConnect (on Windows, Linux, Steam Deck, or Android), Furoshiki saves the card with its screenshot and audio and sends it automatically the next time Anki answers.

Open **Settings › Anki › Anki setup** to see **Pending cards** waiting to be sent. If Anki refuses a card (for example, after a note type changed) or its media file was removed, you can retry it, send it without the missing media, or discard it there.

## Undoing a card

Made a card by mistake? Remove the last card you added:

- **Desktop:** Press `Ctrl+Z` (or choose **Undo last card** from the Quick menu). If the card is still waiting for Anki to open, it's cancelled before it's sent.
- **Android:** Open the **Game menu** and choose **Undo last card**, or bind it to a controller button. This works with AnkiDroid; Android's AnkiConnect mode can't delete notes remotely and will tell you so.

If the lookup popup is still open when you undo a card, the add button returns right away.

## Words already in Anki

Furoshiki checks your Anki collection so you can tell which words you already know:

- Turn on **Settings › Popup › Highlights › Highlight words not in Anki** (on Android, **Settings › Popup › Highlight words not in Anki**) to mark words that aren't in Anki yet.
- In the popup, a word that's already in your deck shows a **View in Anki** button instead of the add button, opening that note in Anki's browser.
- In **Anki setup**, control duplicate handling with **Allow duplicate cards**, **Check duplicates in all decks**, and **Update existing card**.
- In controller Lookup mode, `LB` and `RB` skip words already in Anki that meet your **Lookup review limit** (**Settings › Controls › Lookup mode**).

## Lookup records

Open **Settings › Anki › Lookup records** to see words you've looked up three or more times across your games that still don't have an Anki card. Each row shows how many times you looked the word up. Select a word to jump straight to it with **Show in backlog** (so you can review the sentence and make a card) or choose **Ignore word** to take it off the list. An ignored word is also no longer treated as unknown in Lookup mode.
