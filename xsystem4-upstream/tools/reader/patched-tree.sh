#!/usr/bin/env bash
# Copy this engine into build-tree/ and apply the patch files of reader/patches/ to the copy, never
# to the tracked files. The three build scripts build the copy.
#   tools/reader/patched-tree.sh             prints the patched engine's folder
#   tools/reader/patched-tree.sh BUILD       also empties a build folder that was made from other
#                                            sources (from before the patches), keeping its out/
# build-tree/ stands in for the top of the repository: beside the copy are links to the shared
# folders that reader/meson.build names relative to itself.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
top="$(cd "$root/.." && pwd)"
mkdir -p "$root/build-tree"
# One build at a time writes the copy.
exec 9>"$root/build-tree/.lock"
flock 9
for folder in cores home shared; do ln -sfn "$top/$folder" "$root/build-tree/$folder"; done
next="$root/build-tree/.next"
tree="$root/build-tree/xsystem4-upstream"
mkdir -p "$next" "$tree"
rsync -a --delete --exclude '/build-*' --exclude /private --exclude /subprojects/packagecache "$root/" "$next/"
for patch in "$root"/reader/patches/*.patch; do
  [ -e "$patch" ] || continue
  patch -s -p1 -d "$next" < "$patch"
done
# Only files whose content changed get a new time, so a build does again only what it must. What
# meson fetched into the copy (cglm) stays.
rsync -a --checksum --delete --exclude /subprojects/packagecache --exclude '/subprojects/cglm*/' "$next/" "$tree/"
rm -rf "$next"
if [ $# -gt 0 ] && [ -f "$1/build.ninja" ] && [ "$(cat "$1/.source" 2>/dev/null)" != "$tree" ]; then
  find "$1" -mindepth 1 -maxdepth 1 ! -name out -exec rm -rf {} +
fi
if [ $# -gt 0 ]; then mkdir -p "$1"; echo "$tree" > "$1/.source"; fi
echo "$tree"
