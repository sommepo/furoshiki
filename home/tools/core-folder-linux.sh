#!/usr/bin/env bash
# Make one core's folder as a core's Linux zip holds it (docs/cores.md, "Inside one core zip"):
#   <out>/<id>/reader_core_<id>.so   the core, its RUNPATH $ORIGIN:$ORIGIN/lib
#   <out>/<id>/lib/                  the libraries it needs that a computer may not have, each
#                                    with RUNPATH $ORIGIN (linux-libs.sh says which are left out)
#   <out>/<id>/<data>/               its own data, where the core looks beside itself
# Unpacked into Furoshiki's program/cores/, it runs with nothing of the program's lib/.
#   tools/core-folder-linux.sh ID OUT
# OUT/lib-sources-<id>.txt (beside the core's folder, not in it) names each library of lib/ and
# the file it was copied from, as package-linux.sh's lib-sources.txt: tools/lib_licences.py reads
# it for their licences.
# The core is taken from its fork's build, as package-linux.sh takes it (PCSX2's from
# build-core-portable, READER_PCSX2_CORE names another). Every file is checked against glibc
# READER_HOME_GLIBC_MAX (2.40).
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$here/env.sh"
root="$(cd "$here/.." && pwd)"
forks="${READER_HOME_FORKS:-$root/..}"
[ $# -eq 2 ] || { echo "usage: $0 ID OUT" >&2; exit 2; }
id="$1"
out="$2/$id"
glibc_max="${READER_HOME_GLIBC_MAX:-2.40}"
strip="$READER_HOST_PREFIX/bin/x86_64-conda-linux-gnu-strip"
python="$READER_HOST_PREFIX/bin/python3"
sdl2="${HOME_SDL2_PREFIX:-$HOME/.local/share/station-reader/deps}"
. "$here/linux-libs.sh"
case "$id" in
  station) core="$forks/station/build-core/bin/reader_core_station.so" ;;
  flycast) core="$forks/flycast/build-core/reader_core_flycast.so" ;;
  ppsspp) core="$forks/ppsspp/build-core/lib/reader_core_ppsspp.so" ;;
  azahar) core="$forks/azahar/build-core/bin/Release/reader_core_azahar.so" ;;
  pcsx2) core="${READER_PCSX2_CORE:-$forks/pcsx2/build-core-portable/bin/reader_core_pcsx2.so}" ;;
  eden) core="$forks/eden/build-core/bin/reader_core_eden.so" ;;
  vita3k) core="$forks/vita3k/build-core/bin/reader_core_vita3k.so" ;;
  melonds) core="$forks/melonds/build-core/bin/reader_core_melonds.so" ;;
  xsystem4) core="$forks/xsystem4-upstream/build-core/out/reader_core_xsystem4.so" ;;
  xsystem4_rancex) core="$forks/xsystem4/build-core/out/reader_core_xsystem4_rancex.so" ;;
  xsystem4_dohna) core="$forks/xsystem4-dohna/build-core/out/reader_core_xsystem4_dohna.so" ;;
  lucifen) core="$forks/lucifen/build-core/out/reader_core_lucifen.so" ;;
  kirikiri) core="$forks/kirikiri/build-core/out/reader_core_kirikiri.so" ;;
  nscripter) core="$forks/nscripter/build-core/out/reader_core_nscripter.so" ;;
  siglus) core="$forks/siglus/build-core/out/reader_core_siglus.so" ;;
  catsystem2) core="$forks/catsystem2/build-core/out/reader_core_catsystem2.so" ;;
  ymir) core="$forks/ymir/build-core/bin/reader_core_saturn.so" ;;
  np2kai) core="$forks/np2kai/build-core/bin/reader_core_pc98.so" ;;
  openbgi) core="$forks/openbgi/build-core/out/reader_core_openbgi.so" ;;
  *) echo "core-folder-linux: no core called $id" >&2; exit 1 ;;
esac
[ -f "$core" ] || { echo "core-folder-linux: no $core: build it (its fork's tools/reader/build-core.sh)" >&2; exit 1; }
# Where the libraries are looked for while they are gathered: as tools/desktop.sh runs the build.
export LD_LIBRARY_PATH="$sdl2/lib:$READER_QT_SYSLIBS"
rm -rf "$out"
mkdir -p "$out/lib"
sources="$2/lib-sources-$id.txt"
: > "$sources"
copy_deps() {
  local name path missing
  while read -r name path; do
    [ -n "$path" ] && [ -f "$path" ] || continue
    [[ "$name" =~ $system_lib ]] && ! [[ "$name" =~ $taken_lib ]] && continue
    [ -e "$out/lib/$name" ] && continue
    install -m 644 "$(realpath "$path")" "$out/lib/$name"
    printf '%s\t%s\n' "$name" "$(realpath "$path")" >> "$sources"
  done < <(ldd "$1" | awk '$2 == "=>" && $3 ~ /^\// {print $1, $3}')
  missing="$(ldd "$1" | awk '$2 == "=>" && $3 == "not" {print $1}' | grep -E -v "$system_lib" || true)"
  if [ -n "$missing" ]; then
    echo "core-folder-linux: $1 needs what is not to be found here: $missing" >&2
    exit 1
  fi
}
install -m 644 "$core" "$out/reader_core_$id.so"
"$strip" --strip-unneeded "$out/reader_core_$id.so"
copy_deps "$core"
# What each core opens by name or reads beside itself (as package-linux.sh places them).
case "$id" in
  pcsx2)
    pcsx2_prefix="${READER_PCSX2_PREFIX:-$(env -i HOME="$HOME" bash -c '. "$1" && echo "$READER_HOST_PREFIX"' _ "$forks/pcsx2/tools/reader/env.sh")}"
    install -m 644 "$(realpath "$pcsx2_prefix/lib/libshaderc_shared.so.1")" "$out/lib/libshaderc_shared.so.1"
    printf '%s\t%s\n' libshaderc_shared.so.1 "$(realpath "$pcsx2_prefix/lib/libshaderc_shared.so.1")" >> "$sources"
    copy_deps "$pcsx2_prefix/lib/libshaderc_shared.so.1"
    mkdir -p "$out/pcsx2"
    cp -r "$forks/pcsx2/bin/resources" "$out/pcsx2/resources" ;;
  ppsspp)
    cp -r "$forks/ppsspp/assets" "$out/ppsspp"
    rm -rf "$out/ppsspp/debugger" "$out/ppsspp/reader" ;;
  vita3k) cp -r "$forks/vita3k/build-core/bin/vita3k" "$out/vita3k" ;;
  xsystem4) cp -r "$forks/xsystem4-upstream/build-core/out/xsystem4" "$out/xsystem4" ;;
  xsystem4_rancex) cp -r "$forks/xsystem4/build-core/out/xsystem4_rancex" "$out/xsystem4_rancex" ;;
  xsystem4_dohna) cp -r "$forks/xsystem4-dohna/build-core/out/xsystem4_dohna" "$out/xsystem4_dohna" ;;
esac
"$python" "$here/elf_rpath.py" '$ORIGIN:$ORIGIN/lib' "$out/reader_core_$id.so"
if compgen -G "$out/lib/*" > /dev/null; then
  "$python" "$here/elf_rpath.py" '$ORIGIN' "$out"/lib/*
fi
# Each file as it will be found where it runs: every library in lib or the computer's own, and
# none asking more of the C library than glibc_max.
bad=0
while read -r file; do
  report="$(env -i PATH=/usr/bin:/bin ldd "$file" 2>&1 || true)"
  if grep -q 'version .* not found' <<<"$report" ||
     awk '$2 == "=>" && $3 == "not" {print $1}' <<<"$report" | grep -E -q -v "$system_lib"; then
    echo "core-folder-linux: $file does not find what it needs:" >&2
    grep -E 'not found' <<<"$report" >&2
    bad=1
  fi
  newest="$(objdump -T "$file" 2>/dev/null | { grep -o 'GLIBC_[0-9.]*' || true; } | sort -uV | tail -1 | cut -d_ -f2)"
  if [ -n "$newest" ] && [ "$(printf '%s\n%s\n' "$newest" "$glibc_max" | sort -V | tail -1)" != "$glibc_max" ]; then
    echo "core-folder-linux: $file needs glibc $newest (at most $glibc_max)" >&2
    bad=1
  fi
done < <(find "$out" -type f -name '*.so*')
if grep -rlq --binary-files=text "/home/$USER/" "$out/reader_core_$id.so" 2>/dev/null; then
  echo "core-folder-linux: note: $out/reader_core_$id.so still names this machine's folders (build paths)" >&2
fi
[ "$bad" = 0 ] || exit 1
echo "$out: $(du -sh "$out" | cut -f1), $(find "$out/lib" -type f | wc -l) libraries"
