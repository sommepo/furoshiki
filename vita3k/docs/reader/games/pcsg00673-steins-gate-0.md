# STEINS;GATE 0 (PCSG00673)

- **Title:** STEINS;GATE 0 (5pb. / MAGES., PS Vita, 2015)
- **ID and version:** `PCSG00673`, 1.00
- **Module NID:** `C35E78E1`
- **Profile:** `vita3k/reader/profiles/PCSG00673.lua`
- **Character table:** `PCSG00673.charset`, beside the profile. Without it the profile stops with a message that names the file.

## What is read

- Narration and dialogue, with speakers and furigana. Every character has its place in the picture. A line that two people say at once is one text of two rows.
- Scenes that write over the whole screen, one text under the other. Each text is read when it appears, and all of them can be clicked until the page is cleared.
- Phone calls. Their lines are ordinary messages.
- RINE, the phone's chat: received and sent messages with their sender, on the channel `mail`, when the story opens the chat and when the player does. Every message on the phone's screen can be clicked, also in a scrolled chat.
- The replies that the chat offers, on the channel `choice`. The phone shows one reply at a time, so all of them go out as one text and only the lit one has places. The lit one is the cursor.
- A TIPS page: its title with the reading as furigana, and its text, on the channel `tips`.

## What is not read

- Stamps. They are pictures, some with drawn words. An offer of stamps gives no choice.
- The film `IMV004`, which has several sentences of narration drawn into its picture (it begins 宇宙に始まりはあるが、終わりはない。). The other films show dates, scenario names and credits. All 12 films of the `IMV` series were looked at in pictures two seconds apart.
- Words drawn into backgrounds, such as the mail on Suzuha's phone at the start of `SG0_B01_24` (sender, subject and the name of a file).
- The message history, the system menu and its screens, the list of TIPS, and the notice of a new TIPS entry.
- The phone's home page, address book, list of chats and settings.
- What the game's skip runs through. A text is read after 8 frames on screen.
- The dots over an emphasised word. The game stores them as furigana made of `●`; the word is read without them.

## Controls

| Button | What it does |
| --- | --- |
| `○` | Goes on; in the phone, opens or sends |
| `×` | Hides the window and shows it again; in the phone, goes back or puts it away |
| `△` | Takes out the phone |
| `Left` / `Right` | The other replies, while a reply is offered |
| `SELECT` | TIPS |
| `START` | System menu |
| `L`, `R` | Skip while held, skip mode |
| Right stick | Scrolls a TIPS text |

An icon in the corner says that a message can be answered. The phone then has to be taken out by hand, and the first `Down` on its home page lights 電話, the second one RINE.

## Memory map (`C35E78E1`)

Addresses are Vita3K's. All of them are in the program's data segment, which begins at `0x810C7000` there, so on a Vita an address is `reader.module("data").base` plus the address less `0x810C7000`.

| Address | Type | Meaning |
| --- | --- | --- |
| `0x816AA110` | `u32` | Number of values of the message on screen |
| `0x816AA114` | `u16[]` | The values |
| `0x816ACFF4` | `i32[4][]` | Sizes: width and height in the font, then as drawn |
| `0x816B4CF4` | `i32[2][]` | Places in 1280x720 |
| `0x82A687BC` | pointer | The scripts' flags: flag n is bit n & 7 of byte n >> 3 |
| `0x82A687C0` | pointer | The scripts' variables, `u32` each |
| `0x82A68738` | pointer[] | The loaded scripts |
| `0x81948364` | `u32` | Which of them is the phone's |
| `0x81949318` | `u32` | Number of the string that is message 0 of the chats |
| `0x81948E60` | `u32[2][16]` | People: a number and the string of the name |
| `0x819493D0` | struct[] | The messages of the open chat, 116 bytes each |
| `0x81957660` | `u32` | Number of them |
| `0x8195766C` | `u32` | What the input line has: 2 for stamps |
| `0x81957680` | `u32` | Rows of the input line, 1 to 3 |
| `0x81949330` | `u32` | Kind of the offer: 0 text, 1 stamps |
| `0x81949334` | struct[3] | Replies offered, 16 bytes each: string, label, rows, width |
| `0x81949364`, `0x8194936C` | `u32` | The lit reply, the number of replies |
| `0x814CEC1C` | `u8[351]` | Widths of the narrow characters, out of 32 |
| `0x814CC648` | `u32` | The TIPS entry on screen, counted from 0 |
| `0x816A2F5C` | struct[] | TIPS entries, 24 bytes each; `+4` the first of five strings: category, title, reading, sorting, text |
| `0x816A9468` | `u32` | Which loaded script has the TIPS strings |
| `0x816A9478`, `0x816A947C` | `i32` | How far the text is scrolled, and its height |

A record of the chat, as `u32`:

| Offset | Meaning |
| --- | --- |
| `+0` | Kind: 0 text, 1 stamp, 2 a gap; bit 4 set for the phone owner's own |
| `+4` | Number of the message |
| `+12`, `+16`, `+20` | Rows, width of the text, height of the record |
| `+24` | Sender |

| Flag | Meaning |
| --- | --- |
| 1213 | A message is up |
| 1251 | It is typed out and waits |
| 1244 | The player has hidden the window |
| 1208, 1223 | The system menu |
| 1810 | A screen of the menu, or the message history |
| 2301, 2302, 2303, 2304, 2311 | Which screen: options, history, TIPS, save and load, help |

| Variable | Meaning |
| --- | --- |
| 2113 | The screen: 1 the game, 5 the system menu, 13 TIPS opened by `SELECT` |
| 2147 | How far a screen of the menu has come up, 0 to 32 |
| 3338 | Item of the system menu |
| 6601 | How far the phone is out, 0 to 29 |
| 6602 | Its screen: 1 home, 7 the chat as the story shows it, 8 the chat by the player's hand, 9 address book, 13 ringing, 14 a call |
| 6652, 6653 | How far the chat is scrolled, and its end |
| 6656 | 1 and 2 while a reply is offered, 3 when one is sent |

### The chat's layout

The phone draws in units of 1920x1080, two thirds of a unit to a pixel of the picture. A row is 30 units high and at most 330 wide, and a character takes the row's height or, for the first 351 cells of the font, its narrow width. A message begins 162 units below the sum of the heights before it. The strings are wrapped again in the profile, since the phone keeps no places.

### TIPS

The text of an entry is laid out in the message's own list, with places that begin at (0, 0); a message never begins there. It is drawn at (540, 236) less the scroll. The title is drawn at (536, 88) in characters of 36 pixels. After the screen is closed the list keeps the entry's text while the window shows the message again, so the profile keeps the message it read before.

## For the sister games

This section goes with "The other MAGES. games on the Vita" in the notes of `PCSG00146` and `PCSG00250`. This game's files and program are of a later form than theirs, and CHAOS;CHILD (`PCSG00555`) has the same kinds of files.

- **Archives.** `USRDIR/*.mpk`: `MPK\0`, a version, the number of files at `+8`, then records of 256 bytes from `0x40`: `u32` 1 when packed with zlib, `u32` number, `u64` place, `u64` packed size, `u64` size, the name at `+0x20`.
- **Scripts.** `USRDIR/script/*.scx` are loose and not packed. They are `SC3\0` scripts as in the older games, with the same string table (`u32` at `+4` to `u32` at `+8`) and the same characters and commands. An expression after command 4 that begins with `28 0A` is a function of one number: `28 0A`, the number (`A0 2D`), `14`, `00`. Read it as a whole, or the characters after it are taken for a part of it.
- **`USRDIR/worklist.txt`** (code page 932) is the makers' own list of the scripts' flags and variables, by name and number.
- **Font.** `FONT.gxt` in `system.mpk`: a GXT header of 64 bytes, then 1536x3000 pixels of 8 bits, cells of 24 pixels, 64 in a row. The kanji are in the order of JIS X 0208, both levels, with the variant kanji of IBM after them. It is the order of STEINS;GATE ELITE on the Switch, but for cells 270 and 271 (`ü`, `ë`).
- **The message** is a static list. There is no record with pointers as in the older games. The program is built by another compiler, so comparing the programs finds nothing. The line's cell numbers, searched for in memory, find the list, and the code that writes the count of values just before it gives the other lists.
- **Flags** have the numbers of the older games. The two pointers stand next to each other in the program's data and are found from the functions that test and set a flag.
- **The phone** has nothing in common with the older one but its place in the scripts (`_phone.scx`).
- **Emphasis.** 0x1E comes after command 10 here, before the dots, and one line of the game (`SG0_A04_09`, 未来) has dots without it. Command 14 parts what two people say at once.
- **TIPS.** The two older games lay TIPS out in the message's list as well, by their notes. The places from (0, 0) and the code that names the list's count may lead to their scroll and entry number in the same way.

### Reach any scene

The start of a new game loads `SG0_00_01.scx`. In a test installation, a copy of another scene in its place starts that scene. Useful ones: `SG0_00_03` (a reply is offered after line 4, and TIPS), `SG0_01_04` (pages with furigana, coloured TIPS words), `SG0_B01_24` (emphasis), `SG0_A02_05` (several chats and stamps), `SG0_A01_08` (a call). `zz.scx` is the makers' own test menu for the phone.

A long opening film can make a scene look stuck for ten seconds. The system menu remembers its item, so a test should steer by variable 3338.

## How it was checked

Played in Vita3K on Linux on 2026-12-22, in scenes reached as described above, each from the start of a new game, and in three games continued from a save.

- A new game was watched from NEW GAME without a press: a film, then the first line (ハッチが開かれた。), which is read. There is no narration before it.
- Lines were compared with the scripts' strings in five scenes, with their speakers. Every string of the scripts was decoded with the character table, and none has a character it lacks.
- In a new game and in one continued from a save: the window, full pages with furigana, a chat opened by hand, a message cut off at the top of the phone, an offer of three replies and the reply sent, TIPS. Only in a new game: emphasis, two speakers at once, a chat opened by the story, a phone call.
- The lit reply follows `Left` and `Right`. The offer goes away when a reply is sent, and the reply stands in the chat with its places.
- Nothing is left to click over the system menu, the message history, save, load, options, TIPS and help: over a line with a chat and an offer, and over a full page. The same holds for the hidden window over a line and over a page. The same texts come back after each, and the next line is read. `×` puts the phone away before it hides anything.
- `tools/lookup-check.py`, which clicks kanji of every row, had no failure on any kind of page. In a new game: one row in the window, 2 lookups; two rows, 4 and 3; full pages, 8 (with furigana) and 10 (a text of three rows); chats, 11, 10 (six rows, scrolled) and 5 (opened by hand); a choice of two rows, 3; TIPS, 10 and 21 (a text longer than its screen). In a continued game: a line with a chat, 6 and 10; a full page, 8; TIPS, 11. The characters without an entry were each the later part of a word or of a name (置, 究, 充, プ). In its pictures the marks are around the words.
- Words across two rows: 事ができる on a page, 裏山 and 許すまじ in a chat.

Not seen: a scrolled TIPS text (it takes the right stick, which the test controls cannot move; the direction and the steps are from the program's code), lookups during a call, a talk with Amadeus on its own screen (its lines are messages in the scripts), the chat on Maho's phone, most of the story's branches, and a real Vita.

The recordings `PCSG00673.wrap.rec`, `.covers.rec`, `.page.rec`, `.chat.rec` and `.tips.rec` hold these rules with made-up text, a scrolled TIPS text among them. Their characters come from the character table, so they replay only where it is beside the profile.
