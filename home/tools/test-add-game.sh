#!/usr/bin/env bash
# Add game from the wall of windows, from start to finish without a display: a made-up game in a
# "window" (fake_window.py) is chosen and read by the real engine built in (meikiocr).
#   known  a game with a hook script of its own (a real process, tests/hooks/hook_target.c, and the
#          real frida-inject): it is tried without a word, hooks the game, and is the answer
#   wrong  a script of the game's name that loads and finds nothing to hook: the choice comes
#   hook   the hook test: a stand-in hook engine (tests/hooks/hook_standin.py) says the lines the
#          window shows, the test ends at the first, and the title keeps the dialogue's thread
#   tidy   the same with a label and tags in every line: they are ticked under CLEAN UP, a replacement
#          is written, and the lines are kept clean; then the companion's list and its editor
#   ocr    started with OCR, from the dialogue box found in the picture: the hook is tried beside
#          it, found and offered, the reading goes on with it, and goes back to OCR
#   fail   an engine that says other text: tried with three lines, then none is found
#   none   a window that is no game: OCR alone, and the other ways of adding a game
# They run side by side. Pictures of each screen: private/add-game-test/<which>.
#   tools/test-add-game.sh [known|wrong|hook|tidy|ocr|fail|none]...
# known and wrong need build-desktop/hook-target, and private/hooks-cache as test-hooks.sh fetches it.
# READER_OCR_ENGINE names a folder with meikiocr's files (as the program downloads them), by default
# private/ocr-engine/meikiocr here or in the main checkout; READER_ADD_THEME a shelf theme;
# READER_ADD_PICTURES another folder for the pictures, for several runs at once;
# FUROCHIBI_BUILT a Furochibi checkout whose .venv has Pillow.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/.." && pwd)"
main="$(cd "$(git -C "$root" rev-parse --path-format=absolute --git-common-dir)/.." && pwd)"
engine="${READER_OCR_ENGINE:-$root/private/ocr-engine/meikiocr}"
[ -d "$engine" ] || engine="$main/home/private/ocr-engine/meikiocr"
py="${FUROCHIBI_BUILT:-$main/furochibi}/.venv/bin/python"
for needed in "$engine/detect.onnx" "$py"; do
  [ -e "$needed" ] || { echo "test-add-game: $needed is missing" >&2; exit 1; }
done
theme="${READER_ADD_THEME:-kon}"
all="${READER_ADD_PICTURES:-$root/private/add-game-test}"
cache="$root/private/hooks-cache"
[ -d "$cache" ] || cache="$main/home/private/hooks-cache"

run() {
  local which="$1" home="$all/$1" windows programs script frida="$all/$1/frida"
  rm -rf "$home"
  mkdir -p "$home/data/program/ocr" "$home/config"
  cp -r "$engine" "$home/data/program/ocr/meikiocr"
  pids=() # not local: the trap runs after this function has returned
  trap 'kill "${pids[@]}" 2>/dev/null || true' EXIT
  "$here/limit.sh" -m 512M "$py" "$here/fake_window.py" "$home/window.jpg" --lines 4 --gap 0.5 --hold 2 > "$home/window.log" 2>&1 & pids+=($!)
  "$py" "$here/fake_window.py" "$home/other.jpg" --at 0.1 --first 3 --lines 1
  "$py" -I - "$home/plain.jpg" <<'PY'
import sys
from PIL import Image, ImageDraw
image = Image.new("RGB", (1280, 800), (223, 227, 234))
draw = ImageDraw.Draw(image)
draw.rectangle((0, 0, 1280, 80), fill=(169, 177, 194))
for i, wide in enumerate((560, 830, 770, 480, 810)):
    draw.rectangle((200, 180 + i * 90, 200 + wide, 200 + i * 90), fill=(169, 177, 194))
image.save(sys.argv[1])
PY
  for _ in $(seq 100); do [ -s "$home/window.jpg" ] && break; sleep 0.1; done
  windows="Mail=$home/plain.jpg:星空の駅 ver1.02=$home/window.jpg:Letters=$home/plain.jpg"
  programs="9999999|outlook.exe|Mail"
  follows="$home/window.log"
  case "$which" in
    known | wrong) programs="$programs;?|hoshizora-$which|星空の駅 ver1.02"
      frida="$cache/frida-inject-16.7.19"
      cp "$root/build-desktop/hook-target" "$home/hoshizora-$which" # each case its own process name
      "$home/hoshizora-$which" forever > "$home/target.log" 2>&1 & pids+=($!)
      mkdir -p "$home/data/program/hooks/scripts"
      python3 -I -c 'import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as z:
    for name in z.namelist():
        base = name.split("/", 1)[-1]
        if base.endswith(".js") and "/" not in base and base.startswith("lib"):
            open(sys.argv[2] + "/" + base, "wb").write(z.read(name))' "$cache/scripts.zip" "$home/data/program/hooks/scripts"
      cp "$root/tests/hooks/libFuroshikiTest.js" "$home/data/program/hooks/scripts/"
      if [ "$which" = known ]; then
        sed 's/^\/\/ @name .*/\/\/ @name         Hoshizora no Eki (星空の駅)/' "$root/tests/hooks/TEST_Furoshiki_Hook_Target.js" > "$home/data/program/hooks/scripts/PC_Steam_Hoshizora.js"
      else
        printf '// ==UserScript==\n// @name         Hoshizora no Eki (星空の駅)\n// ==/UserScript==\nconsole.warn("Hook not found! Hoshizora.Message.SetText");\n' > "$home/data/program/hooks/scripts/PC_Steam_Hoshizora.js"
      fi
      script="wizard
wait 1500
key Enter
wait 700
grab $home/01-checking.png
wait 7500
grab $home/02-$which.png
key Escape
wait 200" ;;
    hook) programs="$programs;5151|hoshizora.exe|星空の駅 ver1.02;7020|notepad.exe|Untitled - Notepad|32"
      script="wizard
wait 1500
grab $home/01-wall.png
key Enter
wait 60
shot $home/02-grows.png
wait 2500
grab $home/03-choice.png
key Up
wait 200
grab $home/03-choice-test.png
key Enter
wait 1300
screen $home/04-strip.png
wait 1500
screen $home/04-strip-later.png
wait 11200
grab $home/05-works.png
key Enter
wait 8500
companion-press tab:source
companion-say
companion-picture $home/06-companion.png
hook-say
lines-stop
wait 500" ;;
    tidy) programs="$programs;5151|hoshizora.exe|星空の駅 ver1.02"
      script="wizard
wait 1500
key Enter
wait 2500
key Up
key Enter
wait 14000
grab $home/01-works.png
key Up
key Up
wait 200
grab $home/02-link.png
key Enter
wait 200
type (
key Down
key Down
key Space
key Up
key Up
key Enter
wait 300
grab $home/03-mistake.png
key Backspace
type ([。])$
key Down
type \$1♪
wait 200
grab $home/04-replacement.png
key Enter
wait 300
grab $home/05-list.png
key Enter
wait 8500
companion-press tab:source
wait 300
companion-press change:clean up
wait 300
companion-picture $home/06-companion.png
companion-press option:2
wait 300
companion-picture $home/07-ticked.png
companion-press option:2
wait 300
companion-press option:5
wait 700
grab $home/08-editor.png
key Up
key Up
wait 200
key Right
wait 300
grab $home/09-edit.png
key Escape
wait 200
key Enter
wait 500
companion-say
lines-stop
wait 500" ;;
    ocr | fail) windows="$windows:夏影の家=$home/other.jpg:Four=$home/plain.jpg:Five=$home/plain.jpg:Six=$home/plain.jpg:Seven=$home/plain.jpg"
      programs="$programs;5151|hoshizora.exe|星空の駅 ver1.02"
      [ "$which" = ocr ] || follows="" # its own story, over and over
      script="wizard
wait 2500
grab $home/01-wall-many.png
wizard-window 星空の駅
key Enter
wait 5000
type 版
wait 200
grab $home/02-choice.png
key Down
wait 200
grab $home/02-choice-areas.png
key Enter
wait 1500
key N
wait 1200
grab $home/02-areas.png
key Enter
wait 500
grab $home/02-choice-again.png
key Enter
wait 3000
companion-press tab:source
wait 1200
companion-picture $home/03-trying.png"
      if [ "$which" = ocr ]; then
        script="$script
wait 14000
companion-say
companion-picture $home/04-found.png
companion-fold
wait 600
companion-picture $home/04-found-folded.png
companion-press notice:yes
wait 6000
companion-say
companion-picture $home/05-switched.png
companion-press way:ocr
wait 6000
companion-say
companion-picture $home/06-back.png
lines-stop
wait 500"
      else
        script="$script
wait 20000
companion-say
companion-picture $home/04-none.png
lines-stop
wait 1200
search-games 版
wait 700
key Enter
wait 700
key Space
wait 900
grab $home/05-game-page.png
ocr hooks
wait 600
grab $home/06-settings.png
wait 200"
      fi ;;
    none) windows="Letters=$home/plain.jpg"
      programs="9999999|letters.exe|Letters"
      script="wizard
wait 1200
grab $home/01-wall-one.png
pad xbox
wait 200
grab $home/01-wall-pad.png
pad off
key Enter
wait 1500
grab $home/02-choice.png
key Escape
wait 500
key Down
key Enter
wait 500
grab $home/04-files.png
key Down
key Down
key Down
key Down
key Down
key Down
key Down
key Down
key Down
key Down
key Down
key Down
key Down
wait 600
grab $home/04-files-further.png
key Escape
key Escape
wait 300
wizard texthooker
wait 400
grab $home/05-texthooker.png
key Escape
wizard console
wait 400
grab $home/06-console.png
key Escape
wait 200" ;;
  esac
  printf 'wait 400\nshelf-theme %s\n%s\nquit\n' "$theme" "$script" > "$home/add.script"
  # A stand-in's place on the screen is given, so that the strip over the game is made too.
  [ "$which" != tidy ] || export HOOK_STANDIN_TAGS=1
  READER_HOME_FAKE_WINDOWS="$windows" READER_HOME_FAKE_PROGRAMS="$programs" READER_HOME_FAKE_WINDOW_PLACE=0,0,1280,720 \
    READER_HOME_LUNA_HOST="python3|-I|$root/tests/hooks/hook_standin.py|luna" HOOK_STANDIN_FOLLOWS="$follows" READER_HOME_FRIDA_INJECT="$frida" \
    READER_HOME_DIR="$home/data" XDG_CONFIG_HOME="$home/config" READER_DESKTOP_CONTROL="$home/sock" READER_TEST_MEMORY_MAX=1500M \
    "$here/run-desktop.sh" reader-home --window --dry-run --script "$home/add.script" > "$home/program.log" 2>&1 || {
      echo "test-add-game: $which: the program failed; see $home/program.log" >&2; return 1; }
  python3 -I - "$which" "$home" <<'PY'
import difflib, json, pathlib, sqlite3, sys
which, home = sys.argv[1], pathlib.Path(sys.argv[2])
problems = []
log = (home / "program.log").read_text(encoding="utf-8", errors="replace")
answers = [line.split("add game: ")[1] for line in log.splitlines() if "add game: " in line]
file = home / "data/program/sources.json"
titles = json.loads(file.read_text(encoding="utf-8"))["titles"] if file.exists() else []
rows = []
if (home / "data/program/reader/reader.db").exists():
    rows = [text for (text,) in sqlite3.connect(home / "data/program/reader/reader.db").execute(
        "SELECT text FROM lines WHERE session_id IS NOT NULL ORDER BY id")]  # without a half-written line that the whole one replaced
shown = {line[5:].strip() for line in (home / "window.log").read_text(encoding="utf-8").splitlines() if line.startswith("LINE ")}
told = [line for line in log.splitlines() if "companion: " in line or "hook try: " in line]
THREAD = ["KIRIKIRI|HQN-C*0@1B2F40:KAITOU.EXE|1B2A|0"]
if which == "none":
    if titles or not any(a.startswith("no known hook") for a in answers):
        problems.append(f"no hook was to be known: {answers} {titles}")
elif which == "known":
    if titles or not any(a.startswith("hoshizora-known has a hook of its own") for a in answers) or not any(a.startswith("text hook, 0 lines") for a in answers):
        problems.append(f"the script was to be taken without a word: {answers}")
elif which == "wrong":
    if titles or not any("does not fit hoshizora-wrong" in a for a in answers) or not any(a.startswith("no known hook") for a in answers):
        problems.append(f"the script was to be turned down, and the choice to come: {answers}")
elif len(titles) != 1:
    problems.append(f"one title: {titles} {answers}")
else:
    title = titles[0]
    if title["title"] != "星空の駅" + ("" if which in ("hook", "tidy") else "版") or title.get("process") != "hoshizora.exe":
        problems.append(f"its name and program: {title}")
    # The dialogue box is at 160,760 of 1920x1080, 1600 by 270; its text begins at 220,830.
    x, y, w, h = title["area"]
    # A picture taken between two lines shows no text, and the lower third is outlined instead.
    lower_third = which not in ("hook", "tidy") and title["area"] == [0.04, 0.64, 0.92, 0.33]
    if not lower_third and not (0.05 < x < 0.12 and 0.68 < y < 0.775 and x + w > 0.88 and 0.93 < y + h <= 1.0001):
        problems.append(f"the text area: {title['area']}")
    if which == "hook" and (title["by"] != "hook" or title.get("threads") != THREAD or not any(a.startswith("text hook, 1 lines") for a in answers)):
        problems.append(f"the hook, after one line: {title} {answers}")
    if which in ("ocr", "fail") and len(title.get("areas", [])) != 1:
        problems.append(f"the text area added before the start: {title}")
    if which == "ocr":
        ways = [t.split("reading on by ")[1] for t in told if "reading on by" in t]
        if title["by"] != "ocr" or title.get("threads") != THREAD or title.get("hooks") != "kept" or ways != ["hook", "ocr"]:
            problems.append(f"found, changed over and back: {title} {ways}")
        if not any("notice \"Text hook found: LunaHook\"" in t for t in told):
            problems.append(f"the notice: {told}")
    if which == "fail" and (title["by"] != "ocr" or title.get("hooks") != "none" or title.get("tried") != ["luna"] or
                            not any("in three lines" in t for t in told)):
        problems.append(f"tried and given up: {title} {told}")
    if which == "tidy":
        want = {"kinds": ["labels", "tags"], "replace": [{"find": "([。])$", "on": True, "regex": True, "with": "$1♪"}]}
        clean = title.get("clean", {})
        clean["kinds"] = sorted(clean.get("kinds", []))
        if clean != want:
            problems.append(f"what is taken out: {clean}")
        if any("[" in row or "Window" in row or (row.endswith("。") and "。♪" not in row) for row in rows):
            problems.append(f"the lines were to be clean: {rows}")
        cleaned = [line.split("cleaned of: ")[-1] for line in log.splitlines() if "cleaned of: " in line]
        if cleaned[:3] != ["labels, tags", "Labels, tags, English letters, 1 replacement", "Labels, tags, 1 replacement"]:
            problems.append(f"turned on and off in the companion: {cleaned}")
    if len(rows) < 2 or any(max(difflib.SequenceMatcher(None, row, one, autojunk=False).ratio() for one in shown) < 0.85 for row in rows):
        problems.append(f"the lines read after it was added: {rows}")
for problem in problems:
    print(f"FAILED {which}: {problem}")
print(f"{which}: {answers}, {len(titles)} title(s), {len(rows)} line(s) read afterwards")
sys.exit(1 if problems else 0)
PY
}

[ $# -gt 0 ] || set -- known wrong hook tidy ocr fail none
jobs=()
for which in "$@"; do (run "$which") & jobs+=($!); done
failed=0
for job in "${jobs[@]}"; do wait "$job" || failed=1; done
[ "$failed" = 0 ] && echo "test-add-game: passed; pictures in $all"
exit "$failed"
