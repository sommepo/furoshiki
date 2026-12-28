#!/usr/bin/env bash
# Play a game without a window, from commands on standard input (reader/tests/play.cpp):
#   tools/reader/play.sh <the game's folder> <a folder for its saves> <<<'until 600
#   text
#   picture /tmp/a.ppm'
# Links the objects of the last tools/reader/build-core.sh linux.
set -euo pipefail
. "$(dirname "${BASH_SOURCE[0]}")/env.sh" linux
program="$build/play"
source="$root/reader/tests/play.cpp"
objects=()
for object in "$build"/objects/*.o; do
  case "$object" in
    */nscripter_libretro.o | */nscripter_core.o | */libretro_core.o | */crt.o) ;;
    *) objects+=("$object") ;;
  esac
done
if [ ! -x "$program" ] || [ -n "$(find "$source" "${objects[@]}" -newer "$program" | head -1)" ]; then
  "$cxx" -std=c++20 -O1 -g -w "${more[@]}" -I"$root/reader/engine" "$source" "${objects[@]}" -o "$program" -L"$prefix/lib" \
    -lSDL2_mixer -lSDL2_ttf -lSDL2_image -lfreetype -lSDL2 -lbz2 -llua -lpthread -ldl -lm \
    -static-libstdc++ -static-libgcc 2>&1 | grep -v tmpnam | grep -E 'error|undefined' >&2 || true
fi
mkdir -p "$2"
exec systemd-run --user --scope -q -p MemoryMax=${READER_PLAY_MEMORY:-2G} ${READER_PLAY_WITH:-} "$program" "$1" "$2"
