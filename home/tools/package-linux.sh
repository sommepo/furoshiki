#!/usr/bin/env bash
# Make a folder of the Linux build that runs on another Linux computer (the Batocera box among
# them): the program, the libraries it needs that such a computer may not have (Qt, SDL 2, the
# compiler's C++ runtime, and what those need), Qt's plugins, the cores (cores/: each fork's
# tools/reader/build-core.sh; PPSSPP's assets in cores/ppsspp and PCSX2's resources in
# cores/pcsx2/resources, where those cores look), a start script; and a tarball of it.
#   tools/package-linux.sh
# Output: build-desktop/package/Furoshiki/, build-desktop/package/Furoshiki-linux.tar.gz, and its
# sha256sum checksum Furoshiki-linux.tar.gz.sha256 (verified by Batocera's furoshiki-update).
# The executable inside retains the legacy name reader-home for compatibility with existing
# installs and launchers.
#   Furoshiki/reader-home      the start script (arguments as the program's: --play FILE, --window)
#   Furoshiki/reader-home.bin  the program
#   Furoshiki/lib, plugins     its libraries and Qt's plugins
#   Furoshiki/cores            the cores (their libraries are in lib too)
#   Furoshiki/VERSION          the commit and the day it was made
# A tarball, not an AppImage: an AppImage needs FUSE where it runs (or unpacks itself into /tmp
# at every start), and it could not be added to: the folder takes cores, as the Windows zip's
# does, and the box keeps it in /userdata unpacked.
# What it leaves to the computer: the C library, the graphics drivers and their libraries (GL,
# EGL, Vulkan, DRM, VA), X11 and xcb (but xcb's utility libraries), the sound servers' libraries, D-Bus, fontconfig and
# FreeType: those must be the computer's own. Every library it takes is checked to ask no more
# of the C library than glibc 2.40 (READER_HOME_GLIBC_MAX; Batocera 42 has 2.40).
# READER_HOME_LINUX_BUILD names another build folder; READER_HOME_FORKS another checkout whose
# forks' core builds are taken (default: this one); READER_HOME_PACKAGE_CORES the cores to take
# (default "station flycast ppsspp azahar pcsx2 eden", and vita3k and melonds once their cores are built; a package
# for others leaves eden out).
# PCSX2's core is taken from pcsx2/build-core-portable (READER_PCSX2_CORE names another): its
# usual build is made for this machine's processor (-march=native) and stops on another one
# with "illegal instruction". Build it so with
#   READER_CORE_BUILD_DIR=$PWD/build-core-portable READER_CORE_CMAKE_ARGS=-DDISABLE_ADVANCE_SIMD=ON tools/reader/build-core.sh
# in the PCSX2 fork (upstream's own setting for builds that go to other computers).
# A published package (READER_HOME_PUBLIC=1 or HOME_PUBLIC=1: tools/build-desktop.sh's
# build-desktop-public, a HOME_PUBLIC build): Eden's core is never taken, the licences, notices,
# the source offer and README.txt go in (FUROSHIKI_VERSION and FUROSHIKI_COMMIT, which the
# release script sets), and tools/release-check.py checks the folder and the tarball.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# READER_HOME_WEB=1: package the Qt WebEngine build (build-desktop-web) so the dictionary popup
# renders with themes and custom CSS as on Windows, bundling QtWebEngineProcess and its resources.
web="${READER_HOME_WEB:-0}"
if [ "$web" = 1 ]; then
  export READER_QT_LINUX="${READER_HOME_WEB_QT:-$HOME/.local/share/furoshiki-qt/6.9.3/gcc_64}"
fi
. "$here/env.sh"
root="$(cd "$here/.." && pwd)"
public="${READER_HOME_PUBLIC:-${HOME_PUBLIC:-0}}"
# READER_HOME_EDEN=1: a build with Eden's core (build-desktop-eden, tools/build-desktop.sh's), never published: a
# published package that keeps Eden's core, checked with release-check.py --eden.
edenbuild="${READER_HOME_EDEN:-0}"
[ "$edenbuild" = 1 ] && public=1
build="${READER_HOME_LINUX_BUILD:-$root/build-desktop$([ "$edenbuild" = 1 ] && echo -eden || { [ "$public" = 1 ] && echo -public; } || true)$([ "$web" = 1 ] && echo -web || true)}"
if [ "$public" = 1 ] && ! grep -qx "HOME_PUBLIC:BOOL=ON" "$build/CMakeCache.txt" 2>/dev/null; then
  echo "package-linux: $build is not a published build (HOME_PUBLIC): tools/build-desktop.sh with READER_HOME_PUBLIC=1" >&2
  exit 1
fi
forks="${READER_HOME_FORKS:-$root/..}"
# Eden's core is dev-only and must never be included in a published package. Nor are the PC
# engine cores: xsystem4, openbgi, lucifen, nscripter, siglus and pc98 are published only as their own zips for Settings › Cores
# (tools/publish/build-core-zips.sh; release-check.py refuses them in a package).
# xsystem4_rancex (the Rance X fork) and xsystem4_dohna (Dohna Dohna) are never published: name them
# in READER_HOME_PACKAGE_CORES to have them in a dev package.
eden=""
{ [ "$public" != 1 ] || [ "$edenbuild" = 1 ]; } && [ -d "$forks/eden" ] && eden=" eden"
if [ "${READER_HOME_NO_CORES:-0}" = 1 ]; then
  cores_wanted=""
else
  cores_wanted="${READER_HOME_PACKAGE_CORES:-station flycast ppsspp azahar pcsx2$eden$([ -f "$forks/vita3k/build-core/bin/reader_core_vita3k.so" ] && echo " vita3k" || true)$([ -f "$forks/melonds/build-core/bin/reader_core_melonds.so" ] && echo " melonds" || true)$([ "$public" != 1 ] && [ -f "$forks/xsystem4-upstream/build-core/out/reader_core_xsystem4.so" ] && echo " xsystem4" || true)$([ "$public" != 1 ] && [ -f "$forks/openbgi/build-core/out/reader_core_openbgi.so" ] && echo " openbgi" || true)}"
fi
if [ "$public" = 1 ] && [ "$edenbuild" != 1 ] && [[ " $cores_wanted " == *" eden "* ]]; then
  echo "package-linux: Eden's core is never in a published package" >&2
  exit 1
fi
glibc_max="${READER_HOME_GLIBC_MAX:-2.40}"
out="$build/package/Furoshiki"
strip="$READER_HOST_PREFIX/bin/x86_64-conda-linux-gnu-strip"
python="$READER_HOST_PREFIX/bin/python3"
sdl2="${HOME_SDL2_PREFIX:-$HOME/.local/share/station-reader/deps}"
weston="${READER_WESTON_PREFIX:-$HOME/.local/share/ppsspp-reader/weston}"
[ -x "$build/reader-home" ] || { echo "no $build/reader-home: run tools/build-desktop.sh first" >&2; exit 1; }
# Where the libraries are looked for while they are gathered: as tools/desktop.sh runs the build.
export LD_LIBRARY_PATH="$sdl2/lib:$READER_QT_LINUX/lib:$READER_QT_SYSLIBS:$weston/lib"
# The computer's own libraries, which are never taken, and the exceptions (linux-libs.sh).
. "$here/linux-libs.sh"

core_file() {
  case "$1" in
    station) echo "$forks/station/build-core/bin/reader_core_station.so" ;;
    flycast) echo "$forks/flycast/build-core/reader_core_flycast.so" ;;
    ppsspp) echo "$forks/ppsspp/build-core/lib/reader_core_ppsspp.so" ;;
    azahar) echo "$forks/azahar/build-core/bin/Release/reader_core_azahar.so" ;;
    pcsx2) echo "${READER_PCSX2_CORE:-$forks/pcsx2/build-core-portable/bin/reader_core_pcsx2.so}" ;;
    eden) echo "$forks/eden/build-core/bin/reader_core_eden.so" ;;
    vita3k) echo "$forks/vita3k/build-core/bin/reader_core_vita3k.so" ;;
    melonds) echo "$forks/melonds/build-core/bin/reader_core_melonds.so" ;;
    xsystem4) echo "$forks/xsystem4-upstream/build-core/out/reader_core_xsystem4.so" ;;
    xsystem4_rancex) echo "$forks/xsystem4/build-core/out/reader_core_xsystem4_rancex.so" ;;
    xsystem4_dohna) echo "$forks/xsystem4-dohna/build-core/out/reader_core_xsystem4_dohna.so" ;;
    lucifen) echo "$forks/lucifen/build-core/out/reader_core_lucifen.so" ;;
    kirikiri) echo "$forks/kirikiri/build-core/out/reader_core_kirikiri.so" ;;
    nscripter) echo "$forks/nscripter/build-core/out/reader_core_nscripter.so" ;;
    siglus) echo "$forks/siglus/build-core/out/reader_core_siglus.so" ;;
    catsystem2) echo "$forks/catsystem2/build-core/out/reader_core_catsystem2.so" ;;
    ymir) echo "$forks/ymir/build-core/bin/reader_core_saturn.so" ;;
    pc98) echo "$forks/np2kai/build-core/bin/reader_core_pc98.so" ;;
    openbgi) echo "$forks/openbgi/build-core/out/reader_core_openbgi.so" ;;
    # The cores that use the computer's own emulators (cores/retro/build.sh). The ones with a window of
    # their own need cores/external/start, which the computer they go to supplies.
    gba|md|nes|pce|wii|gc|ps3|xbox|app) echo "$root/../cores/retro/build-core/bin/reader_core_$1.so" ;;
    *) echo "package-linux: no core called $1" >&2; return 1 ;;
  esac
}

rm -rf "$out"
mkdir -p "$out/lib" "$out/cores"
# Where each library in lib came from (name, file): its licence is looked up from there.
sources="$build/package/lib-sources.txt"
: > "$sources"
# Every library a file needs (ldd follows them all), but the computer's own.
copy_deps() {
  local name path missing
  while read -r name path; do
    [ -n "$path" ] && [ -f "$path" ] || continue
    [[ "$name" =~ $system_lib ]] && ! [[ "$name" =~ $taken_lib ]] && continue
    [ -e "$out/lib/$name" ] && continue
    install -m 644 "$(realpath "$path")" "$out/lib/$name"
    printf '%s\t%s\n' "$name" "$(realpath "$path")" >> "$sources"
  done < <(ldd "$1" | awk '$2 == "=>" && $3 ~ /^\// {print $1, $3}')
  # One of the computer's own may be missing here (it is not taken); any other must be found.
  missing="$(ldd "$1" | awk '$2 == "=>" && $3 == "not" {print $1}' | grep -E -v "$system_lib" || true)"
  if [ -n "$missing" ]; then
    echo "package-linux: $1 needs what is not to be found here: $missing" >&2
    exit 1
  fi
}

install -m 755 "$build/reader-home" "$out/reader-home.bin"
# The program that replays script recordings with no game, for people who write game scripts
# (the scripts repository's tools/replay.py finds it here; shared/reader/core/recording.h).
if [ -x "$build/reader-replay" ]; then
  install -m 755 "$build/reader-replay" "$out/furoshiki-replay"
  "$strip" --strip-unneeded "$out/furoshiki-replay"
fi
# Frida's frida-inject, which runs Agent's scripts (tools/fetch-hooks.sh linux
# fetches it into the build folder). Without it the program fetches it at first use.
if [ -f "$build/hooks/frida-inject" ]; then
  mkdir -p "$out/hooks"
  install -m 755 "$build/hooks/frida-inject" "$out/hooks/frida-inject"
  install -m 644 "$build/hooks/frida-COPYING.txt" "$out/hooks/frida-COPYING.txt"
fi
"$strip" --strip-unneeded "$out/reader-home.bin"
copy_deps "$build/reader-home"
# SDL 2 here is sdl2-compat, which opens SDL 3 by name at start: taken whatever cores are packed
# (it used to come in only as a need of PCSX2's core, and a package without that core stopped).
if [ -f "$out/lib/libSDL2-2.0.so.0" ] && grep -q --binary-files=text 'libSDL3.so.0' "$out/lib/libSDL2-2.0.so.0" &&
   [ ! -e "$out/lib/libSDL3.so.0" ]; then
  install -m 644 "$(realpath "$sdl2/lib/libSDL3.so.0")" "$out/lib/libSDL3.so.0"
  printf '%s\t%s\n' libSDL3.so.0 "$(realpath "$sdl2/lib/libSDL3.so.0")" >> "$sources"
  copy_deps "$sdl2/lib/libSDL3.so.0"
fi
# Qt's plugins: X11 (with its GL and EGL ways of drawing), the offscreen platform for tests,
# the picture formats of covers, and TLS for the network.
for plugin in platforms/libqxcb.so platforms/libqoffscreen.so \
              xcbglintegrations/libqxcb-glx-integration.so xcbglintegrations/libqxcb-egl-integration.so \
              imageformats/libqjpeg.so imageformats/libqgif.so imageformats/libqico.so imageformats/libqsvg.so imageformats/libqwebp.so \
              tls/libqopensslbackend.so tls/libqcertonlybackend.so; do
  [ -f "$READER_QT_LINUX/plugins/$plugin" ] || continue
  mkdir -p "$out/plugins/$(dirname "$plugin")"
  install -m 644 "$READER_QT_LINUX/plugins/$plugin" "$out/plugins/$plugin"
  copy_deps "$READER_QT_LINUX/plugins/$plugin"
done
# Qt WebEngine: its helper process, its resources and locales, where qt.conf below says.
if [ "$web" = 1 ]; then
  mkdir -p "$out/libexec" "$out/translations"
  install -m 755 "$READER_QT_LINUX/libexec/QtWebEngineProcess" "$out/libexec/QtWebEngineProcess"
  copy_deps "$READER_QT_LINUX/libexec/QtWebEngineProcess"
  cp -r "$READER_QT_LINUX/resources" "$out/resources"
  cp -r "$READER_QT_LINUX/translations/qtwebengine_locales" "$out/translations/qtwebengine_locales"
fi
for key in $cores_wanted; do
  core="$(core_file "$key")"
  if [ ! -f "$core" ]; then
    echo "package-linux: no $key core at $core: build it (its fork's tools/reader/build-core.sh)" >&2
    exit 1
  fi
  if [ "$key" = pcsx2 ] && grep -q -- '-march=native' "$(dirname "$core")/../build.ninja" 2>/dev/null; then
    echo "package-linux: $core is built for this processor only (-march=native): see the head of this script" >&2
    exit 1
  fi
  install -m 644 "$core" "$out/cores/$(basename "$core")"
  "$strip" --strip-unneeded "$out/cores/$(basename "$core")"
  copy_deps "$core"
done
# PCSX2's core opens Vulkan's shader compiler by name (libshaderc_shared.so.1): from PCSX2's
# own prefix, read without the Flycast fork's environment this script has.
if [ -f "$out/cores/reader_core_pcsx2.so" ]; then
  pcsx2_prefix="${READER_PCSX2_PREFIX:-$(env -i HOME="$HOME" bash -c '. "$1" && echo "$READER_HOST_PREFIX"' _ "$root/../pcsx2/tools/reader/env.sh")}"
  shaderc="$pcsx2_prefix/lib/libshaderc_shared.so.1"
  [ -f "$shaderc" ] || { echo "package-linux: no $shaderc" >&2; exit 1; }
  install -m 644 "$(realpath "$shaderc")" "$out/lib/libshaderc_shared.so.1"
  printf '%s\t%s\n' libshaderc_shared.so.1 "$(realpath "$shaderc")" >> "$sources"
  copy_deps "$shaderc"
  mkdir -p "$out/cores/pcsx2"
  cp -r "$forks/pcsx2/bin/resources" "$out/cores/pcsx2/resources"
fi
# PPSSPP's assets beside its core (its fonts, the PSP's flash0, compat.ini; not the profiles,
# which the program carries).
if [ -f "$out/cores/reader_core_ppsspp.so" ]; then
  cp -r "$forks/ppsspp/assets" "$out/cores/ppsspp"
  rm -rf "$out/cores/ppsspp/debugger" "$out/cores/ppsspp/reader"
fi
# SDL's mappings of controllers it has none of its own for (SDL_GameControllerDB, zlib licence;
# publish/NOTICES.md), beside the program, which reads it at start.
install -m 644 "$root/../ppsspp/assets/gamecontrollerdb.txt" "$out/gamecontrollerdb.txt"
# Vita3K's data and built-in shaders beside its core.
if [ -f "$out/cores/reader_core_vita3k.so" ]; then
  cp -r "$forks/vita3k/build-core/bin/vita3k" "$out/cores/vita3k"
fi
# The System 4 cores' shaders and fonts beside each, where the core looks for them.
if [ -f "$out/cores/reader_core_xsystem4.so" ]; then
  cp -r "$forks/xsystem4-upstream/build-core/out/xsystem4" "$out/cores/xsystem4"
fi
if [ -f "$out/cores/reader_core_xsystem4_rancex.so" ]; then
  cp -r "$forks/xsystem4/build-core/out/xsystem4_rancex" "$out/cores/xsystem4_rancex"
fi
if [ -f "$out/cores/reader_core_xsystem4_dohna.so" ]; then
  cp -r "$forks/xsystem4-dohna/build-core/out/xsystem4_dohna" "$out/cores/xsystem4_dohna"
fi
# This machine's folders out of the files' search paths: each finds its libraries in lib.
"$python" "$here/elf_rpath.py" '$ORIGIN/lib' "$out/reader-home.bin"
if compgen -G "$out/cores/*.so" > /dev/null; then
  "$python" "$here/elf_rpath.py" '$ORIGIN/../lib' "$out"/cores/*.so
fi
"$python" "$here/elf_rpath.py" '$ORIGIN' "$out"/lib/*
find "$out/plugins" -name '*.so' -exec "$python" "$here/elf_rpath.py" '$ORIGIN/../../lib' {} +
if [ "$web" = 1 ]; then "$python" "$here/elf_rpath.py" '$ORIGIN/../lib' "$out/libexec/QtWebEngineProcess"; fi
# Each file again as it will be found where the package runs, with nothing of this machine's
# folders: every library it needs in lib or the computer's own, and of a version that has
# what it asks for (two builds can bring the same library in versions of different ages; the
# first one taken is kept).
elfs="$(find "$out" -type f \( -name '*.so*' -o -name 'reader-home.bin' -o -name 'QtWebEngineProcess' \))"
bad=0
while read -r file; do
  report="$(env -i PATH=/usr/bin:/bin LD_LIBRARY_PATH="$out/lib" ldd "$file" 2>&1 || true)"
  if grep -q 'version .* not found' <<<"$report" ||
     awk '$2 == "=>" && $3 == "not" {print $1}' <<<"$report" | grep -E -q -v "$system_lib"; then
    echo "package-linux: ${file#"$out"/}:" >&2
    grep -E 'not found' <<<"$report" >&2
    bad=1
  fi
done <<<"$elfs"
[ "$bad" = 0 ] || exit 1
# What the C library must have: no newer than glibc_max.
newest="$(while read -r file; do objdump -T "$file" 2>/dev/null | grep -o 'GLIBC_[0-9.]*'; done <<<"$elfs" | sort -u -V | tail -1)"
newest="${newest#GLIBC_}"
if [ "$(printf '%s\n%s\n' "$newest" "$glibc_max" | sort -V | tail -1)" != "$glibc_max" ]; then
  echo "package-linux: a file wants glibc $newest, newer than $glibc_max:" >&2
  while read -r file; do objdump -T "$file" 2>/dev/null | grep -q "GLIBC_$newest" && echo "  $file" >&2; done <<<"$elfs"
  exit 1
fi
cat > "$out/qt.conf" <<'CONF'
[Paths]
Prefix = .
Plugins = plugins
LibraryExecutables = libexec
Data = .
Translations = translations
CONF
cat > "$out/reader-home" <<'SCRIPT'
#!/bin/sh
# Furoshiki (reader-home) from this folder, with the libraries it carries. Arguments are the
# program's: --play FILE plays a game at once, --window keeps it out of full screen.
here="$(dirname "$(readlink -f "$0")")"
export LD_LIBRARY_PATH="$here/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# The program takes this folder out again for the programs it starts (curl): see main.cpp.
export FUROSHIKI_PACKAGE_LIB="$here/lib"
export QT_PLUGIN_PATH="$here/plugins"
# X11 where there is a display (Wayland has not been tried); the PlayStation's core draws
# through EGL there.
[ -n "${QT_QPA_PLATFORM:-}" ] || { [ -n "${DISPLAY:-}" ] && export QT_QPA_PLATFORM=xcb; }
export USE_EGL_X11="${USE_EGL_X11:-1}"
# Qt WebEngine's popup (a package made with it): Chromium's sandbox will not run as root (the
# Batocera box runs everything as root).
if [ -x "$here/libexec/QtWebEngineProcess" ]; then
  export QTWEBENGINEPROCESS_PATH="$here/libexec/QtWebEngineProcess"
  export QTWEBENGINE_RESOURCES_PATH="$here/resources" QTWEBENGINE_LOCALES_PATH="$here/translations/qtwebengine_locales"
  [ "$(id -u)" = 0 ] && export QTWEBENGINE_DISABLE_SANDBOX=1
fi
exec "$here/reader-home.bin" "$@"
SCRIPT
chmod 755 "$out/reader-home"
# A published package: the licences (publish/NOTICES.md says which is which), the notices, where
# its source is, and what a new user reads first.
if [ "$public" = 1 ]; then
  src="$root/.."
  licenses="$out/licenses"
  mkdir -p "$licenses"
  install -m 644 "$root/COPYING" "$out/COPYING.txt"
  install -m 644 "$root/publish/NOTICES.md" "$out/NOTICES.txt"
  sed -e "s/@VERSION@/${FUROSHIKI_VERSION:-(a build of the repository)}/g" \
      -e "s/@COMMIT@/${FUROSHIKI_COMMIT:-(not a release build)}/g" \
      -e "s#https://github.com/sommepo/furoshiki\$#https://github.com/${FUROSHIKI_SOURCE_REPO:-sommepo/furoshiki}#" \
      "$root/publish/SOURCE.txt" > "$out/SOURCE.txt"
  sed -e "s/@VERSION@/${FUROSHIKI_VERSION:-(a build of the repository)}/g" "$root/publish/README-linux.txt" > "$out/README.txt"
  lic() { [ -f "$2" ] || { echo "package-linux: no licence file $2" >&2; exit 1; }; install -m 644 "$2" "$licenses/$1"; }
  # Each core's licence, the libraries each fork bundles (third-party/<fork>.txt), the fonts, the names data.
  cores=""
  for core in "$out"/cores/reader_core_*.so; do
    [ -f "$core" ] || continue
    core="$(basename "$core" .so)"; cores="$cores${cores:+,}${core#reader_core_}"
  done
  if [ -n "$cores" ]; then
    "$python" "$here/licences.py" --platform linux --root "$src" --forks "$forks" \
      --out "$licenses" --cores "$cores"
  else
    "$python" "$here/licences.py" --platform linux --root "$src" --forks "$forks" \
      --out "$licenses" --no-cores
  fi
  lic OFL-DotGothic16.txt "$root/fonts/OFL-DotGothic16.txt"
  # SDL 2 here is sdl2-compat over SDL 3 (conda-forge's), both under the zlib licence.
  lic SDL2-LICENSE.txt "$(ls "$sdl2"/share/licenses/sdl2-compat/LICENSE.txt "$sdl2"/share/licenses/SDL2/LICENSE.txt 2>/dev/null | head -1)"
  [ -f "$sdl2/share/licenses/SDL3/LICENSE.txt" ] && lic SDL3-LICENSE.txt "$sdl2/share/licenses/SDL3/LICENSE.txt"
  lic QuaZip-COPYING.txt "$build/_deps/reader_quazip-src/COPYING"
  lic Opus-COPYING.txt "$build/_deps/reader_opus-src/COPYING"
  [ -f "$out/cores/reader_core_station.so" ] && lic DuckStation-LICENSE.txt "$src/station/LICENSE"
  [ -f "$out/cores/reader_core_pcsx2.so" ] && lic PCSX2-COPYING.GPLv3.txt "$src/pcsx2/COPYING.GPLv3"
  [ -f "$out/cores/reader_core_pcsx2.so" ] && lic PCSX2-ThirdPartyLicenses.html "$src/pcsx2/bin/docs/ThirdPartyLicenses.html"
  [ -f "$out/cores/reader_core_ppsspp.so" ] && lic PPSSPP-LICENSE.txt "$src/ppsspp/LICENSE.TXT"
  [ -f "$out/cores/reader_core_flycast.so" ] && lic Flycast-LICENSE.txt "$src/flycast/LICENSE"
  [ -f "$out/cores/reader_core_azahar.so" ] && lic Azahar-license.txt "$src/azahar/license.txt"
  [ -f "$out/cores/reader_core_vita3k.so" ] && lic Vita3K-COPYING.txt "$src/vita3k/COPYING.txt"
  [ -f "$out/cores/reader_core_melonds.so" ] && lic melonDS-COPYING.txt "$src/melonds/LICENSE"
  [ -f "$out/cores/reader_core_xsystem4.so" ] && lic xsystem4-COPYING.txt "$src/xsystem4-upstream/COPYING"
  [ -f "$out/cores/reader_core_xsystem4_rancex.so" ] && lic xsystem4-rancex-COPYING.txt "$src/xsystem4/COPYING"
  [ -f "$out/cores/reader_core_xsystem4_dohna.so" ] && lic xsystem4-dohna-COPYING.txt "$src/xsystem4-dohna/COPYING"
  [ -f "$out/cores/reader_core_openbgi.so" ] && lic OpenBGI-LICENSE.txt "$src/openbgi/LICENSE"
  [ -f "$out/hooks/frida-COPYING.txt" ] && lic Frida-COPYING.txt "$out/hooks/frida-COPYING.txt"
  # Every library in lib: its package's licence and texts (licenses/LIBRARIES.txt and
  # licenses/libraries/), from where it came from; a library with none found stops the package.
  "$python" "$here/lib_licences.py" "$sources" "$licenses" --qt-licence "$root/publish/licenses/LGPL-3.0.txt" \
    --pcsx2-licences "$src/pcsx2/bin/docs/ThirdPartyLicenses.html"
fi
{
  echo "Furoshiki (reader-home) for Linux, x86-64"
  # An export (public-tree.py export) is no Git checkout: the release names its commit.
  if [ -n "${FUROSHIKI_COMMIT:-}" ]; then
    echo "commit ${FUROSHIKI_COMMIT}${FUROSHIKI_VERSION:+ (v$FUROSHIKI_VERSION)}"
  elif git -C "$root" rev-parse --short HEAD >/dev/null 2>&1; then
    echo "commit $(git -C "$root" rev-parse --short HEAD)$(git -C "$root" diff --quiet HEAD -- . ../cores ../shared || echo ' (with changes)')"
  else
    echo "commit (not a Git checkout)"
  fi
  echo "made $(date -u +%Y-%m-%dT%H:%MZ), needs glibc $newest or newer"
  echo "cores: ${cores_wanted:-none}"
} > "$out/VERSION"
(cd "$out/.." && rm -f Furoshiki-linux.tar.gz Furoshiki-linux.tar.gz.sha256 &&
  tar --owner=0 --group=0 -czf Furoshiki-linux.tar.gz Furoshiki &&
  sha256sum Furoshiki-linux.tar.gz > Furoshiki-linux.tar.gz.sha256)
if [ "$public" = 1 ]; then
  # A build with Eden's core has its own rules; a package made without cores must hold none.
  check_mode=()
  if [ "$edenbuild" = 1 ]; then
    check_mode=(--eden)
  elif [ "${READER_HOME_NO_CORES:-0}" = 1 ]; then
    check_mode=(--no-cores)
  fi
  "$python" "$here/release-check.py" "${check_mode[@]}" --folder "$out"
  "$python" "$here/release-check.py" "${check_mode[@]}" "$out/../Furoshiki-linux.tar.gz"
fi
cat "$out/VERSION"
du -sh "$out" "$out/../Furoshiki-linux.tar.gz"
