<p align="center"><img src="home/publish/media/logo.svg" width="128" alt="Furoshiki logo"></p>

<h1 align="center">Furoshiki</h1>

<p align="center">
<a href="../../releases/latest"><img src="https://img.shields.io/github/v/release/sommepo/furoshiki?label=release&color=e05d44" alt="Latest release"></a>
<a href="../../releases"><img src="https://img.shields.io/github/downloads/sommepo/furoshiki/total?label=downloads&color=4c1" alt="Downloads"></a>
<a href="COPYING"><img src="https://img.shields.io/github/license/sommepo/furoshiki?label=license&color=dfb317" alt="License"></a>
</p>

<p align="center"><b>A Japanese game launcher for Windows, Linux, Steam Deck, and Android with built-in emulators, direct text extraction, dictionary popups, and Anki sentence mining.</b><br>
Point at, tap, or step through exact in-game text with a controller, look up words on screen, and send cards straight to Anki.</p>

<p align="center"><b>Latest release (0.6.5):</b>
<a href="../../releases/download/v0.6.5/Furoshiki-0.6.5-android.apk">Android 0.6.5</a> ·
<a href="../../releases/download/v0.6.5/Furoshiki-0.6.5-windows.zip">Windows 0.6.5</a> ·
<a href="../../releases/download/v0.6.5/Furoshiki-0.6.5-linux.tar.gz">Linux 0.6.5</a> ·
<a href="../../releases/download/v0.6.5/Furoshiki-0.6.5-steamdeck.tar.gz">Steam Deck 0.6.5</a> ·
<a href="../../releases/download/v0.6.5/Furoshiki-ocr-helper.zip">OCR helper (Windows)</a> ·
<a href="#scoop-windows">Scoop (Windows)</a> ·
<a href="../../releases">all releases</a></p>

<p align="center">
<a href="#game-scripts">Game scripts</a> ·
<a href="#controller-first-experience">Controller reading</a> ·
<a href="#backlog">Backlog</a> ·
<a href="#steam-deck">Steam Deck</a> ·
<a href="#android-dual-screen-ocr-and-gamenative">Android &amp; dual-screen</a> ·
<a href="#reading-statistics-across-devices">Statistics</a> ·
<a href="docs/setup.md">Setup</a> ·
<a href="docs/word-audio.md">Offline word audio</a> ·
<a href="docs/supported-games.md">Supported games</a>
</p>

<p align="center"><img src="home/publish/media/mouse-lookup-anki.gif" width="760" alt="Looking up 校章 with the mouse in CLANNAD (PS2) on the desktop: the popup opens over the word, a dictionary entry unfolds, and a click on the plus adds an Anki card with the line's audio"></p>

<p align="center"><sub>Looking up 校章 with the mouse in CLANNAD (PS2) on the desktop, then adding it to Anki with the line's audio (all dictionaries are imported by the user).</sub></p>

## Scoop (Windows)

Furoshiki has its own [Scoop](https://scoop.sh) bucket. Adding a bucket needs Git, so install it first if Scoop does not have it yet:

```powershell
scoop install git
scoop bucket add furoshiki https://github.com/sommepo/scoop-furoshiki
scoop install furoshiki/furoshiki
```

To update to a new release:

```powershell
scoop update furoshiki
```

Settings, dictionaries and saves are kept outside Scoop's folder, so updating keeps them.

## Game scripts

Furoshiki reads exact Japanese text and character positions straight from emulator RAM using lightweight Lua **game scripts** ([sommepo/furoshiki-scripts](https://github.com/sommepo/furoshiki-scripts)). Seven emulator cores on Android (PlayStation, PS2, PSP, Dreamcast, 3DS, PS Vita, DS) and six on Windows and Linux are built into one app alongside local Yomitan dictionaries, VNDB character name cards, and one-press Anki sentence mining (word, sentence, screenshot, and line audio).

- **Exact text, no OCR errors:** Scripts read dialogue, speakers, furigana, and choices directly from game memory, placing interactive hitboxes over every character on screen.
- **Character name cards:** Supported titles include [VNDB](https://vndb.org)-backed character dictionaries prioritised ahead of general dictionaries.
- **Install inside the app:** Download and update scripts directly from **Settings › Game scripts** without updating Furoshiki.
- **Contribute new games:** Furoshiki is community-extensible. Game scripts live in [sommepo/furoshiki-scripts](https://github.com/sommepo/furoshiki-scripts) and are designed to be written and verified against a running game with a coding agent (Claude Code, Codex, Gemini CLI, etc.) via pull request. See [Adding a game](docs/adding-a-game.md) to get started, or open a pull request or issue here for app improvements.

<p align="center"><img src="home/publish/media/popup-names.jpg" width="760" alt="Names tab popup for 美佐枝さん in CLANNAD (PS2) on the desktop, showing her portrait, full name 相楽美佐枝, romaji, role, and character description"></p>

<p align="center"><sub>A character name card on the <i>Names</i> tab in CLANNAD (PS2) on the desktop.</sub></p>

<p align="center"><img src="home/publish/media/game-scripts.png" width="760" alt="Settings › Game scripts on the desktop in the Kon theme listing supported games by console with script, names, library, cover, and spine status"></p>

<p align="center"><sub>Settings › Game scripts on the desktop in the Kon theme.</sub></p>

<details>
<summary><b>Currently supported games (60 games across 7 consoles)</b></summary>

| Console | Game | Japanese title | ID |
| --- | --- | --- | --- |
| PlayStation | [Kamaitachi no Yoru](https://vndb.org/v1241) | かまいたちの夜 特別篇 | SLPS-01794 |
| PlayStation | [Double Cast](https://vndb.org/v4355) | ダブルキャスト | SCPS-10053, SCPS-10054 |
| PlayStation | [Aconcagua](https://giantbomb.com/wiki/Games/Aconcagua) | アコンカグア | SCPS-10131, SCPS-10132 |
| PlayStation | [Gakkou de Atta Kowai Hanashi S](https://vndb.org/v745) | 学校であった怖い話S | SLPS-00404 |
| PlayStation | [Otogirisou Sosei-hen](https://vndb.org/v661) | 弟切草 蘇生篇 | SLPS-01645 |
| PlayStation | [Twilight Syndrome: Tansaku-hen](https://vndb.org/v33133) | トワイライトシンドローム 探索編 | SLPS-00102 |
| PlayStation | [Twilight Syndrome: Kyuumei-hen](https://vndb.org/v33134) | トワイライトシンドローム 究明編 | SLPS-00405 |
| PlayStation | [Moonlight Syndrome](https://giantbomb.com/wiki/Games/Moonlight_Syndrome) | ムーンライトシンドローム | SLPS-01001, SLPS-01002 |
| PlayStation | [Memories Off](https://vndb.org/v1152) | メモリーズオフ | SLPS-02296 |
| PlayStation | [Final Fantasy VII](https://giantbomb.com/wiki/Games/Final_Fantasy_VII) | ファイナルファンタジーVII | SLPS-00700 to SLPS-00702 |
| PlayStation | [Final Fantasy IX](https://giantbomb.com/wiki/Games/Final_Fantasy_IX) | ファイナルファンタジーIX | SLPS-02000 to SLPS-02003, SCPS-45500 to SCPS-45503 |
| PlayStation 2 | [Ever17](https://vndb.org/v17) | Ever17 -the out of infinity- Premium Edition | SLPM-65421 |
| PlayStation 2 | [Never7](https://vndb.org/v248) | Never7 -the end of infinity- | SLPS-25256 |
| PlayStation 2 | [Remember11](https://vndb.org/v13) | Remember11 -the age of infinity- | SLPM-65550 |
| PlayStation 2 | [CLANNAD](https://vndb.org/v4) | CLANNAD | SLPM-66302 |
| PlayStation 2 | [CLOCK ZERO](https://vndb.org/v6723) | CLOCK ZERO 〜終焉の一秒〜 | SLPM-55281 |
| PlayStation 2 | [Fate/stay night \[Realta Nua\]](https://vndb.org/v11) | Fate/stay night [Realta Nua] | SLPM-66512 |
| PlayStation 2 | [Higurashi no Naku Koro ni Matsuri](https://vndb.org/v31157) | ひぐらしのなく頃に祭 カケラ遊び | SLPM-66913 |
| PlayStation 2 | [Amagami](https://vndb.org/v1281) | アマガミ | SLPS-25918 |
| PlayStation 2 | [EVE burst error PLUS](https://vndb.org/v147) | EVE burst error PLUS | SLPM-65320 |
| PlayStation 2 | [Utawarerumono](https://vndb.org/v3) | うたわれるもの 散りゆく者への子守唄 | SLPS-25679 |
| PlayStation 2 | [Shadow Hearts](https://giantbomb.com/wiki/Games/Shadow_Hearts) | シャドウハーツ | SLPS-25041 |
| PlayStation 2 | [Dragon Quest V](https://giantbomb.com/wiki/Games/Dragon_Quest_V_Hand_of_the_Heavenly_Bride) | ドラゴンクエストV 天空の花嫁 | SLPM-65555 |
| PlayStation 2 | [Silent Hill 2](https://giantbomb.com/wiki/Games/Silent_Hill_2) | サイレントヒル2 | SLPM-65051 |
| PlayStation 2 | [Kanon](https://vndb.org/v33) | Kanon | SLPS-20121 |
| PlayStation 2 | [Persona 3](https://giantbomb.com/wiki/Games/Shin_Megami_Tensei_Persona_3) | ペルソナ3 | SLPM-66445 |
| PlayStation 2 | [Persona 4](https://giantbomb.com/wiki/Games/Shin_Megami_Tensei_Persona_4) | ペルソナ4 | SLPM-66978 |
| PlayStation 2 | [Shin Megami Tensei III: Nocturne Maniax](https://giantbomb.com/wiki/Games/Shin_Megami_Tensei_Nocturne) | 真・女神転生III NOCTURNE マニアクス | SLPM-65462 |
| PlayStation 2 | [Digital Devil Saga](https://giantbomb.com/wiki/Games/Shin_Megami_Tensei_Digital_Devil_Saga) | DIGITAL DEVIL SAGA アバタール・チューナー | SLPM-65597 |
| PlayStation 2 | [Final Fantasy X International](https://giantbomb.com/wiki/Games/Final_Fantasy_X) | ファイナルファンタジーX インターナショナル | SLPS-25088 |
| PlayStation 2 | [Metal Gear Solid 2: Substance](https://giantbomb.com/wiki/Games/Metal_Gear_Solid_2_Substance) | METAL GEAR SOLID 2 SUBSTANCE | SLPM-67002 |
| PlayStation 2 | [Metal Gear Solid 3: Snake Eater](https://giantbomb.com/wiki/Games/Metal_Gear_Solid_3_Snake_Eater) | METAL GEAR SOLID 3 SNAKE EATER | SLPM-65790 |
| PSP | [Steins;Gate](https://vndb.org/v2002) | STEINS;GATE | ULJM05887 |
| PSP | [Chaos;Head Love Chu Chu!](https://vndb.org/v3091) | CHAOS;HEAD らぶChu☆Chu! | ULJM05821 |
| PSP | [428: Shibuya Scramble](https://vndb.org/v1299) | 428 ～封鎖された渋谷で～ | ULJS00219 |
| PSP | [Danganronpa](https://vndb.org/v7014) | ダンガンロンパ 希望の学園と絶望の高校生 | NPJH50372 |
| PSP | [Trails in the Sky FC](https://giantbomb.com/wiki/Games/The_Legend_of_Heroes_Trails_in_the_Sky) | 英雄伝説 空の軌跡FC | ULJM05170 |
| PSP | [Tokimeki Memorial Forever with You](https://vndb.org/v19) | ときめきメモリアル forever with you | ULJM05078 |
| PSP | [Grisaia no Kajitsu](https://vndb.org/v5154) | グリザイアの果実 -LE FRUIT DE LA GRISAIA- | ULJM06232, ULJM06233 |
| PSP | [Da Capo I&II Plus Situation Portable](https://vndb.org/v264) | D.C.I&II P.S.P. | ULJM05718, ULJM05719 |
| PSP | [My Merry May with be](https://vndb.org/v3696) | My Merry May with be | ULJM05603 |
| PSP | [Dunamis 15](https://vndb.org/v7018) | DUNAMIS15 | ULJM06119 |
| PSP | [FLOWERS](https://vndb.org/v14267) | FLOWERS | ULJM06390 |
| Dreamcast | [Shenmue II](https://giantbomb.com/wiki/Games/Shenmue_II) (Windows only for now) | シェンムーII | HDR-0164 |
| Dreamcast | [What's Shenmue](https://giantbomb.com/wiki/Games/Whats_Shenmue) | What's シェンムー 〜湯川(元)専務をさがせ〜 | 6107179 |
| Dreamcast | [Sakura Taisen](https://vndb.org/v952) | サクラ大戦 | HDR-0072 |
| Dreamcast | [Segagaga](https://giantbomb.com/wiki/Games/Segagaga) | セガガガ | HDR-0151 |
| Dreamcast | [Rent a Hero No.1](https://giantbomb.com/wiki/Games/Rent_A_Hero_No_1) | レンタヒーロー No.1 | HDR-0074 |
| Dreamcast | [Kita e. White Illumination](https://vndb.org/v1513) | 北へ。White Illumination | T14301M |
| Dreamcast | [July](https://vndb.org/v3976) | July | T35401M |
| Dreamcast | [Ayanami Raising Project](https://vndb.org/v1543) | 新世紀エヴァンゲリオン 綾波育成計画 | T46303M |
| Nintendo 3DS | [Shin Megami Tensei IV](https://giantbomb.com/wiki/Games/Shin_Megami_Tensei_IV) | 真・女神転生IV | 0004000000088A00 |
| Nintendo 3DS | [Professor Layton vs. Phoenix Wright: Ace Attorney](https://vndb.org/v15119) | レイトン教授VS逆転裁判 | 0004000000078B00 |
| Nintendo 3DS | [Phoenix Wright: Ace Attorney Trilogy](https://vndb.org/v711) | 逆転裁判123 成歩堂セレクション | 0004000000108800 |
| Nintendo DS | [Wish Room](https://vndb.org/v697) (Android) | ウィッシュルーム 天使の記憶 | AWIJ |
| Nintendo DS | [999: Nine Hours, Nine Persons, Nine Doors](https://vndb.org/v3112) (Android) | 極限脱出 9時間9人9の扉 | BSKJ |
| PS Vita | [Trails in the Sky FC Evolution](https://giantbomb.com/wiki/Games/The_Legend_of_Heroes_Trails_in_the_Sky) | 英雄伝説 空の軌跡 FC Evolution | PCSG00488 |
| PS Vita | [WHITE ALBUM 2: Shiawase no Mukougawa](https://vndb.org/v7771) | WHITE ALBUM 2 幸せの向こう側 | PCSG00249 |
| PS Vita | [Oretachi ni Tsubasa wa Nai](https://vndb.org/v1141) | 俺たちに翼はない | PCSG00299 |
| PS Vita | [Zero Escape: Virtue's Last Reward](https://vndb.org/v7809) | 極限脱出ADV 善人シボウデス | PCSG00020 |

</details>

See [Consoles and supported games](docs/supported-games.md) for emulator details and what each script reads, and [Adding a game](docs/adding-a-game.md) to add your own.

## Controller-first experience

Furoshiki is built to be used from a sofa or handheld with just a controller, and is now supported and tested on the **Steam Deck** alongside Windows, Linux, and Android. Library browsing, statistics, settings, in-game menus, dictionary popups, and Anki card creation all work without a keyboard or mouse (mouse and keyboard work everywhere too).

<p align="center"><img src="home/publish/media/shelf.gif" width="760" alt="Moving along the Furoshiki library on the desktop in two layouts: game spines that turn to show their covers under the pointer, then a ring of game cases"></p>

<p align="center"><sub>Two of the library's layouts on the desktop, Shelf Neo and Flow Neo.</sub></p>

On the desktop, tap `Select` in-game to start Lookup mode, which drops a cursor onto the first new word in the current line. Words already in Anki and the most common words are passed over, and you choose how common with *Frequency threshold for Lookup mode*. Step word by word with the D-pad, jump between new words with `LB`/`RB`, switch tabs (*Words*, *Grammar*, *Kanji*, *Names*) with `LT`/`RT`, send a card with `X` (with the line's audio) or `Y` (without), and advance dialogue with `A`.

<p align="center"><img src="home/publish/media/lookup-mode.gif" width="760" alt="Lookup mode with a controller in CLANNAD (PS2) on the desktop: in each new line the cursor goes straight to a rarer word, 気合いを入れる, 校門, HR, 切り替わる and ヘナヘナ, passing over the common words before it"></p>

<p align="center"><sub>Lookup mode in CLANNAD (PS2) on the desktop, going straight to the less common words in each line.</sub></p>

<p align="center"><img src="home/publish/media/controller-kanji.gif" width="760" alt="Controller reading mode on the desktop in CLANNAD (PS2), opening the Kanji tab for 常習犯 with RT, going into the popup, and stepping through 常, 習, and 犯 with the D-pad"></p>

<p align="center"><sub>Stepping through 常, 習, and 犯 on the <i>Kanji</i> tab with the D-pad (using imported kanji dictionaries including KANJIDIC).</sub></p>

See [Reading, popups, and controller controls](docs/reading.md) for the full button map, keyboard shortcuts, and customisation options.

## Backlog

Furoshiki keeps a searchable session **Backlog** of every line read (from game scripts, PC hooks, or OCR) with timestamps, speaker names when available, and captured line audio. Open it anytime in-game (`Ctrl+H`, the in-game menu, or a controller shortcut) or from a game's detail page.

- **Look up and mine past lines:** Step through earlier dialogue with a controller or mouse, open the same inline dictionary popup on any word, and send Anki cards (including multi-line cards) even after advancing past the screen.
- **Replay line audio:** Press `Start` on any line to replay its recorded audio.
- **Clean up reading statistics:** Each line shows whether it is **Counted** or **Uncounted** toward your character total. Toggle individual lines with `Y` (for example, punctuation-only lines or repeated prompts) or clear duplicate lines in one press with `Select`.

<p align="center"><img src="home/publish/media/backlog.jpg" width="760" alt="Furoshiki Backlog overlay over Danganronpa V3 showing timestamped lines with Counted and Uncounted badges, an inline dictionary popup for 今 with controller prompts, and footer controls for Look up, Replay, Uncount, Clear duplicates, and Close"></p>

<p align="center"><sub>The in-game Backlog overlay showing timestamped lines, Counted/Uncounted badges, and an inline dictionary popup with controller controls.</sub></p>

## Steam Deck

Furoshiki is supported and tested on the **Steam Deck** (SteamOS 3) with a dedicated portable package (`Furoshiki-0.6.5-steamdeck.tar.gz`) that installs into Steam's Game Mode with custom artwork, requires no root password, and leaves SteamOS untouched.

- **Native back grips and trackpads:** Leave Steam's controller layout at default. Furoshiki reads `L4`/`L5`/`R4`/`R5` directly (Pause game, Pause stats, Game menu, Backlog) and drives the right trackpad as a pointer (with haptics) and the left trackpad for scrolling.
- **60 fps GPU popup & background Anki:** Popups are GPU-accelerated on the Deck, and Anki (with AnkiConnect) can auto-launch in the background during Game Mode and sync on exit.

<p align="center"><img src="home/publish/media/deck-shelf-stats-settings.gif" width="760" alt="Browsing the Furoshiki library shelf, Statistics dashboard, and Settings on the Steam Deck"></p>

<p align="center"><sub>Browsing the Library shelf (Kanon on PS2), Statistics, and Settings on the Steam Deck.</sub></p>

<p align="center"><img src="home/publish/media/deck-lookup-backlog.gif" width="760" alt="In-game dictionary lookup and Backlog on the Steam Deck while playing Kanon (PS2)"></p>

<p align="center"><sub>In-game word lookup and Backlog in Kanon (PS2) on the Steam Deck.</sub></p>

See the full [Steam Deck setup guide](docs/steam-deck.md) for installation, AnkiConnect in Game Mode, controls, SD card folders, and launch options.

## Android dual-screen, OCR, and GameNative

On Android, Furoshiki supports touch, controllers, and dual-screen handhelds such as the AYN Thor. The top display runs your library and game while the lower display shows game details, acts as a trackpad or lower-screen text panel in-game, and holds thumb controls for menus, statistics, and settings.

<p align="center"><img src="home/publish/media/thor-shelf.jpg" width="620" alt="Furoshiki's library on the AYN Thor: the PS1 games' spines and Twilight Syndrome: Search's case on the top display, its cover, figures and last line on the lower display"></p>

<p align="center"><sub>Library on the AYN Thor: games on the top display, cover, stats, and last line on the lower display (the ふ mark shows games with a script).</sub></p>

<p align="center"><img src="home/publish/media/thor-popup.jpg" width="620" alt="撮影 looked up in STEINS;GATE (PSP) on the AYN Thor: the popup at 80% opacity over the blurred game, the lower display as the trackpad"></p>

<p align="center"><sub>Looking up 撮影 over STEINS;GATE (PSP) on the AYN Thor using the lower display as a trackpad, with <code>L1</code>/<code>R1</code> switching tabs.</sub></p>

<p align="center"><img src="home/publish/media/thor-popup-kanji.jpg" width="620" alt="The Kanji tab for 撮 in STEINS;GATE (PSP) on the AYN Thor, from 旺文社漢字典"></p>

<p align="center"><img src="home/publish/media/thor-menu.jpg" width="620" alt="The game menu over STEINS;GATE (PSP) on the AYN Thor, with the lower display's keys"></p>

For games without a script, **on-device OCR** (`meikiocr`, plus optional Google Lens) works out of the box on Android with no extra download. Furoshiki also integrates with [GameNative](https://github.com/utkarshdalal/GameNative) (and any other Android app) so you can launch Windows/Steam games on Android and read them with screen-capture OCR.

<p align="center"><img src="home/publish/media/thor-ocr.jpg" width="480" alt="PARANORMASIGHT on the AYN Thor read with on-device OCR: お目にかかります looked up on the Grammar tab over the game, the lower display as the trackpad"></p>

<p align="center"><img src="home/publish/media/thor-gamenative.jpg" width="620" alt="GameNative PC games shelf on the AYN Thor"></p>

<p align="center"><sub>On-device OCR (PARANORMASIGHT) and GameNative PC games on the AYN Thor (glasses mark titles with OCR configured).</sub></p>

See [Android, dual-screen, OCR, and GameNative](docs/android.md) for text panel mode, GameNative setup, and Android controls.

## Reading statistics across devices

The **Statistics** tab tracks your reading history across every title: daily, weekly, monthly, and yearly character goals (set with an inline soroban abacus), reading streaks, pace, a milestone ruler, a 52-week daily dot heatmap, and a per-period breakdown across *Week*, *Month*, *Year*, and *All time*.

Statistics are stored as per-device JSON files (`<device-id>.json`, plus `goals.json`) in a folder you can point at [Syncthing](https://syncthing.net/), a network share, or a cloud folder under **Settings › About › Statistics folder**. Because each device writes only its own file and reads the others, your Windows, Linux, and Android reading totals combine cleanly with no merge conflicts.

<p align="center"><img src="home/publish/media/statistics.png" width="760" alt="Furoshiki Statistics tab on the desktop in the Nocturne theme showing yearly and daily character goals, streak, reading pace, milestone ruler, 52-week dot heatmap, characters arc, and peak days"></p>

<p align="center"><sub>The Statistics tab on the desktop in the Nocturne theme (sample reading history).</sub></p>

<p align="center"><img src="home/publish/media/statistics-soroban.gif" width="760" alt="Setting the daily character goal on the inline soroban abacus in the Statistics tab on the desktop in the Kon theme, sliding beads from 10.5K down to 9K"></p>

<p align="center"><sub>Setting a character goal on the inline soroban abacus on the desktop.</sub></p>

<p align="center"><img src="home/publish/media/thor-statistics.jpg" width="620" alt="Furoshiki's Statistics on the AYN Thor: figures and the year of days on the top display, the period and goal keys on the lower display"></p>

<p align="center"><sub>Statistics on the AYN Thor with period and goal controls on the lower display.</sub></p>

## Documentation

| Guide | What it covers |
| --- | --- |
| [Setup and installation](docs/setup.md) | Downloads, dependencies, Windows/Linux/Android setup, BIOS folders, dictionary import, and Syncthing statistics sharing |
| [Steam Deck setup guide](docs/steam-deck.md) | Portable SteamOS install, Game Mode artwork, back grips, trackpads, background AnkiConnect, and launch options |
| [Consoles and supported games](docs/supported-games.md) | Built-in emulator cores and the full list of scripted games by console |
| [Reading, popups, and controller controls](docs/reading.md) | Dictionary lookups, VNDB character names, Anki cards, backlog, keyboard shortcuts, and full controller reading bindings |
| [Offline word audio](docs/word-audio.md) | Setting up local Japanese word audio (`android.db` or `entries.db`) from Anki's Local Audio Server add-on on desktop and Android |
| [Desktop features, OCR, themes, and settings](docs/desktop.md) | Windows PC game hooks, OCR helper (`meikiocr`, OneOCR, Chrome Screen AI, Google Lens), library themes, CRT filter, and Settings |
| [Android, dual-screen, OCR, and GameNative](docs/android.md) | Touch/controller play, AYN Thor trackpad & text panel modes, on-device OCR, and GameNative integration |
| [Adding a game](docs/adding-a-game.md) | Writing and verifying a new game script with a coding agent via `sommepo/furoshiki-scripts` |
| [Building from source](docs/building.md) | Repository layout, submodules, and Linux/Windows/Android build scripts |

## Help and licence

Report bugs or ask questions in [Issues](../../issues). Please do not report Furoshiki issues to upstream emulator projects. Furoshiki is not affiliated with them, or with Sony, Sega, or Nintendo.

Furoshiki and its cores are free software under the [GNU General Public License, version 3](COPYING) (also included in `home/`, `cores/`, and `shared/`). Each bundled emulator retains its own licence and notices in its folder; see [NOTICES.md](NOTICES.md) for full attributions, [titles/LICENSE](titles/LICENSE) for VNDB character name data (ODbL), and each script's header for [0xDC00's Agent](https://github.com/0xDC00/scripts) and [LunaHook](https://github.com/HIllya51/LunaTranslator) credits.
