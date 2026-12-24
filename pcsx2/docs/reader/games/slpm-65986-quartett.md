# Quartett! ～THE STAGE OF LOVE～ (SLPM-65986)

Script: `pcsx2/reader/profiles/SLPM-65986.lua`, program 7E59532C (the disc's serial `SLPM_659.86`,
初回限定版, Littlewitch / Princess Soft 2006). The same file is in ARMSX2 Reader's assets. Title
record: `titles/quartett.json` (VNDB v82).

## What is read

- Speech balloons (`CreateBalloon`, type 6) and narration text boxes (`CreateText`, type 3),
  including multiple simultaneous balloons on screen at once (each gets its own window).
- Line breaks (`<BR>`) inside balloons are visual wraps for the oval frame; they are joined so
  words and sentences stay whole while each character's cell sits on its own row.
- Speakers mapped from the object's internal speaker/voice ID (`Lina`, `Phil`, `Char`, `Juni`,
  `Shuh`, `May`, `Soph`, `Klar`, `Hans`, `Luka`, `Mari`, `Maro`, `Gise`, `Sign`, `Hou`; blank on
  `Etc` narration).
- Choices (`CSelBalloon`, type-6 objects named `SELECT0`, `SELECT1`, ...) emitted together on the
  `choice` channel strictly after any pending dialogue, with exact glyph cells and cursor tracking
  for playing by touch (`-- reader: touch press`).
- Hiding text (`△`) or opening the system menu (`□`) or backlog (`R1`) withdraws layouts and
  restores them on close without duplicating lines.

## What is not read

- The title screen, memory card notices, backlog (`R1`), and system menus (`□`: オプション,
  クイックセーブ, クイックロード, セーブ, ロード, タイトルへ戻る).

## The engine

Littlewitch's Floating Frame Director (FFD) engine. Visual objects (panels, images, balloons, text
boxes, and choices) sit in a static 64-slot pool at `0x00219400` (stride `0x2d38`, 11,576 bytes):

| Place | What |
| --- | --- |
| `0x00219400 + i * 0x2d38` | Slot `i` (`0..63`) in the FFD object pool |
| slot `+0x10` (u8) | Object type (`3` = `CreateText`, `6` = `CreateBalloon` / `SELECT<N>`) |
| slot `+0x11` | Object name (`"TE_00"`, `"BA_01"`, `"SELECT0"`, ...) |
| slot `+0x2a0` (u32) | `1` while active on screen |
| slot `+0x2ac`, `+0x2b0` (i32) | Object `(x, y)` in 800×600 space |
| slot `+0x2bc` (u32) | Opacity (`0..100`) |
| slot `+0x2e4`, `+0x2e8` (i32) | Centred offset `(ox, oy)` in 800×600 space (used by `CreateText`) |
| slot `+0x350` | Raw Shift-JIS text with `<FONT>`, `<TYPE>`, `<BR>` tags and `.`/`,` typing pauses |
| slot `+0x7d4` | Speaker/voice ID string (e.g. `"Lina,V_LIN_0001"`) |
| slot `+0x9cc` (u32) | Laid-out glyph count |
| slot `+0x9d8 + j * 0x24` | 36-byte glyph entries: `+0x10` `gx`, `+0x14` `gy` (in 640×448 px), `+0x1c` `max_fade`, `+0x20` `cur_fade` |
| `0x001d0bd4` (u32) | 0-based choice cursor (`0..count-1`) |
| `0x001d0ce8` (u32) | `1` while text/balloons are hidden (`△`) |
| `0x001d26a0` (u32) | `4` in gameplay (`1` in system menu `□` or backlog `R1`) |
| `0x001a8ec4` (u32) | `0` in gameplay (`14` in system menu `□` or backlog `R1`) |

Object origins `(x + ox, y + oy)` are scaled from 800×600 to 640×448 (`* 640/800`, `* 448/600`),
while per-glyph `(gx, gy)` offsets are already in 640×448 pixel units. A dialogue object is
reported once its last glyph reaches `cur_fade >= max_fade` and remains stable for 4 frames.

## Buttons

○ advances text and confirms a choice. △ hides text/balloons (○ restores). □ opens the system menu.
L1 toggles auto mode. R1 opens the backlog. × cancels menus/backlog.

## Checks

- **Made-up recordings** beside the script, replayed by `tools/replay.py`:
  - `SLPM-65986.wrap.rec`: spoken balloon (`Lina` -> `リーナ`) with `<FONT>`, `<TYPE>`, `..`
    pauses, and `学<BR>校` split across two rows (joined into `学校へ行く`).
  - `SLPM-65986.multi.rec`: two simultaneous balloons and a `CreateText` narration box, hiding and
    restoring (`HIDE_FLAG` 0 -> 1 -> 0) without duplicating lines, and closing.
  - `SLPM-65986.choice.rec`: 3-answer `SELECT0`/`SELECT1`/`SELECT2` choice with cursor movement
    and closing.
- **PCSX2 Reader on Linux (software Vulkan)** (2026-12-21): from a new game through the Christmas
  concert prologue, home scene, Stage 1 arrival at the academy, meeting Charlotte, Juni, and
  Shuhua (~1,391 characters read) up to and past the first 3-answer choice (`元気で小さな女の子` /
  `少し変わった女の子` / `メガネの無口な女の子`):
  - single and multiple simultaneous speech balloons with speakers (`リーナ`, `フィル`, `シャルロット`,
    `ユニ`, `李淑花`);
  - click lookup on `手続き` inside a multi-row balloon and on `元気` inside the first choice;
  - 3-answer choice reported on `choice` channel, cursor tracking `0` -> `1` -> `2` -> `1`,
    picking an answer clearing the choice;
  - `next-choice` from earlier in the scene stopping cleanly at the choice with nothing picked;
  - hiding (`△`) and system menu (`□`) withdrawing and restoring layouts without duplicating lines.
- **Not seen**:
  - furigana (none met in the game);
  - `CreateText` (`typ=3`) live click lookup (verified in RAM dumps and synthetic `multi.rec`);
  - anything past the first choice, saved game loads, Windows, Furoshiki's PS2 core, or ARMSX2 Reader.
