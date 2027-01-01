<h1 align="center"><picture><source media="(prefers-color-scheme: dark)" srcset="home/publish/media/logo-dark.svg"><img src="home/publish/media/logo.svg" width="320" alt="Furoshiki"></picture></h1>

<p align="center">
<a href="../../releases/latest"><img src="https://img.shields.io/github/v/release/sommepo/furoshiki?label=release&color=e05d44" alt="Latest release"></a>
<a href="COPYING"><img src="https://img.shields.io/github/license/sommepo/furoshiki?label=license&color=dfb317" alt="License"></a>
</p>

<p align="center"><b>Play Japanese console and PC games with built-in dictionary popups and Anki cards, on Windows, Linux, Steam Deck, and Android.</b><br>
Point, tap, or use a controller to look up words on screen and send cards with screenshots and audio straight to Anki.</p>

<p align="center"><img src="home/publish/media/devices.gif" width="760" alt=""></p>

## Download (0.9.1)

| Platform | File | Notes |
| --- | --- | --- |
| **Windows 10/11 (64-bit)** | [Furoshiki-0.9.1-windows.zip](../../releases/download/v0.9.1/Furoshiki-0.9.1-windows.zip) | Unzip and run `Furoshiki.exe`, or use [Scoop](#scoop-windows). |
| **Android 11+ (arm64)** | [Furoshiki-0.9.1-android.apk](../../releases/download/v0.9.1/Furoshiki-0.9.1-android.apk) | Open the APK to install it. Later updates install in the app. |
| **Steam Deck (SteamOS 3)** | [Furoshiki-0.9.1-steamdeck.tar.gz](../../releases/download/v0.9.1/Furoshiki-0.9.1-steamdeck.tar.gz) | Extract in Desktop Mode, run `install.sh`. |
| **Linux (64-bit)** | [Furoshiki-0.9.1-linux.tar.gz](../../releases/download/v0.9.1/Furoshiki-0.9.1-linux.tar.gz) | Extract and run `Furoshiki/reader-home`. |

[All releases](../../releases). To update, open **Settings › About › Check for updates**. Android installs the update in the app, and Windows and Linux open the download page.

### Scoop (Windows)

With [Scoop](https://scoop.sh), run these once:

```powershell
scoop install git
scoop bucket add furoshiki https://github.com/sommepo/scoop-furoshiki
scoop install furoshiki/furoshiki
```

To update later, run `scoop update furoshiki`. Your settings, dictionaries and saves are kept outside Scoop's folder.

## What you need

- **Your own games:** No games are included. Bring your own Japanese console dumps or installed Windows visual novels.
- **BIOS or firmware** for PlayStation, PS2, PS Vita, and some older PC-98 games. PSP, Dreamcast, DS, decrypted 3DS games, most PC-98 games, and PC engines need none.
- **A dictionary:** Setup offers free Yomitan dictionaries (JMdict, KANJIDIC, and Jiten; about 24 MB), or you can import your own `.zip` files.
- **Anki (optional):** Needed only for making cards (Anki with [AnkiConnect](https://ankiweb.net/shared/info/2055492159), or [AnkiDroid](https://github.com/ankidroid/Anki-Android)).

## Getting started

1. Download and start Furoshiki.
2. In first-run **Setup**, point Furoshiki at your game folders.
3. Download the **cores** (emulators and game engines) your games need.
4. Download the recommended dictionaries or import your own Yomitan `.zip` files.
5. Open a game and hover, tap, or press `Select` on a controller to look up your first word.

See [Setup and installation](docs/setup.md) for BIOS folders and what Windows needs.

## What it does

### Downloadable cores and PC engines

Furoshiki ships without bundled emulators. Download, update, roll back, or remove each **core** under **Settings › Cores** without touching your saves. Console cores cover PlayStation, PS2, PSP, Dreamcast, 3DS, PS Vita, Nintendo DS, and NEC PC-98 (experimental). **System 4**, **BGI**, **Lucifen**, **NScripter**, and **Siglus** (experimental) cores play supported Windows visual novels (such as Sengoku Rance, Subarashiki Hibi, and Tsukihime) on desktop and Android. See [Cores and PC engine games](docs/cores.md).

<p align="center"><img src="home/publish/media/cores.jpg" width="760" alt="Settings › Cores on the desktop in the Paper theme listing console and PC engine cores with their versions, sizes, library counts, and install or update controls"></p>

### Lookups and popups

Small Lua **game scripts** read dialogue, speakers, furigana, and choices straight from game memory, paired with [VNDB](https://vndb.org) character cards with profiles and voice actors. Read with mouse, touch, or a controller. Change how the popup looks in the **Popup editor**. On desktop, you can replay the current line's voice with a shortcut. Some visual novels also have step-by-step guides from [VN Guide](https://github.com/kanjieater/VN-Guide). See [Reading, popups, and controller controls](docs/reading.md).

<p align="center"><img src="home/publish/media/popup-names.jpg" width="760" alt="The popup's Names tab for まゆり in Steins;Gate 0 (PS Vita) on the desktop, showing the full name 椎名 まゆり, role, nicknames, and an open profile listing birthday, age, height, blood type, and voice actor 花澤 香菜 with their other games"></p>

### Lookup mode: reading with a controller

Tap `Select` in a game to look up words with just a controller. The D-pad moves word by word, and `LB` / `RB` jump to the next word that isn't in Anki. Without leaving the popup, you can see how a conjugated word is built, look up words inside a definition, change which characters are selected, and make a card. See the [Lookup mode guide](docs/reading.md#lookup-mode) for all buttons and settings.

<p align="center"><img src="home/publish/media/lookup-mode-popup.gif" width="760" alt="Lookup mode in CHAOS;CHILD with a controller: the popup for 擦り切らしていた explains its inflections, a word inside the definition is looked up, and the selection is changed to 切らしていた"></p>

### Anki cards and Lookup records

Make cards in one press with the sentence, definition, screenshot, line audio, and [offline word audio](docs/word-audio.md). Set decks or tags per console or game, undo the last card, and save cards while Anki is closed so they send when it opens. Review words you've looked up repeatedly without a card in **Settings › Anki › Lookup records**. You can preview a card in your own note type, and format each field (bold, italic, underline, or highlight). On Windows and Linux, you can also add **scene links** that open the game at a card's line. See [Anki cards and Lookup records](docs/anki.md).

### Backlog, reading logs, and condensed audio

The **Backlog** keeps every line you've read. Search it, look up words in earlier lines, hear a line again, or make a card from it. On desktop, you can also star lines, show only lines with new words, export lines as text or CSV, and open the Backlog from a game's page after you quit.

<p align="center"><img src="home/publish/media/backlog.jpg" width="760" alt="Furoshiki Backlog overlay over Danganronpa V3 showing timestamped lines with Counted and Uncounted badges, an inline dictionary popup for 今 with controller prompts, and footer controls for Look up, Replay, Uncount, Clear duplicates, and Close"></p>

On desktop, you can save what you read in a session:

- **Reading log:** a page for your browser with the session's lines in vertical text, pictures of the scenes, and the sound of each line. Dictionary extensions such as Yomitan work on it while Furoshiki is running.
- **Condensed audio:** one audio file with only the voiced lines and timed text, for listening again later.

See [Backlog](docs/reading.md#backlog) and [After a session](docs/reading.md#after-a-session-desktop).

<p align="center"><img src="home/publish/media/reading-log.jpg" width="760" alt="A reading log of Tsukihime in a browser with a light background: vertical text from right to left beside a picture of Aoko in the meadow, with readings on words that were looked up and a small circle above each line that has sound"></p>

### Games without a script

Unscripted console games can be read with built-in local **OCR** (optical character recognition) on Windows, Linux, and Android. For PC games on Windows and Linux, **Add game** uses a known **text hook** (a tool that reads text from a running game's memory) if there is one. Otherwise, start with OCR right away or test LunaHook. **Clean up** removes tags, labels, and repeated characters from hooked text. On Android, Furoshiki can launch Windows games through [GameNative](https://github.com/utkarshdalal/GameNative) and read them, or any other app, with OCR. See [Desktop features](docs/desktop.md) and [Android](docs/android.md).

### Steam Deck and Android handhelds

The Steam Deck build adds itself to Game Mode, reads `L4`/`L5`/`R4`/`R5` and both trackpads directly, and can manage Anki in the background. On dual-screen Android handhelds like the AYN Thor, the upper screen is for looking and the lower screen is for touching across the library, Statistics, Settings, and games. In a game, the lower screen has a trackpad, reading figures, controls, and the current line, where you can tap words to look them up and add cards to Anki. Furoshiki can also act as the device's home app (off by default). See [Steam Deck](docs/steam-deck.md) and [Android](docs/android.md).

<p align="center"><img src="home/publish/media/thor-shelf.jpg" width="620" alt="Furoshiki library on the AYN Thor: the upper screen shows PS Vita game spines with the CHAOS;CHILD case turned to the front, and the lower screen shows its cover, reading statistics, summary, and Continue button"></p>

<p align="center"><img src="home/publish/media/thor-popup.jpg" width="620" alt="Dictionary popup for 世莉架 in CHAOS;CHILD (PS Vita) on the AYN Thor: the upper screen shows the game with her name highlighted, and the lower screen shows the popup above the current line, with the reading せりか, a description, Add to Anki buttons, and an open profile listing voice actor 上坂すみれ, birthday, age, and height"></p>

### Reading statistics

Track characters read, speed, streaks, daily to yearly goals, and a 52-week heatmap in **Statistics**. Point **Settings › Statistics › Statistics folder** at any synced folder (such as [Syncthing](https://syncthing.net/)) to combine totals across devices. On Windows and Linux, you can also export your statistics as CSV or JSON, and connect a [Jiten](https://jiten.moe) account to set a game's status and send your character counts. See [Sharing statistics](docs/setup.md#sharing-statistics-across-devices).

<p align="center"><img src="home/publish/media/statistics.png" width="760" alt="Reading statistics tab on desktop"></p>

## Supported games

Furoshiki has game scripts for **146 Japanese games** across 7 consoles and 5 visual novel engines. **PC-98** games don't need individual scripts: one script reads any game that uses the PC-98's built-in font. **BGI**, **Lucifen**, **NScripter**, **Siglus**, and **System 4** (games from about 2003 to 2006) each have one script for the whole engine. These scripts may read other games too, though only the listed ones have been tested. Games without a script can be read with [OCR or a text hook](#games-without-a-script). Scripts install inside the app under **Settings › Game scripts** from [sommepo/furoshiki-scripts](https://github.com/sommepo/furoshiki-scripts).

<p align="center"><a href="home/publish/media/supported-games.png"><img src="home/publish/media/supported-games.png" width="760" alt="Every supported game in Furoshiki grouped by console, with Japanese and English titles in white on dark blue"></a></p>

<details>
<summary><b>Supported games (146 games across 7 consoles and 5 visual novel engines)</b></summary>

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
| PlayStation 2 | [Fate/stay night \[Realta Nua\]](https://vndb.org/v11) | Fate/stay night [Realta Nua] | SLPM-66512, SLPM-66513 |
| PlayStation 2 | [Higurashi no Naku Koro ni Matsuri](https://vndb.org/v31157) | ひぐらしのなく頃に祭 カケラ遊び | SLPM-66913 |
| PlayStation 2 | [Amagami](https://vndb.org/v1281) | アマガミ | SLPS-25918 |
| PlayStation 2 | [EVE burst error PLUS](https://vndb.org/v147) | EVE burst error PLUS | SLPM-65320, SLPM-65319 |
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
| PlayStation 2 | [Aoi Shiro](https://vndb.org/v710) | アオイシロ | SLPM-66959 |
| PlayStation 2 | [Ar tonelico: Melody of Elemia](https://vndb.org/v700) | アルトネリコ 世界の終わりで詩い続ける少女 | SLPS-25604 |
| PlayStation 2 | [Ayakashibito: Gen'you Ibunroku](https://vndb.org/v646) | あやかしびと －幻妖異聞録－ | SLPM-66491 |
| PlayStation 2 | [Canvas ~Sepia-iro no Motif~](https://vndb.org/v175) | Canvas ～セピア色のモチーフ～ | SLPS-25223 |
| PlayStation 2 | [Canvas 2 ~Niji-iro no Sketch~](https://vndb.org/v174) | Canvas2 ～虹色のスケッチ～ | SLPM-66264 |
| PlayStation 2 | [Cartagra - Tamashii no Kunou](https://vndb.org/v515) | カルタグラ～魂ノ苦悩～ | SLPM-66231 |
| PlayStation 2 | [Cross Channel: To All People](https://vndb.org/v66) | CROSS†CHANNEL ～To all people～ | SLPM-65547 |
| PlayStation 2 | [Duel Savior Destiny](https://vndb.org/v309) | DUEL SAVIOR DESTINY | SLPM-66139 |
| PlayStation 2 | [ef - a fairy tale of the two.](https://vndb.org/v88) | ef - a fairy tale of the two. | SLPM-55241 |
| PlayStation 2 | [Eien no Aselia: Kono Daichi no Hate de](https://vndb.org/v74) | 永遠のアセリア －この大地の果てで－ | SLPS-25468 |
| PlayStation 2 | [H2O+: Footprints in the Sand](https://vndb.org/v473) | H2O+ -FOOTPRINTS IN THE SAND- | SLPM-66921 |
| PlayStation 2 | [Hakuouki: Shinsengumi Kitan](https://vndb.org/v1715) | 薄桜鬼 新選組奇譚 | SLPM-55064 |
| PlayStation 2 | [Himawari: Pebble in the Sky](https://vndb.org/v210) | ひまわり -Pebble in the Sky- | SLPM-55245 |
| PlayStation 2 | [I/O](https://vndb.org/v96) | I/O | SLPM-66272 |
| PlayStation 2 | [Kira Kira: Rock 'N' Roll Show](https://vndb.org/v414) | キラ☆キラ ～Rock'n'Roll Show～ | SLPM-55132 |
| PlayStation 2 | [Koihime Musou](https://vndb.org/v369) | 恋姫†夢想 ～ドキッ★乙女だらけの三国志演義～ | SLPM-55068 |
| PlayStation 2 | [Little Busters! Converted Edition](https://vndb.org/v5) | リトルバスターズ！ Converted Edition | SLPM-55203 |
| PlayStation 2 | [Otome wa Boku ni Koishiteru](https://vndb.org/v195) | 乙女はお姉さまに恋してる | SLPM-66165 |
| PlayStation 2 | [Phantom of Inferno](https://vndb.org/v45) | Phantom -PHANTOM OF INFERNO- | SLPM-65204 |
| PlayStation 2 | [Planetarian: Chiisa na Hoshi no Yume](https://vndb.org/v34) | planetarian ～ちいさなほしのゆめ～ | SLPM-66472 |
| PlayStation 2 | [Quartett! The Stage of Love](https://vndb.org/v82) | Quartett! ～THE STAGE OF LOVE～ | SLPM-65986 |
| PlayStation 2 | [Rumbling Hearts](https://vndb.org/v94) | 君が望む永遠 ～Rumbling hearts～ | SLPM-65155 |
| PlayStation 2 | [School Days L×H](https://vndb.org/v14) | School Days L×H | SLPM-67015 |
| PlayStation 2 | [Shoujo Mahou Gaku Littlewitch Romanesque](https://vndb.org/v575) | 少女魔法学 リトルウィッチロマネスク ～アリアとカヤと黒の塔～ | SLPM-66633 |
| PlayStation 2 | [SHUFFLE! ON THE STAGE](https://vndb.org/v28) | SHUFFLE! ON THE STAGE | SLPM-66134 |
| PlayStation 2 | [Soul Link Extension](https://vndb.org/v617) | Soul Link EXTENSION | SLPM-66437 |
| PlayStation 2 | Super Robot Taisen: Original Generations | スーパーロボット大戦OG ORIGINAL GENERATIONS | SLPS-25733 |
| PlayStation 2 | [Togainu no Chi: True Blood](https://vndb.org/v434) | 咎狗の血 True Blood | SLPM-66856 |
| PlayStation 2 | [ToHeart](https://vndb.org/v30616) | ToHeart | SLPS-25412 |
| PlayStation 2 | [ToHeart2](https://vndb.org/v20) | ToHeart2 | SLPS-25414 |
| PlayStation 2 | [Tomoyo After ~It's a Wonderful Life~ CS Edition](https://vndb.org/v12) | 智代アフター ～It's a Wonderful Life～ CS Edition | SLPM-66611 |
| PlayStation 2 | [Wind -a breath of heart-](https://vndb.org/v35) | Wind -a breath of heart- | SLPM-65464 |
| PlayStation 2 | [Demonbane](https://vndb.org/v231) | 機神咆吼デモンベイン | SLPM-65491 |
| PlayStation 2 | Fate/unlimited codes | フェイト/アンリミテッドコード | SLPM-55108 |
| PlayStation 2 | [Neon Genesis Evangelion: Girlfriend of Steel 2nd](https://vndb.org/v1357) | 新世紀エヴァンゲリオン 鋼鉄のガールフレンド2nd | SLPM-65867 |
| PlayStation 2 | [Kuon no Kizuna Sairinshou](https://vndb.org/v2773) | 久遠の絆 再臨詔 | SLPS-25136 |
| PlayStation 2 | [Secret of Evangelion](https://vndb.org/v45095) | シークレット オブ エヴァンゲリオン | SLPM-66569 |
| PlayStation 2 | [Sengoku Hime](https://vndb.org/v1120) | 戦極姫 ～戦乱に舞う乙女達～ | SLPM-55225 |
| PSP | [Steins;Gate](https://vndb.org/v2002) | STEINS;GATE | ULJM05887 |
| PSP | [Chaos;Head Love Chu Chu!](https://vndb.org/v3091) | CHAOS;HEAD らぶChu☆Chu! | ULJM05821 |
| PSP | [428: Shibuya Scramble](https://vndb.org/v1299) | 428 ～封鎖された渋谷で～ | ULJS00219 |
| PSP | [Danganronpa](https://vndb.org/v7014) | ダンガンロンパ 希望の学園と絶望の高校生 | NPJH50372 |
| PSP | [Trails in the Sky FC](https://giantbomb.com/wiki/Games/The_Legend_of_Heroes_Trails_in_the_Sky) | 英雄伝説 空の軌跡FC | ULJM05170 |
| PSP | [Tokimeki Memorial Forever with You](https://vndb.org/v19) | ときめきメモリアル forever with you | ULJM05078 |
| PSP | [Grisaia no Kajitsu](https://vndb.org/v5154) | グリザイアの果実 -LE FRUIT DE LA GRISAIA- | ULJM06232, ULJM06233 |
| PSP | [Da Capo Plus Situation](https://vndb.org/v264) | D.C.P.S. ～ダ・カーポ～ プラスシチュエーション | ULJM05718 |
| PSP | [Da Capo II Plus Situation](https://vndb.org/v266) | D.C.II P.S. ～ダ・カーポII～ プラスシチュエーション | ULJM05719 |
| PSP | [My Merry May with be](https://vndb.org/v3696) | My Merry May with be | ULJM05603 |
| PSP | [Dunamis 15](https://vndb.org/v7018) | DUNAMIS15 | ULJM06119 |
| PSP | [FLOWERS](https://vndb.org/v14267) | FLOWERS | ULJM06390 |
| PSP | [Corpse Party: Blood Covered Repeated Fear](https://vndb.org/v2632) | コープスパーティー ブラッドカバー リピーティッドフィアー | ULJM05704 |
| PSP | [Corpse Party: Book of Shadows](https://vndb.org/v7849) | コープスパーティー Book of Shadows | ULJM05909 |
| PSP | [Dies irae: Amantes amentes](https://vndb.org/v548) | Dies irae ～Amantes amentes～ | ULJM06107 |
| PSP | [Fate/EXTRA](https://vndb.org/v7602) | フェイト/エクストラ | NPJH50247 |
| PSP | Fate/tiger colosseum | フェイト/タイガーころしあむ | ULJM05266 |
| PSP | [Neon Genesis Evangelion: Girlfriend of Steel Special Edition Portable](https://vndb.org/v556) | 新世紀エヴァンゲリオン 鋼鉄のガールフレンド 特別編 ポータブル | ULJM05456 |
| PSP | Persona 2: Eternal Punishment | ペルソナ2 罰 | ULJM06081 |
| PSP | Persona 2: Innocent Sin | ペルソナ2 罪 | NPJH50329 |
| PSP | Shin Megami Tensei: Persona | ペルソナ | ULJM05422 |
| PSP | [Sengoku Hime 2](https://vndb.org/v3071) | 戦極姫2・嵐 ～百華、戦乱辰風の如く～ | ULJM05774 |
| PSP | [Sengoku Hime 3](https://vndb.org/v6763) | 戦極姫3 ～天下を切り裂く光と影～ | ULJM06004 |
| PSP | [Sengoku Hime 4](https://vndb.org/v11237) | 戦極姫4 ～争覇百計、花守る誓い～ | ULJM06330 |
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
| Nintendo 3DS | Fate/kaleid liner Prisma Illya | Fate/kaleid liner プリズマ☆イリヤ | 00040000000FA700 |
| Nintendo 3DS | Persona Q: Shadow of the Labyrinth | ペルソナQ シャドウ オブ ザ ラビリンス | 00040000000C3600 |
| Nintendo 3DS | Persona Q2: New Cinema Labyrinth | ペルソナQ2 ニュー シネマ ラビリンス | 00040000001CBE00 |
| Nintendo 3DS | [Zero Escape: Virtue's Last Reward](https://vndb.org/v7809) | 極限脱出ADV 善人シボウデス | 000400000005DE00 |
| Nintendo DS | [Wish Room](https://vndb.org/v697) | ウィッシュルーム 天使の記憶 | AWIJ |
| Nintendo DS | [999: Nine Hours, Nine Persons, Nine Doors](https://vndb.org/v3112) | 極限脱出 9時間9人9の扉 | BSKJ |
| PS Vita | [Trails in the Sky FC Evolution](https://giantbomb.com/wiki/Games/The_Legend_of_Heroes_Trails_in_the_Sky) | 英雄伝説 空の軌跡 FC Evolution | PCSG00488 |
| PS Vita | [WHITE ALBUM 2: Shiawase no Mukougawa](https://vndb.org/v7771) | WHITE ALBUM 2 幸せの向こう側 | PCSG00249 |
| PS Vita | [Oretachi ni Tsubasa wa Nai](https://vndb.org/v1141) | 俺たちに翼はない | PCSG00299 |
| PS Vita | [Zero Escape: Virtue's Last Reward](https://vndb.org/v7809) | 極限脱出ADV 善人シボウデス | PCSG00020 |
| PS Vita | [CHAOS;CHILD](https://vndb.org/v14018) | CHAOS;CHILD | PCSG00555 |
| PS Vita | [CHAOS;HEAD NOAH](https://vndb.org/v22505) | CHAOS;HEAD NOAH | PCSG00434 |
| PS Vita | [Danganronpa 1-2 Reload](https://vndb.org/v7014) | ダンガンロンパ１・２ Reload | PCSG00202 |
| PS Vita | [Rewrite](https://vndb.org/v751) | Rewrite | PCSG00414 |
| PS Vita | [STEINS;GATE 0](https://vndb.org/v17102) | STEINS;GATE 0 | PCSG00673 |
| PS Vita | [STEINS;GATE: Linear Bounded Phenogram](https://vndb.org/v11660) | STEINS;GATE 線形拘束のフェノグラム | PCSG00250 |
| PS Vita | [STEINS;GATE: My Darling's Embrace](https://vndb.org/v6618) | STEINS;GATE 比翼恋理のだーりん | PCSG00146 |
| PS Vita | [Tokeijikake no Ley Line](https://vndb.org/v10016) | 時計仕掛けのレイライン -陽炎に彷徨う魔女- | PCSG01015 |
| PS Vita | [Collar x Malice](https://vndb.org/v18160) | Collar×Malice | PCSG00866 |
| PS Vita | [Collar x Malice: Unlimited](https://vndb.org/v21789) | Collar×Malice -Unlimited- | PCSG01162 |
| PS Vita | [Fate/EXTELLA: The Umbral Star](https://vndb.org/v19119) | Fate/EXTELLA | PCSG00600 |
| PS Vita | [Fate/hollow ataraxia](https://vndb.org/v50) | Fate/hollow ataraxia | PCSG00386 |
| PS Vita | [Kajiri Kamui Kagura](https://vndb.org/v5844) | 神咒神威神楽 曙之光 | PCSG00172 |
| PS Vita | [Robotics;Notes Elite](https://vndb.org/v5883) | ROBOTICS;NOTES ELITE | PCSG00352 |
| PS Vita | [To Love Ru Darkness: True Princess](https://vndb.org/v18027) | To LOVEる-とらぶる- ダークネス トゥループリンセス | PCSG00689 |
| System 4 | [Rance 01: Quest for Hikari](https://vndb.org/v14022) | ランス01 光をもとめて | RANCE01 |
| System 4 | [Rance 02: The Rebellious Maidens](https://vndb.org/v18970) | ランス02 反逆の少女たち | RANCE02 |
| System 4 | [Rance VI: Collapse of Zeth](https://vndb.org/v2047) | ランス6 ゼス崩壊 | RANCE6 |
| System 4 | [Sengoku Rance](https://vndb.org/v487) | 戦国ランス | RANCE7 |
| BGI | [Subarashiki Hibi ~Furenzoku Sonzai~](https://vndb.org/v3144) | 素晴らしき日々～不連続存在～ (10th Anniversary) | SUBARASHIKIHIBI10TH |
| BGI | [Sakura no Uta -Sakura no Mori no Ue o Mau-](https://vndb.org/v562) | サクラノ詩－櫻の森の上を舞う－ | SAKURANOUTA |
| BGI | [Ao no Kanata no Four Rhythm](https://vndb.org/v12849) (experimental) | 蒼の彼方のフォーリズム | AONOKANATANOFOURRHYTHM |
| Lucifen | [Oretachi ni Tsubasa wa Nai](https://vndb.org/v1141) | 俺たちに翼はない | ORE_TUBA |
| NScripter | [Tsukihime](https://vndb.org/v7) | 月姫 (Tsuki-Bako set) | NS_DD3BC5CF |
| NScripter | [Kagetsu Tohya](https://vndb.org/v47) | 歌月十夜 (Tsuki-Bako set) | NS_538C7F8B |
| NScripter | [Narcissu](https://vndb.org/v10) | ナルキッソス | NANA24W_7195515A |
| NScripter | [Narcissu -Side 2nd-](https://vndb.org/v70) | ナルキッソス -SIDE 2nd- | NANA25W_C96A9948 |
| NScripter | [Kanwa Tsukihime](https://vndb.org/v49) | 閑話月姫 (Tsuki-Bako set) | NS_28F7FA67 |
| NScripter | [Umineko When They Cry](https://vndb.org/v24) | うみねこのなく頃に (2019 trial) | NS_76C8204F |
| Siglus | [Tsuki no Kanata de Aimashou](https://vndb.org/v24803) | 月の彼方で逢いましょう (first-press disc edition) | SIGLUS_A2CA8989 |
| Siglus | [Tsuki no Kanata de Aimashou](https://vndb.org/v24803) | 月の彼方で逢いましょう (free trial) | SIGLUS_68EEB1A2 |

</details>

See [Consoles and supported games](docs/supported-games.md) for the cores on each platform, and [Adding a game](docs/adding-a-game.md) to add your own.

## Guides

| Guide | Covers |
| --- | --- |
| [Setup and installation](docs/setup.md) | Downloads, Scoop, BIOS folders, dictionaries, shared stats, logs |
| [Cores and PC engine games](docs/cores.md) | **Settings › Cores** and System 4 / BGI / Lucifen / NScripter / Siglus PC games |
| [Consoles and supported games](docs/supported-games.md) | Cores by platform, and what the scripts read |
| [Reading, popups, and controller controls](docs/reading.md) | Lookups, character names, backlog, reading logs, condensed audio, guides, shortcuts, Lookup mode |
| [Anki cards and Lookup records](docs/anki.md) | AnkiConnect/AnkiDroid, fields, per-game decks, pending cards, undo, scene links, Lookup records |
| [Game saves and save states](docs/saves.md) | Save folders, 3DS saves, keeping saves on Android, save states |
| [Offline word audio](docs/word-audio.md) | Local Japanese word audio from Anki's Local Audio Server |
| [Desktop features, OCR, themes, and settings](docs/desktop.md) | PC hooks, OCR, search, Locate, themes, CRT filter, Popup editor |
| [Android, dual-screen, OCR, and GameNative](docs/android.md) | Touch/controller play, two screens, home app, OCR, GameNative |
| [Steam Deck setup guide](docs/steam-deck.md) | SteamOS install, grips, trackpads, background Anki, launch options |
| [Adding a game](docs/adding-a-game.md) | Writing a game script with a coding agent |
| [Building from source](docs/building.md) | Repo layout, submodules, build scripts |

## Help and licence

Report bugs or ask questions in [Issues](../../issues). Please don't report Furoshiki issues to upstream emulator projects. Furoshiki isn't affiliated with them, or with Sony, Sega, or Nintendo.

Furoshiki is free software under the [GNU General Public License, version 3](COPYING) (also in `home/`, `cores/`, and `shared/`). Each core is a separate download with its own licence and notices: console cores under GPL v3, System 4 (`xsystem4`) under GPL v2 or later, and BGI (`OpenBGI`) under GPL v2 only. The Lucifen core is under GPL v3 (its engine is MIT or Apache-2.0), and so are the NScripter core (its engines are GPL v2 or later), the Siglus core (`siglus_rs` is MPL-2.0), and the PC-98 core (Neko Project II kai is MIT, with GPL and BSD parts). See [NOTICES.md](NOTICES.md), [titles/LICENSE](titles/LICENSE) for VNDB character data (ODbL), and script headers for [0xDC00's Agent](https://github.com/0xDC00/scripts) and [LunaHook](https://github.com/HIllya51/LunaTranslator) credits.

## Acknowledgements

Thank you to the projects and contributors behind the tools that inspired and power Furoshiki:

- [GameSentenceMiner](https://github.com/bpwhelan/GameSentenceMiner) and [Kimochi](https://github.com/hamstu/kimochi) for language learning and sentence mining from games.
- [Hoshi Reader](https://github.com/Manhhao/Hoshi-Reader), [Hoshi Reader Android](https://github.com/HuangAntimony/Hoshi-Reader-Android), and [Hachidori](https://github.com/bee-san/hachidori) for Japanese reading, lookups, and progress tracking.
- [Jiten](https://jiten.moe/) for name dictionaries and API data.
- [Yomitan](https://github.com/yomidevs/yomitan) for its dictionary format and popup lookups.
- [Anki](https://github.com/ankitects/anki), [AnkiDroid](https://github.com/ankidroid/Anki-Android), and [AnkiConnect](https://ankiweb.net/shared/info/2055492159) for cross-device cards.
- [RetroArch](https://github.com/libretro/RetroArch) for the multi-core interface model.
- [GameNative](https://github.com/utkarshdalal/GameNative) for running Windows games on Android.
- [Agent](https://github.com/0xDC00/scripts) and [LunaHook](https://github.com/HIllya51/LunaTranslator) for game text extraction.
- [meikiocr](https://github.com/rtr46/meikiocr), [vita-vn-ocr](https://github.com/bee-san/vita-vn-ocr) (VOCR6), Microsoft OneOCR, Chrome Screen AI, and Google Lens for OCR.
- [VNDB](https://vndb.org/) for character data.
- [VN Guide](https://github.com/kanjieater/VN-Guide) for visual novel guides.
- The developers of the emulators and engines Furoshiki builds on, including [xsystem4](https://github.com/nunuhara/xsystem4), [OpenBGI](https://github.com/Cytlan/openbgi), [shinki-emu-lucifen](https://github.com/Project-Shinkirou/shinki-emu-lucifen), [OnscripterYuri](https://github.com/YuriSizuku/OnscripterYuri), [Neko Project II kai](https://github.com/libretro/NP2kai), [Ponscripter](https://github.com/07th-mod/ponscripter-fork), and [siglus_rs](https://github.com/xmoezzz/siglus_rs).
