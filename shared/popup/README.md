# The dictionary popup's page

The popup as a web page, the same on every platform: a page (`popup.html`), its layout and the
console's own theme (`base.css`), the script that draws it (`popup.js`) and the other themes
(`themes/*.css`). Since 2026-10-24.

**The looks** (`reader_popup_theme`): `console` (base.css in the console's own colours), `furoshiki`,
`yomitan-dark`, `paper`, `paper-dark`, and since 2026-11-09 `solarized-dark`,
`solarized-light`, `glass` (see-through, two thirds solid by itself), `dense` (everything run on
in lines), `kuro` (a black sheet at 85 %, a block per dictionary),
`shoin` (a ruled serif page, senses numbered in the margin), `ookii` (large type) and `kumihan`
(組版: type and hairlines only, one accent), and `kon` (cream on indigo: a white headword in Gothic
with its furigana at 64%, unknown words lightly tinted, white accent and top edge, 24 px card
buttons, and 12.5 px frequency tags).
`furoshiki` is shown as Yuka. `kon-neo`, `inaba`, `obsidian`, `bunko`,
`notebook` and `ki` went on 2026-12-20; a setting, a design or a style file that names one gets the
closest look (`ReaderSettings::CurrentPopupTheme`, `ReaderSettings.currentPopupTheme`): a look
that goes is added there.
**Which look by default** (since 2026-11-17): `auto`, the look of the app's home theme: Kon →
`kon`, Solarized → `solarized-dark`, Paper → `paper`, Mono → `kumihan`; the console's colours in
an app without one. A look the user chose wins. Android keeps the home page's theme as
`reader_shelf_theme` (HomeActivity reads it from the page as it leaves the front);
Furoshiki on a computer from its shelf theme (`ReaderSettings::SetPopupThemeDefault`). The looks added on 2026-11-09 are set, not decorated (a refined,
typographic look): hierarchy by size, weight and tracked small capitals,
hairlines where a box would be, and **every colour a variable** (`--ground`, `--text`, `--dim`,
`--accent`, `--rule`), so the user's own CSS re-colours a whole look in one `:root { … }`. A look
is one CSS file; **a new one is its file here and its name in the lists**: `ReaderSettings::
PopupThemes` (shared/reader/desktop/settings.cpp), `ReaderSettings.POPUP_THEMES` (Kotlin), the two
string arrays in `shared/android/res/values/strings_reader.xml`, and the settings dialog's list in
`shared/reader/qt/reader_dialogs.cpp`. A look sets its ground and corners as the variables
`--ground` and `--radius`, never as `.popup { background; border-radius }`: the sliders below
work through them. `tools/popup.py preview DIR ['{"opacity":70}']` writes each look as a page of
its own over a stand-in scene (a name's card, a word of two dictionaries, an inflected one), for
a headless browser's pictures.

| Where | Drawn by | How the files get there |
| --- | --- | --- |
| Furoshiki on Linux | Qt WebEngine (`shared/reader/qt/popup_web_engine.cpp`), where the Qt it is built with has it: `READER_HOME_WEB=1 tools/build-desktop.sh` builds with the official Qt in `~/.local/share/furoshiki-qt` (the toolchain's usual Qt has no WebEngine) | `tools/popup.py inc` makes `shared/reader/qt/popup_page.inc` (the page with its CSS and script put in, and the themes) |
| Furoshiki on Windows | the system's WebView2 (`popup_web_view2.cpp`), through `WebView2Loader.dll` beside the program (Microsoft's WebView2 SDK, fetched by CMake) | the same `popup_page.inc` |
| The Android apps | a WebView (`ui/PopupPage.kt`) | `shared/android/reader.gradle` copies this folder into each app's assets (`reader/popup/`) |
| A fork's own desktop app, or no engine (no WebView2 runtime, the JVM tests) | the popup draws itself as before (`LookupPopup`, `LookupPopupView`): the "classic" look | — |

After any change here: `tools/popup.py inc` (and `tools/popup.py check` says whether it was).

## What the app hands over

`Reader.show(model)`, the model made by `ReaderApp::PopupModel` (desktop) and `PopupModel.kt`
(Android), every string put into the page as text, never as markup:

```json
{ "corner": "top_right", "duplicates": false, "markUnknown": true, "scale": 100,
  "look": { "opacity": 85, "radius": -1, "compact": 2, "hideTags": false, "portrait": "small" },
  "console": "station-reader", "game": "SLPS-01794",
  "labels": { "add": "Add to Anki", "book": "Already in Anki: show the note", "forms": "forms",
              "dictionaries": "Open the dictionaries" },
  "styles": { "Jitendex.org [2026-10-03]": "span[data-sc-class=\"tag\"] { … }" },
  "entries": [ { "expression": "客", "reading": "きゃく", "furigana": [["客", "きゃく"]], "reasons": [], "parts": [], "pitches": ["[0]"],
                 "pitchAccents": [ { "dictionary": "Kanjium", "reading": "きゃく", "positions": [0] } ],
                 "frequencies": [ { "dictionary": "JPDB", "value": "1234" } ],
                 "history": "Looked up 2 times", "unknown": true, "state": "add",
                 "senses": [ { "heading": "JMdict", "dictionary": "JMdict", "number": 1,
                               "tags": ["n"], "glosses": ["guest", "visitor"], "notes": "",
                               "content": ["guest", "visitor"], "media": { } } ],
                 "forms": ["客"] } ],
  "message": { "text": "No entry for …", "dictionaries": false } }
```

`parts` is an inflected word's text cut into pieces, in reading order: `[{"text": "食べ", "names": []},
{"text": "なかっ", "names": ["negative"]}, {"text": "た", "names": ["past"]}]`. With it `.reasons` is a
button that opens `.breakdown` (`.parts` of `.part`, the one in hand `.on`, and `.part-says`), whose
words are in `inflections.js`. `Reader.part(±1)` goes between the pieces, and the page posts
`{"type": "parts", "before", "after"}` when there is one that way.

`earlier` makes the `history` line a button (`.lookups.opens`) that opens the player's own earlier
lines with the word. `{"opens": true}` says that the app can show the backlog at a line. Without the
field the line is plain text, as on Android today.

- Opened, the page posts `{"type": "earlier", "index", "on": true}`, and `"on": false` when it is
  closed. The app answers with `Reader.earlier(index, lines, done)`, as often as it finds some.
- A line is `{"id": "1234", "who", "where", "when", "before", "word", "after", "play"}`: its number in
  the backlog as text, the speaker, the game, the time, the words in three parts, and whether its
  voice is kept.
- The page posts `{"type": "line", "id", "play": true}` to play one and `{"type": "line", "id"}` to
  open the backlog there. `Reader.linePlaying(id)` says which one is playing (`"-1"`: none).
- With a controller, east opens the list after everything else of the entry, left and right go to its
  lines, east opens the backlog, L3 plays the line and south closes the list.

Android still needs: `earlier` in the model, these messages in `LookupPopupView.kt`, the query
(`ReaderDatabase::LinesWithAny`), a way from Kotlin to `reader/lookup/earlier_lines.h`, and a backlog
that opens at a line.

## Dictionary layout, styles, and pictures (2026-11-22)

To draw each dictionary's own CSS as Yomitan does, without forcing a compact layout:

- **Every sense has `content`**, its full glossary (Yomitan strings, `{"type":"text"}`,
  structured content, and `{"type":"image"}`), and the page lays it out as the dictionary defined,
  element by element from the allowed tag list (`.sc` > `.sc-definition` > `.sc-<tag>` with
  `gloss-sc-<tag>`, `data` as `data-sc-*`, Yomitan's style properties, never `url(...)`).
  `glosses` and `notes` remain as the flattened fallback.
- **`look.glossary`**: `"full"` (the default: dictionary layout, matching Yomitan) or `"compact"`
  (`.popup[data-glossary="compact"]`: a word's gloss lists run on one line, omitting examples,
  cross-references, and etymology notes, as in Yomitan's compact glossaries). Grammar and character
  dictionaries keep their full layout in both modes. Plain definitions with right-to-left lines
  stay on separate lines even in compact mode (`.sc-definition.bidi`).
- **A dictionary's `styles.css`** is stored with it (`dictionaries.styles` in SQLite v3, or
  `info.json` in the dictionary engine) and passed in `model.styles` (title to stylesheet). The page
  scopes each rule under its own dictionary's senses (`.sense[data-dictionary="…"] .sc …`),
  flattening nested rules so older WebViews such as Chromium 109 support them; `@import`,
  `@font-face`, and declarations with `url()` are dropped. Yomitan variables that some stylesheets
  read (`--text-color`, `--fg`, `--font-size-no-units`) map to the popup's colours.
- **Pictures** from the dictionary's zip are stored with it and passed in `media` (path to a
  `data:image/…;base64,` URI, the only source a picture may use). An `img` renders at its requested
  size (`width`, `height`, `preferredWidth`, `sizeUnits` px or em, `verticalAlign`, `border`,
  `pixelated`), constrained to the popup's width (`.gloss-image-container`); a monochrome image
  (such as a rare character glyph) renders in the text colour as a mask (`.gloss-image-mask`). If
  a picture is missing, its `alt` or `title` is shown.
- **Direction**: an element whose `lang` is Arabic, Hebrew, Persian, Urdu, or similar gets
  `dir="rtl"`; every block, every line of a plain definition (`.sc-line`), and every flattened
  gloss uses `dir="auto"` with `unicode-bidi: plaintext`, so mixed right-to-left and Japanese lines
  each render in their own direction.
- **Furigana** (`furigana`: `[["食", "た"], ["べる", ""]]`): the reading over the kanji alone,
  which the host splits as it does for the cards. Without the field the whole reading stands over
  the whole word.
- **Pitch accent** (`pitchAccents`, per reading; `pitches` remains as text): `look.pitch` is
  `"over"` (the default: a line over the kana of a kana word, `.pitch-text.over`; a word with
  kanji has all its positions in one row beside the word, each as the whole reading with its line,
  `.pitch-accent.over`, and the plain reading beside the word is left out), `"graph"` (a dot per mora, particle as a triangle, last high
  mora open: `.pitch-accent` > `svg.pitch-graph`), `"text"` (reading with drop marker:
  `.pitch-text` > `.mora.high`, `.end`, whose `::after` is the short hook where the pitch falls
  (0.4em, since 2026-12-04; a tester found a line as tall as the kana too long); with it and with `"all"` the readings written with their
  pitch stand in place of the plain reading beside the word, which is not said twice), `"number"` (`[0]`), `"all"` (graph, reading with drop,
  and number, with ꜜ at the drop), or `"off"`. Duplicate positions are merged, listing the
  dictionaries that report each one in its tooltip. Yomitan's high/low strings (`"LHHL"`) are
  converted to numeric positions.
- **Frequencies**: the first four are shown and the others behind a `+N` tag
  (`.more-frequencies`) that shows them all for that word; `look.frequencies` sets how many
  (0: all).
- **`look.width`**: the widest the popup may be, in px at 100 % (280 to 1000; dp on Android, 240
  to 900); 0, the default: 480 px on a computer, 400 dp on Android (the classic popup keeps 420 and
  340). The app sizes its window by it; the page does not read it.

## Copying, addresses and dictionaries' colours

- A host that can do it sets `copy: true` and `links: true` in the model. A right click or a held finger on the word or a
  definition shows a Copy key there (a held finger then no longer chooses the definition for the card), and `Reader.copy()` copies the definition the cursor is on, else the word, for a key or
  a controller's button. The page posts `{type: "copy", text}` and `{type: "open", address}` (an http or https address of a
  dictionary; other links look their word up as before).
- Text that a dictionary colours itself is made lighter or darker until it has a contrast of 4.5 to 1 on the style's ground,
  worked out over the scene that suits a see-through popup least (`readable`). Each colour is worked out once for a style and
  an opacity. Text on a filled box of the dictionary's own keeps its colour. A style whose `--ground` is no plain colour
  is left as it is.

## Folded dictionaries, one rank, meanings kept back (2026-12-05)

For people with many dictionaries (a tester: scrolling through them on a phone held sideways is
hard), made to need no setting up. All three are the page's; the apps only pass the settings.

- **`look.fold`**: how many of a word's dictionaries start expanded. `-1` (default): up to three
  dictionaries all stay expanded; with four or more, the first two stay expanded and the rest
  collapse to one line showing the dictionary name and the start of its first meaning
  (`.dictionary-name.folded` > `.fold-preview`). `0`: all expanded. `1` to `9`: that many
  expanded. **`look.folds`** (`{title: "open" | "folded"}`, stored in `reader_dictionary_folds`,
  set on each app's Dictionaries page under "Collapsible dictionary" / "Collapsible dictionaries…")
  forces one dictionary to always expand or always collapse. A word never shows with every
  dictionary collapsed: the first one with a match expands. Tapping a collapsed name expands it,
  tapping an expanded name collapses it, and manual toggles last until the page reloads.
  Pressing the controller's south button collapses a manually expanded dictionary for the current
  word only; the next word shows it expanded again.
  A collapsed dictionary's senses are not built until expanded. Expanding uses the same growth
  animation and controller button as "more" (`Reader.toggleMore`, marked on the first collapsed
  dictionary). With a controller (since 2026-12-05), D-pad left and right move
  through the chosen word outside the Kanji tab (`Reader.kanjiStep` falls back to
  `stepDictionary`), in reading order: its dictionaries, where it has several, and the links to
  other words in them (`isStop`: not web addresses, nor links cut off behind "more").
  `.dictionary-name.pad-at` tints the selected header with the east button mark, and east expands
  or collapses that dictionary. A link has the word marker with the east mark on it (`markLink`),
  and east looks it up; going back from that word marks the same link again (`goLinkBack`). Up and
  down still move between words. On Android without a controller, each dictionary header is at least 40px tall for touch.
- **`look.frequency`**: `"auto"` (default) combines two or more ranked lists into a single
  `Rank N` tag using the harmonic mean of their ranks (each frequency's `rank`, supplied by the
  apps for non-occurrence frequency lists). Tapping the tag expands every list beside it.
  `"lists"` shows every list at once, as before. Words ranked by only one list show as before
  either way. `labels.rank` supplies the "Rank" label.
- **`look.recall`**: `"off"` (default), `"anki"`, or `"seen"`. A word in Anki
  (`state === "inDeck"`, applied both on initial draw and when Anki status arrives asynchronously
  via `Reader.setBox` or `Reader.setStates`), or with `"seen"` any word looked up before
  (`history`), hides its definitions behind a "Show meaning" link (`labels.recall`,
  `.entry.recall`, `.recall-more`) so the reader can test recall first. It opens like "more".

## Speed with many dictionaries (2026-11-23)

With 38 large dictionaries a hover's model was about 1.3 MB and took some 40 ms to make on the
desktop and 56 ms for the page to draw. Now (`docs/dictionary-engine.md`, phase 5):

- **The desktop sends text.** `PopupModel::EntryText` writes an entry's JSON with each glossary
  as it is stored (checked to be JSON, never parsed into objects and written out again) and keeps
  it by headword; `ReaderController::ReadWalk` makes it for each word of a new line before
  anyone hovers. `Entry` (objects) is still there for everything else and for the tests.
- **Pictures once.** A sense's `media` names a picture `"pic:KEY"`; the model's `pictures`
  (`KEY` → data address) carries only those the page was not given since it loaded, and the page
  keeps them (`forgetPictures: true` clears what it keeps). A data address in `media` is still
  taken as it is.
- **Stylesheets when they change.** `styles` comes only when the dictionaries' stylesheets are
  not what the page has; the page scopes each once and keeps it.
- **The first entry first.** `draw` builds the first entry (and its first four laid-out senses)
  at once; the rest are filled in a few milliseconds at a time after (`.entry.filling`,
  `.sc-later` until then). A new model drops what is left of the old one's.
- **Android does the same** (`PopupModel.entryText`, `LookupPopupView`), and builds its native
  entries behind a page without their definitions.
- The size message no longer carries the popup's text (nothing read it; the desktop's control
  channel has `LookupPopup::PlainText`).

Measured (a desktop computer, headless Chromium, 40 real hovers with 38 dictionaries): the
page's `Reader.show` 56 → 7.8 ms at the median, 171 → 18 ms at the 90th percentile; the host's
side of a hover 41 → 3 ms with the dictionary engine, 5 ms with SQLite.

## Tabs by kind (since 2026-11-17)

The results are grouped
into **WORDS, GRAMMAR, KANJI, NAMES**, a tab each with its count, only the kinds that have
results, and no tab row for one kind. The popup opens on the best match's kind (the first
entry's first sense). Each sense says its dictionary's `kind` (`"word"`, `"grammar"`, `"kanji"`;
a sense with `"name": true` is a name); an entry is in every tab it has senses of, with those
senses only (its card buttons in each). The rule for a dictionary's kind, the same on both
platforms (`DictionaryKinds.kt`, `PopupModel::KindOf`): the kind the user gave it (Android's
dictionaries page: a tap on its name; Furoshiki's Dictionaries page: *Type…* among a row's
actions, and the page's TYPE column says the same kind since 2026-12-04;
`reader_dictionary_kinds`, a JSON object title → kind);
the running game's names dictionary: names; its title: `grammar|文法|文型|語法|DOJG|Bunpro` →
grammar, `JMnedict|人名` → names, `kanji|漢字|字典` → kanji for an entry of one character (a
compound there is a word); else words.

- **A grammar or a character dictionary keeps its own layout** in either layout (above, "A
  dictionary's own layout"): formation boxes, example sentences and tables as the dictionary set
  them, a plain string's lines as its lines. The count before "more" (`look.compact`) is for
  words only.
- **"more" stands only where it saves room.** With compact glossaries a sense is cut after 6em, but
  one that is up to 3.2em longer stays whole (`clampSenses`, `.nearly`), because "more" takes a
  line itself. One short sense past the count of `look.compact` is shown too.
- **A character** is laid out as a character dictionary: the glyph large, then rows (meaning,
  on, kun, strokes · grade · JLPT, parts). From a kanji bank (supported by the dictionary engine
  in `shared/dict/` on both desktop and Android; the legacy SQLite backend skips kanji banks) the
  entry has `"kanji"`: `{character, meanings, onyomi, kunyomi, stats: {strokes, grade, jlpt, freq},
  parts}` and no card buttons. A term dictionary of characters (kind kanji) is shown as the glyph
  with its own layout beside it.
- **The card buttons** are two since then: `add` (the card without the line's audio) and
  `addAudio` (with it), both saying `{"type": "add", "index", "audio": false|true}`; the book as
  before. `labels.addAudio` is the second's label.
- **A controller's buttons**, marked like the legend on a key cap and only while a controller
  is the input (`Reader.setPad(true)`, or `"pad": true` in the model; Android's `PopupKeys`
  knows: a controller's button or stick last, not a finger): a small **L** and **R** at the ends
  of the tab row, **△** (north) on the card without audio and **□** (west) on the one with it, and
  **○** (east) after a "more" (2026-11-27: the plus with the audio is always the left one, the one
  without the right one, whatever the corner, as their buttons stand on a controller), in the look's
  dim colour (`.popup.pad .key-mark`). Never on touch or a mouse.
- `Reader.tab(±1)` goes to the next tab or the one before, round the row (Android: R1 and L1,
  `PopupKeys`); a tab is also clicked. The page says `{"type": "tab", "kind"}`. `Reader.kinds(entries)`
  gives `{tabs: [{kind, count}], first}` (for tests).
- **The marks' letters** are the app's where it says them: `"keys": {"add", "addAudio", "more",
  "left", "right"}` in the model or `Reader.setPad(true, keys)` (else △, □, ○, L, R). Furoshiki on a
  computer says the controller's own: **Y**, **X** and **B** on the Steam Controller and an Xbox-style
  pad (Y north, X west, B east), △ □ ○ L1 R1 on a PlayStation pad, X, Y and A on a Switch Pro
  Controller. `Reader.toggleMore()` opens or closes the chosen entry's "more" (east).
  On an entry that only leads to another word (`⟶層が厚い`), the same button looks that word up, and
  its mark stands after the link (`.lead-key`). The arrow is drawn (`.sc-arrow`), because fonts put
  U+27F6 at different heights.
  `Reader.morePress()` and `Reader.moreRelease()` are the same button held: a tap is `toggleMore`, a
  hold opens an inflected word's parts. `"partLeft"` and `"partRight"` name the buttons between them.
- **In the popup or on the text.** `Reader.setInside(on)`, and `inside` in the model, outline the
  popup (`.popup.pad.inside`) while a controller in Lookup mode is in it (R3) and not on the
  game's text.
- **The mouse pointer.** `Reader.setPointerHidden(on)`, and `pointerHidden` in the model, hide it over
  the popup after a controller's button, until the mouse moves.
- **An entry chosen by the d-pad** (2026-11-19, Furoshiki on a computer; `"choose": true` in the
  model): the first entry of the tab is chosen as it is drawn, `Reader.entry(±1)` goes to the next
  or the one before and brings it into view (past the last, down scrolls on), and
  `Reader.addChosen(audio)` presses that entry's own card button (nothing where it has none: a
  word in Anki without duplicates). With a controller the chosen entry has a hairline of the accent
  down its side (`.popup.pad.choosing .entry.chosen::before`) and only its buttons are marked.
  Android does not set `choose`: its d-pad scrolls and its marks are on every entry, as before.

An entry from the running game's names dictionary (a dictionary whose `furoshikiScope` has
the game: `docs/titles.md`) has `"name": true`, and so has each of its senses; the page tags it
名前 (`labels.name` may say it otherwise), and its senses do not say 名前 again.

**A name's card** (2026-11-09): a name's entry says who the character is, with a portrait where
there is one, where it used to run a catchphrase on after the reading. Such an
entry also has `"card"`, read from its dictionary's one glossary item (`Names::CardOf`,
`NamesDictionaries.cardOf`; `tools/titles.py card_gloss` writes it):

```json
"card": { "id": "c53392", "kind": "person", "name": "真宮寺 是清", "reading": "しんぐうじ これきよ",
          "romaji": "Shinguuji Korekiyo", "role": "Main character", "also": ["超高校級の「民俗学者」"],
          "about": "In order to study folklore, …", "image": "data:image/jpeg;base64,…" }
```

The page draws it in place of the name's own senses (which hold the same as plain lines, for the
classic popup and for cards): the picture at the left, the full name under its reading part by
part, the romaji and what part it has, its other names, a sentence about it. `voice` (the actor),
`birthday`, `age`, `height` and `blood` go under it in a closed *Profile* (a `<details>`). `games` (the actor's other
games: a line for each, its title, a tab, their characters there, a tab and the names in romaji) makes the actor's line a `<details>` of its own. `image` is the
picture from the dictionary's zip (`img/<id>.jpg`, the dev line's dictionaries only) as a data
address, read once and kept (`Names::Picture`, `NamesDictionaries.picture`: the zip is the one
`Ensure`/`ensure` was last asked about); without one the card has no picture. Other dictionaries'
senses of the same word follow the card as ever. `look.cards: false` keeps the card out (for an
app that says who a name is in a place of its own).

**The look's own settings** (`"look"`, 2026-11-09), each a reader setting on both platforms and,
in Furoshiki, a layered one (`popup.opacity`…) with the rest of the popup's:

| `look` | Setting | What |
| --- | --- | --- |
| `opacity` | `reader_popup_opacity` | how solid the ground is, 20 to 100 %; 0: as the look has it. The page sets `--opacity`; `.popup`'s background is `--ground` mixed with transparent by it. The popup's window is see-through on all three engines (WebView2's default background, Qt WebEngine's page and the Android WebView are transparent), so the game shows through. |
| `radius` | `reader_popup_radius` | the corners, 0 to 28 px; -1: the look's (`--radius`) |
| `compact` | `reader_popup_compact` | how many senses of a word before a "+N more" line (a tap shows the rest; `labels.more`); 0: all |
| `hideTags` | `reader_popup_hide_tags` | the senses' part-of-speech tags left out (`.popup.no-tags`) |
| `portrait` | `reader_popup_portrait` | a name's picture: `small`, `large` or `off` (`.popup[data-portrait]`) |
| `glossary` | `reader_popup_glossary` | `full` (as the dictionary sets it) or `compact` (`.popup[data-glossary]`) |
| `pitch` | `reader_popup_pitch` | `over` (the default), `graph`, `text`, `number`, `all` or `off` |
| `width` | `reader_popup_width` | the widest the popup may be (the app's, not the page's); 0: the default |
| `accent` | — | `#rrggbb` for `--accent`; no setting yet, a style file may carry it |

**No blur behind the popup**: a page can only blur what is in the page, and the game is another
window (or surface) under it, so a slider for it would do nothing. The programs paint the game's
blur under the page themselves (Furoshiki on Linux, Windows' compositor). Since 2026-11-30 the
page's own `backdrop-filter` (`.popup.translucent`, `glass`) is off unless `html.blur-behind` is
set: drawn without the GPU it slowed every moving frame (the Steam Deck: a tab's change at 15 to
30 frames a second, 60 without it).

`Reader.ask(index)` puts the question about a card's audio in the place of that entry's buttons
(listen, with the audio, without; the page answers `listen`, `keep` or `drop`),
`Reader.askPlaying(bool)` turns listen into stop, `Reader.askDone()` gives the buttons back.
Then `Reader.setBox(index, state)` (`add`, `working`, `inDeck`, `checking`, `away`),
`Reader.setUnknown(index, bool)`, `Reader.setStyle(id, css)` for the `console`, `theme` and
`user` stylesheets, `Reader.scrollTo(y)`.

## The definition first (2026-11-20)

The tabs, the lookup history and the dictionary's name must never push the meaning to the
popup's bottom edge. So:

- **The order of an entry**: headline, the name's card, the senses, the other forms, then how often
  it was looked up (`.lookups`, one line, cut with an ellipsis) and the card buttons. A
  dictionary's name (`.dictionary-name` > `.dictionary-label`, with a rule running on) is left out
  where every sense shown is that dictionary's, and is shown without the date its title ends in.
- **`size` also says `fit` and `need`**: `fit` is the height that shows the entry in hand whole
  (the one the d-pad is on, else the first; with the tab row above the first), `need` the least
  that still shows the first two lines of its definition. The apps size the popup to `fit` up to
  70 % of the picture when *Fit height to entry* is on (`reader_popup_fit`, on by default;
  `ReaderSettings::PopupFitEntry`, `ReaderSettings.popupFitEntry`), so it changes size as the
  d-pad goes to another entry; with it off, to the content up to the height set, and in either
  case never under `need`.
- **A click of the mouse wheel** goes to the entry after or before, as the stick does, so the height
  follows it (`turned`). An entry taller than the popup scrolls inside first and stops at its end. A
  trackpad's small steps scroll freely and settle on an entry (`settled`). Desktop only.
  `node tools/test_popup_wheel.mjs` tries it in a real browser.
- **The card buttons** are one size. The second is the same plus with a small speaker in its
  upper corner (`.card .with-audio`): a speaker alone read as "play the audio".
- **What is pressed answers**: `.card.pressing` (it gives, a ring goes out), `.card.making` (the
  one pressed turns while its card is made), `.card.landing` (the book lands in its place), and
  `.entry.arriving` for the d-pad's step, which also glides the scroll (about a tenth of a
  second). None of it with reduced motion: the system's
  (`prefers-reduced-motion`) or the program's own setting, which the model says as `still: true`;
  the script then puts the class `still` on the page, and the styles go by it.
- **Android's d-pad** goes from entry to entry too (`model.choose` with `pad`, `Reader.entry`).
- **On a computer** a controller is the input from its first press or push of a stick
  (`MainWindow::PollPads`), so a popup comes up with its buttons marked.

## What the page says back

A JSON message by the engine's way (`chrome.webview.postMessage`, Android's `readerAndroid.post`,
or the console line `reader:{...}` that Qt WebEngine reads): `ready` once; `size` after every
drawing (`height` of the content in CSS pixels, `scrolled`, `boxes` with each card button's
`index`, `kind` and place, `text`); `add`, `book` (with `index`) and `dictionaries` for a press.
The app waits for the first `size` before it shows the popup, so it comes up at its height.

## Settings, the user's CSS, and a style as one file

The look (`reader_popup_theme`), whether unknown words are marked, how often a word was looked
up, and the user's own CSS (`reader_popup_css`, the page's `user` stylesheet) are reader
settings. In Furoshiki they are also common settings on its CONSOLES page, for all consoles,
one console or one game (`home/src/popup_style.*`), the CSS there as files in
`program/popup-styles/`. A popup style travels as one file, written and read by Furoshiki's
*Export / Import popup style* and the Android apps' *Export the popup style… / Import a popup
style…*:

```json
{ "format": 1, "kind": "reader-popup-style", "theme": "yomitan-dark", "markUnknown": true,
  "lookups": "where", "css": ".popup { border-radius: 12px; }",
  "look": { "opacity": 85, "radius": -1, "compact": 2, "hideTags": false, "portrait": "small" } }
```

`look` is since 2026-11-09; a reader from before it passes it by, and a file without it changes
none of those settings.

## The editor's own styles (Furoshiki, since 2026-12-20)

Furoshiki's Popup editor changes a style's font, background, text and highlight colour
(`home/src/popup_custom.*`) and gives the page the stylesheet made from them, through the same
`Reader.setStyle("user", css)`. A design of the earlier editor, with its finer values
(`home/src/popup_design.*`), is still drawn the same way. `Reader.font(family, part, last)` gives the
page a font file the app brings (base64, in parts), which a page cannot see otherwise:
`PopupWeb::SetUserStyle` sends the ones the stylesheet names. The page's design mode is gone.

## The classes, for a theme or the user's own CSS

| Selector | What |
| --- | --- |
| `.popup` | the whole popup; `data-console`, `data-game`, `data-corner`; `.no-mark` when unknown words are not to be marked |
| `.entry` | one headword; `data-index`, `data-state`; `.unknown` when Anki does not have it |
| `.sense.name` | a sense of a name in the running game (an entry with `"name": true`, from the game's names dictionary), on the Names tab; no badge by the word since 2026-11-23 |
| `.name-card[data-kind]` (`.pictured` with a picture) > `img.portrait`, `.who` > `.who-name` (a `ruby` per part of the name), `.who-line` > `.romaji`, `.tag.role[data-category="role"]`; `.also` > `.alias`; `.about` | a name's card; `.popup[data-portrait="small|large|off"]` |
| `.sense.later`, `.link.more`, `.entry.all` | compact definitions: the senses past the first few, the line that shows them, an entry with all shown |
| `.popup.no-tags` | part-of-speech tags are not to be shown |
| `.head`, `.headword` (a `ruby` with the reading as `rt`, hidden unless a theme shows it), `.reading`, `.reasons`, `.pitch` | the headline |
| `.pitch-accent[data-position]` > `svg.pitch-graph` (`.pitch-line`, `.pitch-dot`, `.downstep`, `.pitch-particle`), `.pitch-text` > `.mora` (`.high`, `.end`) | pitch accent |
| `.popup[data-glossary]`, `.sc.several`, `.sc-definition` (`.plain`, `.bidi`) > `.sc-line`, `.gloss-image-container[data-sc-appearance]` > `img.gloss-image` or `.gloss-image-mask` | a dictionary's own layout and its pictures |
| `.tags.frequencies` > `.tag.frequency[data-dictionary]` > `.tag-name`, `.tag-value` | frequency lists |
| `.lookups` | how often it was looked up |
| `.dictionary-name[data-dictionary]` | a dictionary's name where several have senses |
| `.senses` > `.sense[data-dictionary]` > `.number`, `.tag[data-category="part-of-speech"]`, `.glosses` > `.gloss`, `.notes` | the senses |
| `.forms` > `.tag[data-category="forms"]`, `.form` | other spellings |
| `.card-buttons` > `.card.add`, `.card.addAudio`, `.card.book` (`data-state`) | the card buttons (in the pinned headline for `top_left`/`top_right`, or at the foot of the entry for `bottom_left`/`bottom_right`) |
| `.tabs` > `.tab[data-kind]` (`.on`) > `.tab-name`, `.tab-count`; `.popup.tabbed[data-tab]` | the tabs by kind |
| `.key-mark` (`.left`, `.right` in the tabs; in a `.card`), shown under `.popup.pad` | a controller's button |
| `.entry[data-kind]`, `.sense[data-kind]`, `.sense.laid-out` > `.sc` > `.sc-definition` > `.sc-<tag>[data-sc-*]` | a dictionary's own layout (grammar, characters) |
| `.kanji` > `.glyph`, `.kanji-rows` > `dt[data-row]`, `dd[data-row]` (`meaning`, `on`, `kun`, `strokes`, `parts`, `reading`); `.kanji-side` | a character |
| `.message`, `.link` | a message instead of words |

Variables the console's look sets (`base.css`): `--text`, `--dim`, `--accent`, `--ground`,
`--edge`, `--box`, `--box-pressed`, `--sign`, `--book`, `--font`, and `--scale` from the popup's
text size.

## Motion: the tab's ink, the entry's panel, the kanji card (2026-11-27)

`popup.js`, "The marks that move":
- **The tab shown is turned over**: one block of `--text` under it (`.tab-ink`) slides and
  stretches to the next tab, its leading edge on a quick spring (0.78 / 620) and its trailing edge
  on a slow one (0.86 / 260), and a word takes the ground's colour once the block covers most of
  it (`.inked`). The new tab's page rises a little into view (`.rising`).
- **The entry the d-pad is on stays at full strength** and the other entries step back to half
  strength. No edge line. With "match height to entry" the host eases the height as before. It
  lay on a raised panel (`.entry-lift`) that slid to the next entry the same way until 2026-11-28
  (0ac1e7fb48): base.css hides that panel now, and while it is hidden `aimEntry` measures and
  moves nothing for it. `--fold` (the theme's `--raised`, else the text at 8 %) is still the
  kanji tab's and deck's ground.
- **The kanji rail is the card's tab**: the character in hand stands on a tab of the card's own
  ground (`.kanji-tab`) that runs into the card under it without a seam (`.popup.folder`); the tab
  slides and stretches to the next character, and the character settles in (`.settling`).
What moves is a transform, an opacity, or the place and size of one absolutely placed mark, which
lays out nothing else; there is no blur. Positions are read once a draw (and again when the L and R
marks, a font or the window's size change them), never each frame. With reduced motion every mark
is where it ends at once. Seen in all twenty themes (headless Chromium, the end states); the
motion itself only on a device.
- **The kanji deck** (the same night: the height changed from one character to the next and the text
  went off and on): every character's card is drawn once into `.kanji-deck`, one grid cell for all,
  so the deck is as tall as the tallest; a step shows another card (`showKanji`), crossfading with it
  settling in, with nothing drawn again. **An entry made longer or shorter** ("more", a `<details>`)
  grows to its new height on the same curve (`grow`), and the host eases the
  popup's height. The size message says `rail` (the kanji rail is shown), so the desktop's backlog
  sends left and right to it.


## Looking up words inside meanings, and word audio (2026-12-05)

- **Looked up in place.** Tapping or clicking Japanese text inside a meaning posts
  `{type:"lookup", text, whole}`: up to 24 characters from the tapped character to the end of its
  block (or the full selection or cross-reference text when present). The app looks it up and
  updates the popup with `trail` (previous words, starting with the game's word) and `here` (the
  current word), drawn as a breadcrumb row at the top. The page shows its own names there: the entry
  that each word was looked up from, and the first entry on screen, because the app's first result
  can be a kanji entry that no tab shows. Clicking a breadcrumb or the back arrow
  posts `{type:"back", to}` (without `to`: one step back). A lookup with no matches leaves the
  popup unchanged. Mining a word looked up inside a meaning keeps the game's sentence and marks
  the original word. `look.inside: "off"` disables this; plain-text clicks are ignored while a
  controller (`pad`) is active.
- **Hover lookup with a mouse** (2026-12-05). `model.hover` uses
  the app's hover setting (`"always"`, `"shift"`, or `"off"`; sent by desktop only so touch
  screens still tap). Resting the mouse for 180 ms on Japanese text inside a meaning triggers a
  lookup, skipping dictionary links (which still require a click). After each new result, the
  pointer must move at least 6 px before triggering another lookup so shifting content does not
  chain lookups under a stationary cursor.
- **Voices.** They are in the card's closed *Profile*. `model.voices` has, by a names card's character id, the actor and characters of theirs from
  other games: `{actor, own, heard: [{name, title, line, clip}]}`. A press on a row posts
  `{type:"voice", id, at}` (`at` -1: the character's own line); the app replies via
  `Reader.heard(id, at, address)`. A model without `voices` shows the card's own `voice` alone.
- **Word audio.** A speaker icon beside each word posts `{type:"say", index}`; the app replies via
  `Reader.said(index, address)` with a `data:` URI to play, or `""` if no source has a recording
  (which dims the speaker). The page keeps the recordings it was given for as long as one result
  is shown, and forgets them at the next `show`, because an entry's index means another word
  there. An empty answer is never kept: a click on the speaker always asks the app again, and
  only the automatic play waits 30 s before asking again for a word that had no recording. The
  app caches recordings on disk, one file per source and word, so repeated plays need no network
  request. `look.audio` can be `"button"` (default), `"auto"`
  (plays the first entry 350 ms after the popup opens so passing hovers do not trigger audio), or
  `"off"`. Audio sources come from `WordAudio` (the "Audio sources" setting, one per line in
  priority order: `jpod`, or a URL containing `{term}` and `{reading}` returning audio or a
  Yomitan `audioSourceList` JSON response).

**Dictionary cross-references** (`<a>` elements in structured content, such as "→筋書き") use the
same lookup path, reading `data-query` (from the link's `query` parameter) or the link text, and
work even when a controller is active. **The speaker icon** appears on "word" and "name" entries.

## Custom dictionary names and CSS (2026-12-05)

`look.names` maps `{title: name}`: when set (via "Name in the popup…" on the Dictionaries page),
the custom name replaces the dictionary's title in popup headings and frequency badges. Custom
per-dictionary CSS ("Custom CSS…", stored by title in `reader_dictionary_css`) is appended after
that dictionary's own stylesheet in `styles`, so the page scopes it to that dictionary's entries.
