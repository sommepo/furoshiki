#!/usr/bin/env bash
# Bring in ARMSX2's own source at one of its releases, without this fork's changes:
#   tools/reader/import-upstream.sh TAG
# Only the parts that Furoshiki's core is built from are taken (the list below); ARMSX2's apps, its
# iOS, Qt and libretro programs and its tests are not. The fork's own files (reader/, tools/reader/,
# the guides) are left alone. Its edits to ARMSX2's files (the "Reader fork" comments) are
# overwritten: AGENTS.md, "Updating from ARMSX2", says how to put them back with a three-way merge.
set -euo pipefail
tag="${1:?usage: import-upstream.sh TAG}"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
clone="${READER_ARMSX2_CLONE:-$HOME/.cache/armsx2-upstream}"
android=platforms/android/app/src/main/cpp
parts=(COPYING.GPLv3 cmake common pcsx2 bin/docs bin/resources bin/resources-overlay
  3rdparty/include 3rdparty/libretro 3rdparty/rcheevos
  "$android/CMakeLists.txt" "$android/cmake" "$android/native-lib.cpp" "$android/native-lib.h"
  "$android/3rdparty")
[ -d "$clone/.git" ] || git init -q "$clone"
git -C "$clone" fetch -q --filter=blob:none https://github.com/ARMSX2/ARMSX2 "refs/tags/$tag:refs/tags/$tag"
for part in "${parts[@]}"; do rm -rf "${root:?}/$part"; done
git -C "$clone" archive "$tag" -- "${parts[@]}" | tar -x -C "$root"
git -C "$clone" show "$tag:README.md" > "$root/README.armsx2.md"
# Not used by the core's build: the app's Discord, frame generation, screen shader and film parts.
rm -rf "$root/$android/3rdparty/"{librashader,dxbc,miniupnpc,ffmpeg}
echo "ARMSX2 $tag ($(git -C "$clone" rev-parse "$tag^{commit}")) is in $root"
