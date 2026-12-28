#!/usr/bin/env bash
# Plays the made-up games (reader/tests/made_up.txt for NScripter, made_up_pons.txt for Ponscripter)
# from the .commands files beside them and compares
# what the reading layer had with the .expected files. --write keeps the new output.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
tests="$here/../../reader/tests"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir "$work/made_up" "$work/made_up_pons"
iconv -f UTF-8 -t CP932 "$tests/made_up.txt" >"$work/made_up/0.txt"
# Ponscripter's script is UTF-8 with every byte changed.
python3 -c 'import sys; sys.stdout.buffer.write(bytes(b ^ 0x84 for b in open(sys.argv[1], "rb").read()))' \
  "$tests/made_up_pons.txt" >"$work/made_up_pons/pscript.dat"
for game in made_up made_up_pons; do
  grep -v '^#' "$tests/$game.commands" | timeout 60 "$here/play.sh" "$work/$game" "$work/saves-$game" 2>/dev/null |
    grep -v ' ms each' | sed -E 's/[０-９]+月[０-９ 　]+日[　 ]*[０-９]+時[０-９]+分/(time)/' >"$work/out-$game"
  if [ "${1:-}" = --write ]; then
    cp "$work/out-$game" "$tests/$game.expected"
  fi
  diff -u "$tests/$game.expected" "$work/out-$game" && echo "$game reads as expected"
done
