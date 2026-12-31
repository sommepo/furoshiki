# Consoles and supported games

[Back to README](../README.md)

## Consoles and engines

| Console or engine | Core made from | Windows & Linux | Android |
| --- | --- | --- | --- |
| PlayStation | [DuckStation](https://github.com/stenzek/duckstation) | Yes | Yes |
| PlayStation 2 | [PCSX2](https://github.com/PCSX2/pcsx2) ([ARMSX2](https://github.com/ARMSX2/ARMSX2) on Android) | Yes | Yes |
| PSP | [PPSSPP](https://github.com/hrydgard/ppsspp) | Yes | Yes |
| Dreamcast | [Flycast](https://github.com/flyinghead/flycast) | Yes | Yes |
| Nintendo 3DS | [Azahar](https://github.com/azahar-emu/azahar) | Yes | Yes |
| PS Vita | [Vita3K](https://github.com/Vita3K/Vita3K) | Yes | Yes |
| Nintendo DS | [melonDS](https://github.com/melonDS-emu/melonDS) | Yes | Yes |
| NEC PC-98 (experimental) | [Neko Project II kai](https://github.com/libretro/NP2kai) | Yes | Yes |
| System 4 (AliceSoft) | [xsystem4](https://github.com/nunuhara/xsystem4) | Yes | Yes |
| BGI (Ethornell) | [OpenBGI](https://github.com/Cytlan/openbgi) | Yes | Yes |
| Lucifen | [shinki-emu-lucifen](https://github.com/Project-Shinkirou/shinki-emu-lucifen) | Yes | Yes |
| NScripter | [OnscripterYuri](https://github.com/YuriSizuku/OnscripterYuri) and [Ponscripter](https://github.com/07th-mod/ponscripter-fork) | Yes | Yes |
| Siglus (experimental) | [siglus_rs](https://github.com/xmoezzz/siglus_rs) | Yes | Yes |

Each emulator or game engine is a downloadable **core** (similar to RetroArch). Furoshiki ships without cores, and you download the ones you need from **Settings › Cores**. During Setup it offers the cores for the games in your folders with their download sizes, and starting a game whose core isn't installed offers to open **Settings › Cores**. You can update, roll back, or remove each core on its own, or install one from a local `.zip` file (*From file…*). Core and video settings can be set globally, per console, or per game.

The System 4, BGI, Lucifen, NScripter, and Siglus cores play Windows visual novels from their installed game files. If a game came as a disc image or installer, install or unpack it first.

## Supported games (146 games)

Each game script is a small Lua file targeting a specific Japanese release (check the ID below). All scripts live in [sommepo/furoshiki-scripts](https://github.com/sommepo/furoshiki-scripts), organized by console and game. Furoshiki downloads and verifies them automatically under **Settings › Game scripts**, and new games can be added by pull request using a coding agent (see [Adding a game](adding-a-game.md)).

<details><summary><b>PlayStation</b> (11 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [Aconcagua](https://giantbomb.com/wiki/Games/Aconcagua) | アコンカグア | SCPS-10131, SCPS-10132 | Message windows |
| [Double Cast](https://vndb.org/v4355) | ダブルキャスト | SCPS-10053, SCPS-10054 | Film subtitles and choices |
| [Final Fantasy VII](https://giantbomb.com/wiki/Games/Final_Fantasy_VII) | ファイナルファンタジーVII | SLPS-00700 to SLPS-00702 | Field message windows, choices |
| [Final Fantasy IX](https://giantbomb.com/wiki/Games/Final_Fantasy_IX) | ファイナルファンタジーIX | SLPS-02000 to SLPS-02003, SCPS-45500 to SCPS-45503 | Dialogue windows with speakers, choices |
| [Gakkou de Atta Kowai Hanashi S](https://vndb.org/v745) | 学校であった怖い話S | SLPS-00404 | Story text and choices |
| [Kamaitachi no Yoru](https://vndb.org/v1241) | かまいたちの夜 特別篇 | SLPS-01794 | Story text and choices |
| [Memories Off](https://vndb.org/v1152) | メモリーズオフ | SLPS-02296 | Text window with speakers, choices |
| [Moonlight Syndrome](https://giantbomb.com/wiki/Games/Moonlight_Syndrome) | ムーンライトシンドローム | SLPS-01001, SLPS-01002 | Text window with speakers |
| [Otogirisou Sosei-hen](https://vndb.org/v661) | 弟切草 蘇生篇 | SLPS-01645 | Story text and choices |
| [Twilight Syndrome: Tansaku-hen](https://vndb.org/v33133) | トワイライトシンドローム 探索編 | SLPS-00102 | Message window with speakers |
| [Twilight Syndrome: Kyuumei-hen](https://vndb.org/v33134) | トワイライトシンドローム 究明編 | SLPS-00405 | Message window with speakers |

</details>

<details><summary><b>PlayStation 2</b> (59 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [Amagami](https://vndb.org/v1281) | アマガミ | SLPS-25918 | Message window with furigana, choices |
| [Aoi Shiro](https://vndb.org/v710) | アオイシロ | SLPM-66959 | Dialogue, narration, speakers, choices |
| [Ar tonelico: Melody of Elemia](https://vndb.org/v700) | アルトネリコ 世界の終わりで詩い続ける少女 | SLPS-25604 | Dialogue, narration, speakers, choices |
| [Ayakashibito: Gen'you Ibunroku](https://vndb.org/v646) | あやかしびと －幻妖異聞録－ | SLPM-66491 | Dialogue, narration, speakers, furigana, choices |
| [Canvas ~Sepia-iro no Motif~](https://vndb.org/v175) | Canvas ～セピア色のモチーフ～ | SLPS-25223 | Dialogue, narration, speakers, choices |
| [Canvas 2 ~Niji-iro no Sketch~](https://vndb.org/v174) | Canvas2 ～虹色のスケッチ～ | SLPM-66264 | Dialogue, narration, speakers, choices |
| [Cartagra - Tamashii no Kunou](https://vndb.org/v515) | カルタグラ～魂ノ苦悩～ | SLPM-66231 | Dialogue, narration, speakers, furigana, choices |
| [CLANNAD](https://vndb.org/v4) | CLANNAD | SLPM-66302 | Story text with speakers, choices |
| [CLOCK ZERO](https://vndb.org/v6723) | CLOCK ZERO 〜終焉の一秒〜 | SLPM-55281 | Dialogue, narration, speakers, choices |
| [Cross Channel: To All People](https://vndb.org/v66) | CROSS†CHANNEL ～To all people～ | SLPM-65547 | Dialogue, narration, speakers, choices |
| [Demonbane](https://vndb.org/v231) | 機神咆吼デモンベイン | SLPM-65491 | Dialogue, narration, speakers, furigana, choices |
| [Digital Devil Saga](https://giantbomb.com/wiki/Games/Shin_Megami_Tensei_Digital_Devil_Saga) | DIGITAL DEVIL SAGA アバタール・チューナー | SLPM-65597 | Scene and message windows |
| [Dragon Quest V](https://giantbomb.com/wiki/Games/Dragon_Quest_V_Hand_of_the_Heavenly_Bride) | ドラゴンクエストV 天空の花嫁 | SLPM-65555 | Message window |
| [Duel Savior Destiny](https://vndb.org/v309) | DUEL SAVIOR DESTINY | SLPM-66139 | Dialogue, narration, speakers, choices |
| [ef - a fairy tale of the two.](https://vndb.org/v88) | ef - a fairy tale of the two. | SLPM-55241 | Dialogue, narration, speakers, choices |
| [Eien no Aselia: Kono Daichi no Hate de](https://vndb.org/v74) | 永遠のアセリア －この大地の果てで－ | SLPS-25468 | Dialogue, narration, speakers, choices |
| [EVE burst error PLUS](https://vndb.org/v147) | EVE burst error PLUS | SLPM-65320, SLPM-65319 | Message window |
| [Ever17](https://vndb.org/v17) | Ever17 -the out of infinity- Premium Edition | SLPM-65421 | Story text with speakers, choices |
| [Fate/stay night \[Realta Nua\]](https://vndb.org/v11) | Fate/stay night [Realta Nua] | SLPM-66512, SLPM-66513 | Dialogue, narration, furigana |
| [Final Fantasy X International](https://giantbomb.com/wiki/Games/Final_Fantasy_X) | ファイナルファンタジーX インターナショナル | SLPS-25088 | Message windows with speakers, subtitles, choices |
| [H2O+: Footprints in the Sand](https://vndb.org/v473) | H2O+ -FOOTPRINTS IN THE SAND- | SLPM-66921 | Dialogue, narration, speakers, choices |
| [Hakuouki: Shinsengumi Kitan](https://vndb.org/v1715) | 薄桜鬼 新選組奇譚 | SLPM-55064 | Dialogue, narration, speakers, choices |
| [Higurashi no Naku Koro ni Matsuri](https://vndb.org/v31157) | ひぐらしのなく頃に祭 カケラ遊び | SLPM-66913 | Story text with speakers and furigana |
| [Himawari: Pebble in the Sky](https://vndb.org/v210) | ひまわり -Pebble in the Sky- | SLPM-55245 | Dialogue, narration, speakers, choices |
| [I/O](https://vndb.org/v96) | I/O | SLPM-66272 | Dialogue, narration, speakers, choices |
| [Kanon](https://vndb.org/v33) | Kanon | SLPS-20121 | Story text with speakers, choices |
| [Kira Kira: Rock 'N' Roll Show](https://vndb.org/v414) | キラ☆キラ ～Rock'n'Roll Show～ | SLPM-55132 | Dialogue, narration, choices |
| [Koihime Musou](https://vndb.org/v369) | 恋姫†夢想 ～ドキッ★乙女だらけの三国志演義～ | SLPM-55068 | Dialogue, narration, speakers, visits, choices |
| [Little Busters! Converted Edition](https://vndb.org/v5) | リトルバスターズ！ Converted Edition | SLPM-55203 | Dialogue, narration, speakers, choices |
| [Metal Gear Solid 2: Substance](https://giantbomb.com/wiki/Games/Metal_Gear_Solid_2_Substance) | METAL GEAR SOLID 2 SUBSTANCE | SLPM-67002 | Codec conversations, cutscene and radio subtitles |
| [Metal Gear Solid 3: Snake Eater](https://giantbomb.com/wiki/Games/Metal_Gear_Solid_3_Snake_Eater) | METAL GEAR SOLID 3 SNAKE EATER | SLPM-65790 | Codec conversations, cutscene and radio subtitles |
| [Never7](https://vndb.org/v248) | Never7 -the end of infinity- | SLPS-25256 | Story text with speakers, choices |
| [Otome wa Boku ni Koishiteru](https://vndb.org/v195) | 乙女はお姉さまに恋してる | SLPM-66165 | Dialogue, narration, speakers, furigana, choices |
| [Persona 3](https://giantbomb.com/wiki/Games/Shin_Megami_Tensei_Persona_3) | ペルソナ3 | SLPM-66445 | Message windows with speakers, choices |
| [Persona 4](https://giantbomb.com/wiki/Games/Shin_Megami_Tensei_Persona_4) | ペルソナ4 | SLPM-66978 | Message windows with speakers, choices |
| [Phantom of Inferno](https://vndb.org/v45) | Phantom -PHANTOM OF INFERNO- | SLPM-65204 | Dialogue, narration, speakers, choices |
| [Planetarian: Chiisa na Hoshi no Yume](https://vndb.org/v34) | planetarian ～ちいさなほしのゆめ～ | SLPM-66472 | Dialogue, narration, speakers |
| [Quartett! The Stage of Love](https://vndb.org/v82) | Quartett! ～THE STAGE OF LOVE～ | SLPM-65986 | Dialogue, narration, speakers, choices |
| [Remember11](https://vndb.org/v13) | Remember11 -the age of infinity- | SLPM-65550 | Story text with speakers, choices |
| [Rumbling Hearts](https://vndb.org/v94) | 君が望む永遠 ～Rumbling hearts～ | SLPM-65155 | Dialogue, narration, speakers, choices |
| [School Days L×H](https://vndb.org/v14) | School Days L×H | SLPM-67015 | Subtitles with speakers, choices |
| [Shadow Hearts](https://giantbomb.com/wiki/Games/Shadow_Hearts) | シャドウハーツ | SLPS-25041 | Scene and talk windows with speakers |
| [Shin Megami Tensei III: Nocturne Maniax](https://giantbomb.com/wiki/Games/Shin_Megami_Tensei_Nocturne) | 真・女神転生III NOCTURNE マニアクス | SLPM-65462 | Scene and message windows |
| [Shoujo Mahou Gaku Littlewitch Romanesque](https://vndb.org/v575) | 少女魔法学 リトルウィッチロマネスク ～アリアとカヤと黒の塔～ | SLPM-66633 | Dialogue in speech bubbles and message windows, narration, speakers, furigana |
| [SHUFFLE! ON THE STAGE](https://vndb.org/v28) | SHUFFLE! ON THE STAGE | SLPM-66134 | Dialogue, narration, speakers, choices |
| [Silent Hill 2](https://giantbomb.com/wiki/Games/Silent_Hill_2) | サイレントヒル2 | SLPM-65051 | Subtitles |
| [Soul Link Extension](https://vndb.org/v617) | Soul Link EXTENSION | SLPM-66437 | Dialogue, narration, speakers, choices |
| Super Robot Taisen: Original Generations | スーパーロボット大戦OG ORIGINAL GENERATIONS | SLPS-25733 | Dialogue, narration, speakers, battle lines, mission objectives, glossary |
| [Togainu no Chi: True Blood](https://vndb.org/v434) | 咎狗の血 True Blood | SLPM-66856 | Dialogue, narration, speakers, furigana, choices |
| [ToHeart](https://vndb.org/v30616) | ToHeart | SLPS-25412 | Dialogue, narration, full-screen pages, some speakers, choices |
| [ToHeart2](https://vndb.org/v20) | ToHeart2 | SLPS-25414 | Full-screen narration and dialogue, some speakers, choices |
| [Tomoyo After ~It's a Wonderful Life~ CS Edition](https://vndb.org/v12) | 智代アフター ～It's a Wonderful Life～ CS Edition | SLPM-66611 | Dialogue, narration, speakers, choices |
| [Utawarerumono](https://vndb.org/v3) | うたわれるもの 散りゆく者への子守唄 | SLPS-25679 | Message window with speakers |
| [Wind -a breath of heart-](https://vndb.org/v35) | Wind -a breath of heart- | SLPM-65464 | Dialogue, narration, speakers, choices |
| Fate/unlimited codes | フェイト/アンリミテッドコード | SLPM-55108 | Arcade story dialogue |
| [Neon Genesis Evangelion: Girlfriend of Steel 2nd](https://vndb.org/v1357) | 新世紀エヴァンゲリオン 鋼鉄のガールフレンド2nd | SLPM-65867 | Dialogue with speakers (4:3 picture) |
| [Kuon no Kizuna Sairinshou](https://vndb.org/v2773) | 久遠の絆 再臨詔 | SLPS-25136 | Story pages |
| [Secret of Evangelion](https://vndb.org/v45095) | シークレット オブ エヴァンゲリオン | SLPM-66569 | Dialogue in the portrait window |
| [Sengoku Hime](https://vndb.org/v1120) | 戦極姫 ～戦乱に舞う乙女達～ | SLPM-55225 | Event dialogue with speakers, narration |

</details>

<details><summary><b>PSP</b> (24 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [428: Shibuya Scramble](https://vndb.org/v1299) | 428 ～封鎖された渋谷で～ | ULJS00219 | Story text with furigana, TIPS, choices |
| [Chaos;Head Love Chu Chu!](https://vndb.org/v3091) | CHAOS;HEAD らぶChu☆Chu! | ULJM05821 | Message window with furigana |
| [Corpse Party: Blood Covered Repeated Fear](https://vndb.org/v2632) | コープスパーティー ブラッドカバー リピーティッドフィアー | ULJM05704 | Dialogue, narration, speakers, choices |
| [Corpse Party: Book of Shadows](https://vndb.org/v7849) | コープスパーティー Book of Shadows | ULJM05909 | Dialogue, narration, speakers, choices |
| [Da Capo Plus Situation](https://vndb.org/v264) | D.C.P.S. ～ダ・カーポ～ プラスシチュエーション | ULJM05718 | Message window with speakers and furigana, choices |
| [Da Capo II Plus Situation](https://vndb.org/v266) | D.C.II P.S. ～ダ・カーポII～ プラスシチュエーション | ULJM05719 | Message window with speakers and furigana, choices |
| [Danganronpa](https://vndb.org/v7014) | ダンガンロンパ 希望の学園と絶望の高校生 | NPJH50372 | Message box with speakers |
| [Dunamis 15](https://vndb.org/v7018) | DUNAMIS15 | ULJM06119 | Message window with speakers and furigana |
| [FLOWERS](https://vndb.org/v14267) | FLOWERS | ULJM06390 | Dialogue, speakers, choices |
| [Grisaia no Kajitsu](https://vndb.org/v5154) | グリザイアの果実 -LE FRUIT DE LA GRISAIA- | ULJM06232, ULJM06233 | Message window with speakers, choices |
| [My Merry May with be](https://vndb.org/v3696) | My Merry May with be | ULJM05603 | Story text with speakers, choices |
| [Steins;Gate](https://vndb.org/v2002) | STEINS;GATE | ULJM05887 | Message window with speakers and furigana, phone mails |
| [Tokimeki Memorial Forever with You](https://vndb.org/v19) | ときめきメモリアル forever with you | ULJM05078 | Message window with speakers, choices |
| [Trails in the Sky FC](https://giantbomb.com/wiki/Games/The_Legend_of_Heroes_Trails_in_the_Sky) | 英雄伝説 空の軌跡FC | ULJM05170 | Talk windows with speakers and furigana, choices |
| [Dies irae: Amantes amentes](https://vndb.org/v548) | Dies irae ～Amantes amentes～ | ULJM06107 | Narration with furigana |
| [Fate/EXTRA](https://vndb.org/v7602) | フェイト/エクストラ | NPJH50247 | Story text, dialogue with speakers |
| Fate/tiger colosseum | フェイト/タイガーころしあむ | ULJM05266 | Story mode speech balloons |
| [Neon Genesis Evangelion: Girlfriend of Steel Special Edition Portable](https://vndb.org/v556) | 新世紀エヴァンゲリオン 鋼鉄のガールフレンド 特別編 ポータブル | ULJM05456 | Voiced subtitles with speakers |
| Persona 2: Eternal Punishment | ペルソナ2 罰 | ULJM06081 | Story dialogue with speakers |
| Persona 2: Innocent Sin | ペルソナ2 罪 | NPJH50329 | Story dialogue with speakers |
| Shin Megami Tensei: Persona | ペルソナ | ULJM05422 | Dialogue with speakers, narration, choices |
| [Sengoku Hime 2](https://vndb.org/v3071) | 戦極姫2・嵐 ～百華、戦乱辰風の如く～ | ULJM05774 | Event dialogue with speakers, narration |
| [Sengoku Hime 3](https://vndb.org/v6763) | 戦極姫3 ～天下を切り裂く光と影～ | ULJM06004 | Event dialogue with speakers, narration |
| [Sengoku Hime 4](https://vndb.org/v11237) | 戦極姫4 ～争覇百計、花守る誓い～ | ULJM06330 | Event dialogue with speakers, narration |

</details>

<details><summary><b>Dreamcast</b> (8 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [Ayanami Raising Project](https://vndb.org/v1543) | 新世紀エヴァンゲリオン 綾波育成計画 | T46303M | Message window |
| [July](https://vndb.org/v3976) | July | T35401M | Message window with speakers, choices |
| [Kita e. White Illumination](https://vndb.org/v1513) | 北へ。White Illumination | T14301M | Message window |
| [Rent a Hero No.1](https://giantbomb.com/wiki/Games/Rent_A_Hero_No_1) | レンタヒーロー No.1 | HDR-0074 | Message window |
| [Sakura Taisen](https://vndb.org/v952) | サクラ大戦 | HDR-0072 | Message window, timed choices |
| [Segagaga](https://giantbomb.com/wiki/Games/Segagaga) | セガガガ | HDR-0151 | Message window |
| [Shenmue II](https://giantbomb.com/wiki/Games/Shenmue_II) (Windows only) | シェンムーII | HDR-0164 | Subtitles |
| [What's Shenmue](https://giantbomb.com/wiki/Games/Whats_Shenmue) | What's シェンムー 〜湯川(元)専務をさがせ〜 | 6107179 | Subtitles |

</details>

<details><summary><b>Nintendo 3DS</b> (7 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| Fate/kaleid liner Prisma Illya | Fate/kaleid liner プリズマ☆イリヤ | 00040000000FA700 | Story conversations with speakers |
| Persona Q2: New Cinema Labyrinth | ペルソナQ2 ニュー シネマ ラビリンス | 00040000001CBE00 | Message windows with speakers, narration, choices |
| Persona Q: Shadow of the Labyrinth | ペルソナQ シャドウ オブ ザ ラビリンス | 00040000000C3600 | Message windows with speakers, narration |
| [Phoenix Wright: Ace Attorney Trilogy](https://vndb.org/v711) | 逆転裁判123 成歩堂セレクション | 0004000000108800 | Dialogue |
| [Professor Layton vs. Phoenix Wright: Ace Attorney](https://vndb.org/v15119) | レイトン教授VS逆転裁判 | 0004000000078B00 | Dialogue with speakers, narration, subtitles, puzzle texts |
| [Shin Megami Tensei IV](https://giantbomb.com/wiki/Games/Shin_Megami_Tensei_IV) | 真・女神転生IV | 0004000000088A00 | Dialogue, narration, choices |
| [Zero Escape: Virtue's Last Reward](https://vndb.org/v7809) | 極限脱出ADV 善人シボウデス | 000400000005DE00 | Dialogue with speakers |

</details>

<details><summary><b>Nintendo DS</b> (2 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [999: Nine Hours, Nine Persons, Nine Doors](https://vndb.org/v3112) | 極限脱出 9時間9人9の扉 | BSKJ | Novel text and talk windows with speakers, escape rooms, choices, file pages |
| [Wish Room](https://vndb.org/v697) | ウィッシュルーム 天使の記憶 | AWIJ | Message windows with speakers, choices |

</details>

<details><summary><b>PS Vita</b> (19 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [CHAOS;CHILD](https://vndb.org/v14018) | CHAOS;CHILD | PCSG00555 | Dialogue, narration, speakers, furigana, full pages, TIPS |
| [CHAOS;HEAD NOAH](https://vndb.org/v22505) | CHAOS;HEAD NOAH | PCSG00434 | Dialogue, narration, furigana, chat room |
| [Collar x Malice: Unlimited](https://vndb.org/v21789) | Collar×Malice -Unlimited- | PCSG01162 | Story captions |
| [Collar x Malice](https://vndb.org/v18160) | Collar×Malice | PCSG00866 | Full-page story narration |
| [Danganronpa 1-2 Reload](https://vndb.org/v7014) | ダンガンロンパ１・２ Reload | PCSG00202 | Dialogue, narration, investigation and class trial talk, speakers, choices in both games |
| [Fate/EXTELLA: The Umbral Star](https://vndb.org/v19119) | Fate/EXTELLA | PCSG00600 | Opening story narration with furigana |
| [Fate/hollow ataraxia](https://vndb.org/v50) | Fate/hollow ataraxia | PCSG00386 | Full-page story narration with furigana |
| [Kajiri Kamui Kagura](https://vndb.org/v5844) | 神咒神威神楽 曙之光 | PCSG00172 | Vertical story text |
| [Oretachi ni Tsubasa wa Nai](https://vndb.org/v1141) | 俺たちに翼はない | PCSG00299 | Dialogue and speakers |
| [Rewrite](https://vndb.org/v751) | Rewrite | PCSG00414 | Dialogue, narration, speakers, choices, Memory pages |
| [Robotics;Notes Elite](https://vndb.org/v5883) | ROBOTICS;NOTES ELITE | PCSG00352 | Story text with speakers |
| [STEINS;GATE 0](https://vndb.org/v17102) | STEINS;GATE 0 | PCSG00673 | Dialogue, narration, speakers, furigana, full pages, RINE messages and replies, TIPS |
| [STEINS;GATE: Linear Bounded Phenogram](https://vndb.org/v11660) | STEINS;GATE 線形拘束のフェノグラム | PCSG00250 | Dialogue, narration, speakers, furigana, phone calls, mails and replies |
| [STEINS;GATE: My Darling's Embrace](https://vndb.org/v6618) | STEINS;GATE 比翼恋理のだーりん | PCSG00146 | Dialogue, narration, speakers, furigana, phone mails and replies |
| [To Love Ru Darkness: True Princess](https://vndb.org/v18027) | To LOVEる-とらぶる- ダークネス トゥループリンセス | PCSG00689 | Dialogue with speakers |
| [Tokeijikake no Ley Line](https://vndb.org/v10016) | 時計仕掛けのレイライン -陽炎に彷徨う魔女- | PCSG01015 | Dialogue, narration, speakers, furigana, choices |
| [Trails in the Sky FC Evolution](https://giantbomb.com/wiki/Games/The_Legend_of_Heroes_Trails_in_the_Sky) | 英雄伝説 空の軌跡 FC Evolution | PCSG00488 | Talk windows with speakers and furigana |
| [WHITE ALBUM 2: Shiawase no Mukougawa](https://vndb.org/v7771) | WHITE ALBUM 2 幸せの向こう側 | PCSG00249 | Dialogue (ADV and NVL), speakers, furigana, choices |
| [Zero Escape: Virtue's Last Reward](https://vndb.org/v7809) | 極限脱出ADV 善人シボウデス | PCSG00020 | Dialogue and speakers |

</details>

<details><summary><b>System 4</b> (4 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [Rance 01: Quest for Hikari](https://vndb.org/v14022) | ランス01 光をもとめて | RANCE01 | Dialogue, speakers, narration |
| [Rance 02: The Rebellious Maidens](https://vndb.org/v18970) | ランス02 反逆の少女たち | RANCE02 | Dialogue, speakers, narration |
| [Rance VI: Collapse of Zeth](https://vndb.org/v2047) | ランス6 ゼス崩壊 | RANCE6 | Dialogue, speakers, narration |
| [Sengoku Rance](https://vndb.org/v487) | 戦国ランス | RANCE7 | Dialogue, speakers, narration |

Other System 4 games from about 2003 to 2006 may be readable with the `system4-sact2` engine script, but they haven't been tested yet (see [Trying a PC game that isn't on the list](cores.md#trying-a-pc-game-that-isnt-on-the-list)).

</details>

<details><summary><b>BGI</b> (3 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [Ao no Kanata no Four Rhythm](https://vndb.org/v12849) (experimental) | 蒼の彼方のフォーリズム | AONOKANATANOFOURRHYTHMUEDL | The disc edition starts and asks for the ID printed with the game; reading past that prompt isn't confirmed yet |
| [Sakura no Uta -Sakura no Mori no Ue o Mau-](https://vndb.org/v562) | サクラノ詩－櫻の森の上を舞う－ | SAKURANOUTA | Dialogue, speakers, narration |
| [Subarashiki Hibi ~Furenzoku Sonzai~](https://vndb.org/v3144) | 素晴らしき日々～不連続存在～ (10th Anniversary) | SUBARASHIKIHIBI10TH | Dialogue, speakers, narration |

Other BGI games may be readable with the `bgi` engine script, but they haven't been tested yet (see [Trying a PC game that isn't on the list](cores.md#trying-a-pc-game-that-isnt-on-the-list)).

</details>

<details><summary><b>Lucifen</b> (1 game)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [Oretachi ni Tsubasa wa Nai](https://vndb.org/v1141) | 俺たちに翼はない (2009 disc) | ORE_TUBA | Dialogue, speakers, narration and choices |

Other Lucifen games may be readable with the `lucifen` engine script, but they haven't been tested yet (see [Trying a PC game that isn't on the list](cores.md#trying-a-pc-game-that-isnt-on-the-list)).

</details>

<details><summary><b>NScripter</b> (6 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [Kagetsu Tohya](https://vndb.org/v47) | 歌月十夜 (Tsuki-Bako set, 2003) | NS_538C7F8B | Dialogue, narration, and choices |
| [Kanwa Tsukihime](https://vndb.org/v49) | 閑話月姫 (Tsuki-Bako set, 2003) | NS_28F7FA67 | Dialogue, narration, and choices |
| [Narcissu](https://vndb.org/v10) | ナルキッソス (free web edition, 2005) | NANA24W_7195515A | Dialogue, narration, and choices |
| [Narcissu -Side 2nd-](https://vndb.org/v70) | ナルキッソス -SIDE 2nd- (free web edition, 2007) | NANA25W_C96A9948 | Dialogue and narration |
| [Tsukihime](https://vndb.org/v7) | 月姫 (Tsuki-Bako set, 2003) | NS_DD3BC5CF | Dialogue, narration, and choices |
| [Umineko When They Cry](https://vndb.org/v24) | うみねこのなく頃に (free trial of the 2019 PC edition, Episode 1) | NS_76C8204F | Dialogue and narration |

Other NScripter games may be readable with the `nscripter` engine script, but they haven't been tested yet (see [Trying a PC game that isn't on the list](cores.md#trying-a-pc-game-that-isnt-on-the-list)).

</details>

<details><summary><b>Siglus</b> (2 games)</summary>

| Game | Japanese title | ID | What is read |
| --- | --- | --- | --- |
| [Tsuki no Kanata de Aimashou](https://vndb.org/v24803) | 月の彼方で逢いましょう (first-press disc edition, 2019) | SIGLUS_A2CA8989 | Dialogue, narration, choices, phone messages, and backlog |
| [Tsuki no Kanata de Aimashou](https://vndb.org/v24803) | 月の彼方で逢いましょう (free trial, 2019) | SIGLUS_68EEB1A2 | Dialogue, narration, choices, phone messages, and backlog |

Other Siglus games may be readable with the `siglus` engine script, but they haven't been tested yet (see [Trying a PC game that isn't on the list](cores.md#trying-a-pc-game-that-isnt-on-the-list)). Editions with copy protection of their own (such as the DLsite PlayDRM edition) don't work.

</details>

<details><summary><b>PC-98</b> (one script for all games)</summary>

The `engine-pc98` script reads any game that uses the PC-98's built-in font, so games don't need individual scripts. Text a game draws as graphics (common in fan translations) can't be read.

</details>

A PC game has no disc serial, so its ID is the name the core gives it.

For newly added community scripts, see [sommepo/furoshiki-scripts](https://github.com/sommepo/furoshiki-scripts).
