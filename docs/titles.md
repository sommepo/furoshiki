# Titles: one record per game or show, and its names

Every game has a proper-names dictionary made from VNDB, and a record that says which game it
is to each program that reads it. A new game gets both when its script is added.

Four things name a game differently: Furoshiki by disc serial or title ID (one per disc),
Furochibi by an OCR game's id or `tv-<hash>` for a show, VNDB by `v2002`, the guides by a slug.
A **title record** ties them together. This file is the format every reader of it follows:
`tools/titles.py`, the shared engine's name dictionaries, Furochibi's Notebook, service and
guides.

## `titles/<key>.json`

`<key>` is the title's slug, the guide's slug where it has one (`steins-gate`).

```json
{
  "title": "STEINS;GATE",
  "english": "STEINS;GATE",
  "ids": ["ULJM05718", "PCSG00160"],
  "furochibi": ["ocr-3f9a0c1d"],
  "jellyfin": [],
  "vndb": "v2002",
  "anilist": null,
  "guide": "steins-gate"
}
```

- `english` (2026-11-10): the title in Latin letters, as it is known in English or else in
  romaji (`Danganronpa V3: Killing Harmony`, `Kamaitachi no Yoru`), written by hand. Furoshiki 3's
  shelf sets every title in one display face, which has no Japanese, so a title without it
  stands there in the Japanese text face instead. A new title gets one with its record.
- `jiten` (2026-11-10): the title's deck on Jiten (`113260`), which is how the study
  tracker names it; Furoshiki 3 asks the tracker what was read of the title by that number
  (`home/docs/furoshiki-3.md`, "The study tracker"). `tracker_title` instead, the tracker's own
  `originalTitle` exactly, for a title the tracker has that Jiten does not. Set by hand, or by an
  exact match of the names; a title that is one part of what the tracker tracks (the first game of
  a collection) is linked by hand and said so here: `great-ace-attorney-chronicles` is the
  tracker's *The Great Ace Attorney: Adventures*, `apollo-justice-trilogy` its *Apollo Justice: Ace
  Attorney*, `eve-burst-error-plus` its *EVE Burst Error*.
  **Since 2026-12-02 the shelf shows it too**: a difficulty badge and the word count, on the
  desktop's three shelf layouts and stage (`home/src/jiten.*`, `shelf_page.inc`) and Furoshiki for
  Android's card, cases and stage (`front.js`, `jiten*`). So every game's record has a deck or says
  why not. **A deck is chosen by hand, never by a search at run time**: `tools/titles.py jiten find
  KEY` lists the decks Jiten links to the title's VNDB entries (`by-link-id`, exact) and those of
  its names (games are on Jiten by IGDB, which the records do not hold), with each one's type,
  release and links; a person picks the one that is the same game and script. A port or an all-ages
  or international edition counts; a remake with a new script does not (Silent Hill 2's 2024 deck
  is not the PS2 game), nor a deck Jiten ties to another release (`vndb.org/rNNN` in its links:
  Kamaitachi's 輪廻彩声). Then `tools/titles.py jiten fetch KEY` writes `jiten_figures`.
- `jiten_also` (optional): further decks of a collection, a deck each game (逆転裁判123 is 133,
  146 and 251). The shelf shows their words added up and their difficulty weighted by words.
- `jiten_figures` (written by `jiten fetch`): `{"difficulty": 2.9, "words": 281963, "decks": [283],
  "fetched": "2026-12-02"}`, Jiten's `difficultyRaw` (with the community's votes, what its site
  shows) and `wordCount`. The programs read only this; they never ask Jiten. The badge names the
  band as Jiten's site does, by the whole part: Beginner, Easy, Average, Hard, Expert, Insane.
- `jiten_note` (optional): what a person checking the deck should know (the deck is the edition
  the game was made from, a collection's other part).
- `jiten_none`: for a game looked for on Jiten by hand and not found there, why (Persona 3's PS2
  game: Jiten has only Portable and Reload). The shelf then says *Not on Jiten*. `titles.py check`
  lists a record with neither a deck nor this, and `reader-home-tests` fails on it.
- `giantbomb` (optional): the title's page path on the Giant Bomb Wiki
  (`"Games/Shadow_Hearts"`, linking to `https://giantbomb.com/wiki/Games/Shadow_Hearts`), used by
  `tools/titles.py readme-links` for games without a VNDB entry.
- `screenscraper` (optional): the title's games on ScreenScraper by console,
  `{"psp": 103341, "psv": 574275}` (the consoles as below), which `tools/titles.py spines` and
  `covers` then go to at once for that console's box side and front; a bare number in an older
  record is the game of whichever console that game is. Written by those commands when they find
  a console's game by an exact match (one of the title's IDs of that console among the roms'
  serials there, or a game of that console whose name there is exactly the title's `english` or
  `title`, searched also with the punctuation made spaces); set by hand, after looking at the
  game's names and roms there, for a title ScreenScraper names otherwise (`digital-devil-saga`,
  `utawarerumono`, `kita-e`...). Never a looser match: a search for Persona 3 finds Persona 4 first.
- `libretro` (optional): the exact name, without `.png`, of the title's box front in
  libretro-thumbnails' `Named_Boxarts` of its console (`{"ps2": "..."}` where it has several), by
  hand, where the file's name before its brackets is none of the title's names.
- `gametdb` (optional, 2026-11-30): the title's games on GameTDB by console, `{"swi": "AMNPA",
  "n3d": "BHDJ"}`, by hand after looking at the game's page there. GameTDB knows no Switch title
  IDs, so a Switch game's cover is found there only by this (`home/src/art_fetch.cpp`,
  "Box art from public collections"; Android `Covers.kt`). A 3DS game's ID there is its
  cartridge's product code, which the programs also read from the game's file. Choose the
  Japanese release's boxed game: an ID whose picture is only the red "Nintendo eShop" card is
  skipped by the programs.
- `aliases` (optional): other exact names of the title, searched for and matched like `english`.

**Box pictures** (2026-11-10; not in Git, as they are not ours to publish). **A spine or a cover
is only ever the box of the console the game is played on** (never another console's edition,
such as an Xbox 360 spine on a Switch shelf): a title has one of each for every console its `ids` are of, named by
that console as `spine_platform()` says it (`swi`, `ps1`, `ps2`, `psp`, `psv`, `drc`, `n3d`), and
none where that console's box is not found; another console's is never taken in its place.
`tools/titles.py spines [KEY...]` makes `titles/build/spines/<key>.<console>.jpg` (1000 high) from
ScreenScraper's `box-2D-side` of that console's game, else the tallest narrow `pkgside` of the
title's Japanese releases of that console on VNDB; `tools/titles.py covers [KEY...]` makes
`titles/build/covers/<key>.<console>.jpg` (at most 1400 high, its shape kept) from ScreenScraper's
`box-2D` of that console's game, else VNDB's `pkgfront` of a Japanese release of that console,
else libretro-thumbnails' box art of that console. A VNDB release of that console alone comes
before one also of another; a VNDB entry's own picture, which is no console's box, is never
taken. Japan's box comes first: where ScreenScraper has only another country's, libretro's
Japanese file or VNDB's Japanese release of that console is taken instead; another country's
box of the right console is better than none. Both need ffmpeg; ScreenScraper needs an
account in `home/private/screenscraper.json` (in a worktree, the main checkout's);
libretro needs `gh`. A picture already there is kept: delete it to fetch it again. Furoshiki
builds both folders in and shows a game the pictures of its own console.
- `lines` (2026-11-10, optional, `true`): the title is also read from lines in Furoshiki (another
  program's WebSocket, the clipboard: `home/docs/furoshiki-3.md`, "Sources"). Its game ID there is
  made from the key, `LINES-<KEY>` (`LINES-STEINS-GATE`), which is not written in `ids` (no profile
  has it): `titles.py build` puts it in the names dictionary's scope, so the title's names are
  looked up while it is read that way. A title added in the app under exactly this record's
  `title` or `english` gets that ID whether or not the record says `lines`; without it only the
  names are missing.
  A window read by OCR (Furoshiki's wizard, `home/docs/furoshiki-3.md`, 8) is such a title too:
  the same `LINES-<KEY>` for a name that is exactly the record's, and no new field here (which
  window and where its text is are the device's own, in its `program/sources.json`).
- `ids`: every Furoshiki game ID of this title, all discs and editions, as the profiles name
  them (`<ID>.lua`). One ID belongs to one title only.
- `furochibi`: Furochibi's OCR game ids (its settings' `games`, as `ocr-<id>`), for games read by
  OCR. Filled in when the game gets its area (`tools/titles.py check --service <url>` lists the
  service's games without a title). A reader app's line is matched by its game's ID (`ids`); lines
  the service stored before it kept IDs were given theirs by hand (`python -m console_ocr
  game-ids`, its `HISTORY_GAME_IDS`).
- `jellyfin`: series names as Jellyfin gives them, for shows (names from `anilist`).
- `vndb`, `anilist`: where names come from; `null` when the title is on neither.
- `vndb_also` (only when there are more): further VNDB entries the title holds, for a collection
  of several games on one disc or cartridge (逆転裁判123 is `v711` with `v715` and `v716`). Their
  characters are fetched together: each takes its biggest role and least spoiler among them.
- `guide`: the guide's slug in `guides/src/guides/`, or `null`.

## `titles/names/<key>.json`: the names (may be published)

```json
{
  "source": {"vndb": "v2002", "fetched": "2026-11-08"},
  "checked": false,
  "entries": [
    {
      "id": "c6487",
      "kind": "person",
      "name": "牧瀬 紅莉栖",
      "family": "牧瀬", "given": "紅莉栖",
      "reading": "まきせ くりす",
      "family_reading": "まきせ", "given_reading": "くりす",
      "romaji": "Makise Kurisu",
      "aliases": [{"text": "助手", "reading": "じょしゅ"}, {"text": "クリスティーナ", "reading": "クリスティーナ"}],
      "role": "primary",
      "sex": "f",
      "spoiler": 0,
      "needs_check": []
    }
  ]
}
```

- `id`: VNDB's character id (`c6487`) for an entry that came from VNDB; an entry added by hand has
  `<kind>:<romaji slug>` (`place:akihabara`, `person:hazuki-ryou`). `fetch` rewrites the VNDB
  entries and keeps every other one as it is.
- `kind`: `person`, `place` or `thing`.
- `name` is written as the game writes it, with a space between family and given name when
  VNDB has one; dictionaries are made without the space as well.
- Readings are hiragana for Japanese names and the name itself for kana ones. They are made
  from VNDB's romanisation, which spells the reading out (`Okabe Rintarou`: おかべ りんたろう). A
  romanisation that does not convert plainly (macrons, a part count that differs from the
  written name) leaves the reading out and names it in `needs_check`: never guessed. A kanji
  alias is read with JMdict's first reading (助手: じょしゅ), or flagged `alias:<text>` when
  JMdict does not have it.
- `role`: VNDB's for this title (`main`, `primary`, `side`, `appears`); places and things have
  none.
- `spoiler`: 0 none, 1 minor, 2 major (VNDB's for this character in this title).
- `checked`: true once a person has looked the file over; `tools/titles.py check` lists the rest.
- `readings` (optional, at the top): readings of kanji words the aliases use, for whoever fills
  them in (`{"鳳凰院": "ほうおういん", "凶真": "きょうま"}`, `{"超高校級": "ちょうこうこうきゅう"}`).
  `fetch` reads an alias piece by piece: kana as written, kanji from this table, from the cast's
  own family and given names, or from JMdict for a word of two kanji or more; brackets and dots
  are left out of the reading (超高校級の「探偵」: ちょうこうこうきゅうのたんてい).
- A reading written in by hand (a person's, or an alias's) is kept when `fetch` runs again and
  VNDB's romanisation still does not give one: correct the file, not the tool's output.

**Corrections by hand.** After correcting a names file, and before committing it, run
`tools/titles.py hand KEY`. It compares the file with the committed one (`--since REV`: with an
older one) and records what was changed in VNDB's entries, so that `fetch` keeps it and still takes
what is new on VNDB. The record is made by the command, not by hand:

- an entry's `hand`: `fields` (those that stay as the file has them), `aliases` (added, or with a
  reading of their own), `not_aliases` (VNDB's aliases that were taken out) and `added` (a character
  with a VNDB id that VNDB does not list for this title).
- the file's `removed`: the characters taken out, by id, with their names.

Entries without a VNDB id need no record. The files looked over on 2026-12-23 have theirs; what was
corrected before that is recorded only where `hand --since` was run for it.

A romanisation is converted part by part: a part written in kana is its own reading (桑田 怜恩,
"Kuwata Leon": れおん is not made from "Leon", so it is flagged; 城ケ崎 ノア gives じょうがさき ノア),
a name written without a space whose romanisation has several words is read as one (御剣怜侍:
みつるぎれいじ), and the kana a name is written with must be in the reading made, or it is
flagged (ジュース東郷 is not じゅうすとうごう).

Names, readings and aliases are VNDB's database (Open Database License, contents under the
Database Contents License: attribution in `home/publish/NOTICES.md` and in each dictionary's
`index.json`).

## `titles/cast/vndb.json`: who speaks whom

`tools/titles.py cast` writes the file whole from VNDB's voice credits, in a few requests: `actors` (VNDB's
staff id and the name in Japanese) and `titles` (a title's key, then a character's id and its actor's). It
covers the titles with a `vndb` entry and a names file.

- A character that the names file marks as a spoiler is left out.
- Where VNDB has several actors for a character, the note of each credit is matched with the consoles of
  the title's `ids`. When that does not leave one actor, the character is left out.
- `cast` in a title's record names the notes that belong to its edition, for a title whose notes name
  editions and not consoles (`["D.C.P.S"]`).
- A names dictionary's cards name the actor (`voices_told`, the card's `voice`; the plain text has a line
  "Voice: …"), on the desktop and on Android. Where two people of a title have the same actor, neither
  card names them: that would tell who a masked person is. The dictionary's revision has a mark of these
  names (`-v…`), so that a new cast file reaches the devices. Voice credits are part of VNDB's database,
  under the same licence and attribution as the names.
- Such a card also has the actor's other games among the titles with a script (`games_told`, the card's
  `games`: a line for each, its title, a tab, their characters there, a tab and the
  names in romaji). A game where two people have that
  voice is listed without a character. The popup opens the list under the actor's name; the plain text does
  not have it. It is made from every title's cast, so a new title changes the revision of each dictionary
  that lists it.
- `titles.py check` lists titles and characters of the file that the records no longer have. Run `cast`
  again after adding a title.

## `titles/cast/people.json`: birthdays and the like

`tools/titles.py people` writes the file whole from VNDB, a hundred people to a request: the birthday (month,
day), age, height in cm and blood type of each person in the names files. Whoever is marked as a spoiler is
left out, and VNDB's character traits are not used, as many of them give the story away. A names dictionary's
cards have them (`person_facts`: the card's `birthday`, `age`, `height` and `blood`, and a line each in the plain
text), and its revision has a mark of them (`-f…`). Run it again after adding a title. Licence and attribution
are those of the names.

## `titles/notes/<key>.json`: descriptions and pictures (dev line only)

```json
{"c6487": {"description": "…", "image": "https://t.vndb.org/ch/34/97234.jpg"}}
```

VNDB says images and character descriptions "may be subject to separate license conditions", so
they are never published: `titles/notes/**` is in `publish.json`'s private paths. Descriptions
are kept spoiler-free: VNDB's `[spoiler]…[/spoiler]` passages are dropped.

A description is **the first paragraph that describes** (`clean_description`, since 2026-11-09):
VNDB's pages often open with something the character says, in quotation marks, with or without
who said it after, and that used to be all a note had (18 of Danganronpa V3's 81: 真宮寺 是清 was
"So… I have an interest in it…"). `is_quotation` passes such a paragraph over.
`tools/titles.py notes [KEY…]` fetches only the notes again (the people VNDB has; names, readings,
`checked` and notes written by hand are left alone).

**Pictures**: `tools/titles.py portraits [KEY…]` fetches each note's `image` once, makes it small
(200 px tall at most, with ffmpeg) and keeps it in `titles/build/portraits/<key>/<id>.jpg`: not
in Git, and never in a public dictionary. A new checkout or worktree has none until the command
is run there (898 pictures, 9 MB, some minutes); a dictionary built without them only lacks
them.

## `titles/summaries/<key>.json`: what the game is about (dev line only)

```json
{"text": "…", "from": "vndb v2002", "fetched": "2026-12-07"}
```

A short description of the game, shown on its page in Furoshiki (desktop and Android) under the
figures. `tools/titles.py summaries [KEY…] [--again]` fetches it: **VNDB's description** where the
record has a `vndb` entry, else **ScreenScraper's English synopsis** of the title's game on one of
its consoles (found as the box art is: the record's `screenscraper` game, else by serial, else by
exact name, and written into the record). It keeps whole paragraphs up to 700 characters (a longer
first paragraph to its sentences that fit), and leaves out VNDB's spoilers and markup, quotations,
taglines in capitals, source lines such as "[From Wikipedia]", and HTML entities. A summary already
there is kept unless `--again`; one written by hand (`"from": "hand"`) is never replaced.

Both texts carry their sites' own terms (VNDB's descriptions are not under its database licence;
ScreenScraper's synopses are its members' work), so the folder is in `publish.json`'s private
paths, as the notes are: a public build shows no summary. On 2026-12-07, 76 of 80 titles had one
(52 from VNDB, 24 from ScreenScraper); FINAL FANTASY X, What's Shenmue, and the two records without
IDs had none. For those, a summary is written by hand, or taken from Wikipedia (its lead section,
CC BY-SA, by the record's English title as an exact article name) if that source is added later.

## `titles/summaries-ja/<key>.json`: the same in Japanese (public)

```json
{"text": "…", "from": "jawiki STEINS;GATE", "url": "https://ja.wikipedia.org/wiki/…", "licence": "CC BY-SA 4.0", "fetched": "2026-12-08"}
```

Shown on the game page instead of the English summary when Settings › Library › Game titles is
Japanese first, with the credit line "Wikipedia · CC BY-SA 4.0" under it. Android's licences page
also lists every game's article (`android/tools/titles-index.py` writes
`credits/japanese-summaries.txt`). `tools/titles.py summaries-ja [KEY…] [--again]` fetches the
lead section of the game's article on the Japanese Wikipedia. The article is found by exact links
only, in this order:

1. VNDB's own link to the Japanese Wikipedia, where the record has a `vndb` entry.
2. The record's `wikidata` item.
3. VNDB's link to Wikidata.
4. The one Wikidata item whose Japanese label is exactly the record's `title` and which is a video
   game or a visual novel.

The item found is written into the record as `wikidata`. Only prose paragraphs are kept (no lists,
no notes about the article itself), up to 320 characters. A long first paragraph is cut after its
last sentence that fits. A summary written by hand (`"from": "hand"`) is never replaced.

Wikipedia's text is under CC BY-SA 4.0, which allows passing it on with credit. This folder is
therefore not in `publish.json`'s private paths, and public builds show these summaries too.

## Games VNDB does not have

RPGs and action games (Final Fantasy, Dragon Quest, Trails, Shenmue, Persona, Xenoblade...) are
not on VNDB. Their names start from the speakers already in the backlog (`reader.db`'s `lines`)
and from Japanese wiki pages; readings are drafted and the file stays `checked: false` until a
person has read it. Such a file's `source` says so:
`{"vndb": null, "drafted": "2026-11-08", "from": ["https://ja.wikipedia.org/wiki/…", "backlog speakers"]}`.
A title VNDB has without characters (July, 綾波育成計画, Twilight Syndrome) keeps its VNDB source
and gets its people by hand the same way. A reading no source confirmed is left out and named
in `needs_check`. Their notes are one or two sentences written for the Notebook, never copied.

`tools/titles.py check` also says when a names file does not follow this format (`bad entry`)
and when a record lists an ID no profile has (`no profile`).

## The dictionary made from it

`tools/titles.py search TEXT --platform psp --key KEY` lists VNDB's matches with their platforms
and the title already using each, and prints the `add` command for each hit.

`tools/titles.py build` makes one Yomitan zip per title, `names-<key>.zip`, titled `名前 · <title>`,
whose `index.json` has `"furoshikiScope": [ids...]` and `"furoshikiTitle": "<key>"`. Entries: the
full name (with and without the space), family name, given name, every alias, and the given name
and aliases with さん, ちゃん, くん, 様, 先輩, 先生; each tagged `名前`. An alias with a space is there
without it too. A foreign full name (マリア・タチバナ) gives its first and last part (`short_names`), but
not a part that is an ordinary word: those are listed in `NOT_SHORT_NAMES` in `tools/titles.py`
(カスタード). Add to that list when a new title brings one. Where such a word is what everyone calls
the character, give it as an alias.

**An entry is a card** (since 2026-11-09, `card_gloss`; before: three plain senses, the name,
"Also: …" and a description). Its one glossary item is Yomitan structured content whose root
`div` carries, as `data`, what Furoshiki's popup draws (`shared/popup/README.md`, "A name's card"):

```json
{"type": "structured-content", "content": {"tag": "div",
  "data": {"furoshiki": "name", "id": "c53392", "kind": "person", "name": "真宮寺 是清",
           "reading": "しんぐうじ これきよ", "romaji": "Shinguuji Korekiyo", "role": "Main character",
           "also": "超高校級の「民俗学者」", "about": "In order to study folklore, …", "image": "img/c53392.jpg"},
  "content": [{"tag": "div", "content": "真宮寺 是清（しんぐうじ これきよ）"}, {"tag": "div", "content": "Main character"},
              {"tag": "div", "content": "Also: 超高校級の「民俗学者」"}, {"tag": "div", "content": "In order to study folklore, …"}]}}
```

`role` is VNDB's in words (main: Protagonist, primary: Main character, side: Side character,
appears: Appears), or Place or Thing; `also` the other names joined with 、. The `content` says
the same in plain lines, which is what every other reader of the format shows, the classic popup,
Furochibi's page and an Anki card's glossary. `about` (the note's first sentences, never for a
spoiler) and `image` (a picture fetched with `portraits`, in the zip as `img/<id>.jpg`, stored
not deflated) are the dev line's only. The actor and the facts of `titles/cast/` are in every zip; a
published one lists an actor's other games only where their script is public (`published_games` in
`tools/public-tree.py`).

A zip's revision is `<key>-<date>-c1` and then `-dev` on the dev line, and `-p<N>.<hash>` when it
carries N pictures: a public zip's never has `-dev`, so a device that had the dev line's gets the
public one in its place and the other way round, and a zip with other pictures is taken as new.
The same names, notes and pictures make the same bytes.

**In the engine** (2026-11-08): a dictionary's `furoshikiScope` is kept with it (`reader_dict.db`
version 2, `dictionaries.scope`, `"|ID|ID|"`; the desktop, Android and Furochibi's bridge share the
file's form, and the Vita's read-only lookup reads either version). A lookup is told the running
game's ID: a scoped dictionary is used only while one of its games runs, an unscoped one always.
Among words of the same length a name of the running game comes first, and in a headword its
entries come before other dictionaries'; a longer word still wins (ダル does not hide だるい). The
popup tags such an entry 名前 (`shared/popup/README.md`); a card made from it is like any other.
Furochibi's bridge takes the game as a lookup's `"game"` (a Furoshiki game ID or Furochibi's own
id, as `ids` and `furochibi` list them).

## How the program gets the dictionaries

**Installed or brought up to date by the program itself, as a game starts** (`ReaderApp::Names`
in `shared/reader/desktop/names.*`, `NamesDictionaries.kt`): it looks for a `names-*.zip` whose
scope has the game, first in the user's profiles folder, then among what the build comes with, and
imports it unless the dictionary of that title is there at that revision (one of another revision
is replaced, switched on or off as the user had it). Where the zips come from:

- **A dev build** comes with all of them: Furoshiki's CMake runs `titles.py build` as it is
  configured (again when a title's files change) and puts them in as `:/reader/names/`; Furoshiki
  for Android's Gradle runs it too (`readerNames`) and puts them in the assets' `reader/names/`.
- **The published script lists** carry them: `tools/public-tree.py` makes each title's public zip
  (`titles.py`'s `make_zip`, no notes) beside its games' scripts in each console's folder, and
  `tools/scripts-index.py` names it in each of those scripts' entries (`"names": {file, size,
  sha256}`). The apps install it with the script (`Scripts::Folder::Install`, `ScriptStore`); when
  the list is read, an installed script's names that are missing or changed are fetched by
  themselves. A title none of whose games is in the list (each held back, or needing a character
  table Git has not) has no zip there: its names stay out of the public tree as its scripts do.

The Notebook belongs to Furochibi: its service reads `titles/` itself (`furochibi/server/console_ocr/titles.py`).
