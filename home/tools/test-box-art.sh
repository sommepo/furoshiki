#!/usr/bin/env bash
# Box art for the supported games that are not in the library, without a display: nothing is looked
# for when those games are shown, their row stands on the Library page only while they are, and
# taking it opens the box art window on the first of them.
#   tools/test-box-art.sh
# The games are made up and stand in kept script lists, so no list is fetched. The window that the
# row opens asks the box art sources for a title that they do not have, and the catalogue of cores is
# fetched, as it says which consoles' games are shown.
# Pictures: private/box-art-test/*.png.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/.." && pwd)"
home="$root/private/box-art-test"
rm -rf "$home"
mkdir -p "$home/data/program/script-lists" "$home/config"
python3 -I - "$home/data/program/script-lists" <<'PY'
import json, pathlib, sys
folder = pathlib.Path(sys.argv[1])
def script(id, title):
    return {"id": id, "title": title, "reads": "", "version": "1", "api": 1, "file": id + ".lua", "sha256": "0" * 64, "size": 1}
lists = {"ps2": [script("ZZZZ-00001", "試しの物語 一"), script("ZZZZ-00002", "試しの物語 二")], "psp": [script("ZZZZ00003", "試しの物語 三")]}
for key, scripts in lists.items():
    (folder / f"{key}.json").write_text(json.dumps({"format": 1, "scripts": scripts}), encoding="utf-8")
PY
row="Set box art for supported games not in library"
show="Show supported games not in the library"
# The automatic search of the library's own games starts 5 s after the library is read.
cat > "$home/box-art.script" <<X
wait 400
section Library
group Box art
pick $row
grab $home/1-off.png
pick $show
wait 7000
reload
wait 7000
grab $home/2-on.png
pick $row
wait 500
grab $home/3-choices.png
key Down
key Enter
wait 1500
grab $home/4-window.png
key Escape
wait 500
pick $row
wait 500
key Enter
wait 300
grab $home/6-finding.png
wait 15000
grab $home/7-found.png
pick $show
wait 300
pick $row
grab $home/5-off-again.png
quit
X
READER_HOME_DIR="$home/data" XDG_CONFIG_HOME="$home/config" READER_DESKTOP_CONTROL="$home/sock" READER_HOME_SILENT=1 \
  "$here/run-desktop.sh" reader-home --window --dry-run --script "$home/box-art.script" > "$home/program.log" 2>&1 || {
    echo "test-box-art: the program failed; see $home/program.log" >&2; exit 1; }
python3 -I - "$home" <<'PY'
import pathlib, sys
home = pathlib.Path(sys.argv[1])
log = (home / "program.log").read_text(encoding="utf-8", errors="replace")
problems = []
before = log.split("box art: finding for")[0]
found = [str(file) for file in (home / "data/program/art").glob("*")]
if found or "box art: looking for" in before:
    problems.append(f"box art was looked for unasked: {found}")
if (n := log.count('pick: no row "Set box art for supported games not in library"')) != 2:
    problems.append(f"the row was absent {n} times, not twice (before the switch and after it)")
if "box art: choosing for 3 games not in the library" not in log:
    problems.append("the row did not open the box art window on the three games")
if "box art: finding for 3 games not in the library" not in log:
    problems.append("Find automatically did not look for the three games")
print("\n".join(problems) or "test-box-art: passed")
sys.exit(bool(problems))
PY
