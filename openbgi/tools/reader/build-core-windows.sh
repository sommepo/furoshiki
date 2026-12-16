#!/usr/bin/env bash
# Build OpenBGI as a core of Furoshiki for Windows (x86-64), cross-compiled with MinGW:
# build-core-windows/out/reader_core_openbgi.dll. It cannot be run on this machine (no Wine here).
#   tools/reader/build-core-windows.sh
#
# As tools/reader/build-core.sh: the tree is copied into the build folder, the patch files of
# reader/patches/ are applied to the copy, OpenBGI's Makefile builds its libretro objects there
# with the reading layer on (BGI_READER), and they are linked with the shared libretro host
# (cores/libretro) and this core's glue into one DLL with no DLLs of its own.
#
# The compiler is the other forks' MinGW: READER_MINGW, or where home/tools/env.sh finds it.
# FreeType, Vorbis and Ogg are the static MSYS2 libraries that
# xsystem4-upstream/tools/reader/setup-windows.sh fetches (XSYSTEM4_WINDOWS_PREFIX).
# FFmpeg is built once by OpenBGI's own `make ffmpeg` (tools/mkffmpeg.py: its pinned release,
# checked against its SHA-256, with only the decoders the games' movies need), kept in
# OPENBGI_WINDOWS_FFMPEG, by default ~/.local/share/openbgi-reader/ffmpeg/win32-x86_64.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
top="$(cd "$root/.." && pwd)"
host="${XSYSTEM4_HOST_PREFIX:-$HOME/.local/share/xsystem4-reader/host}"
windows="${XSYSTEM4_WINDOWS_PREFIX:-$HOME/.local/share/xsystem4-reader/windows}/root/mingw64"
mingw="${READER_MINGW:-$(env -i HOME="$HOME" bash -c '. "$1" >/dev/null 2>&1; echo "${READER_MINGW:-}"' _ "$top/home/tools/env.sh")}"
build="${READER_CORE_WINDOWS_BUILD:-$root/build-core-windows}"
ffmpeg="${OPENBGI_WINDOWS_FFMPEG:-$HOME/.local/share/openbgi-reader/ffmpeg/win32-x86_64}"
jobs="${READER_JOBS:-4}"
[ -f "$windows/lib/libfreetype.a" ] || { echo "no Windows libraries: run xsystem4-upstream/tools/reader/setup-windows.sh" >&2; exit 1; }
t="$mingw/bin/x86_64-w64-mingw32-"
[ -x "${t}gcc-posix" ] || { echo "no MinGW compiler at $mingw: set READER_MINGW" >&2; exit 1; }
cc="${t}gcc-posix"
cxx="${t}g++-posix"
export PATH="$host/bin:$mingw/bin:$PATH"
# The compiler was unpacked from its packages, not installed: it finds its libraries here.
export LD_LIBRARY_PATH="$mingw/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
mkdir -p "$build/tmp"
export TMPDIR="$build/tmp"
limit=(systemd-run --user --scope -q -p "MemoryMax=${READER_BUILD_MEMORY_MAX:-4G}"
       -E "PATH=$PATH" -E "LD_LIBRARY_PATH=$LD_LIBRARY_PATH" -E "TMPDIR=$TMPDIR")

src="$build/tree"
mkdir -p "$src"
rsync -a --checksum --delete --exclude /build-core --exclude /build-core-windows --exclude /build-core-android \
  --exclude /reader --exclude /obj --exclude /bin --exclude /deps "$root/" "$src/"
for patch in "$root"/reader/patches/*.patch; do
  [ -e "$patch" ] || continue
  patch -s -p1 -d "$src" < "$patch"
done
# MINGW_DEPS is a prefix with an <arch>/ folder of static libraries and their pkg-config files.
mkdir -p "$build/deps"
ln -sfn "$windows" "$build/deps/x86_64"
mkdir -p "$src/deps/ffmpeg"
ln -sfn "$ffmpeg" "$src/deps/ffmpeg/win32-x86_64"
common=(PLATFORM=win32 ARCH=x86_64 "CROSS=$t" "MINGW_DEPS=$build/deps" "PKGCONF=$host/bin/pkg-config.bin")
if [ ! -f "$ffmpeg/lib/libavcodec.a" ]; then
  mkdir -p "$ffmpeg"
  "${limit[@]}" make -C "$src" "${common[@]}" "CC=$cc" ffmpeg >"$build/ffmpeg.log" 2>&1 \
    || { tail -30 "$build/ffmpeg.log" >&2; exit 1; }
fi
quiet="-Wno-clobbered -Wno-maybe-uninitialized"
"${limit[@]}" make -C "$src" -j "$jobs" "${common[@]}" "CC=$cc -DBGI_READER $quiet" libretro >"$build/make.log" 2>&1 \
  || { tail -30 "$build/make.log" >&2; exit 1; }

objects="$src/obj/libretro-win32-x86_64"
out="$build/out"
mkdir -p "$out" "$build/glue"
"$cc" -std=c99 -O2 -DBGI_READER -DBGI_WIN32 -I"$src/include" -I"$src/src/include" -I"$src/src" \
  -c "$root/reader/libretro/reader_identify.c" -o "$build/glue/reader_identify.o"
cxxflags=(-std=c++20 -O2 -DREADER_CORE -w -I"$src/src/host/libretro" -I"$top/cores" -I"$top/cores/libretro"
          -I"$top/shared")
"$cxx" "${cxxflags[@]}" -c "$root/reader/core_library/openbgi_core.cpp" -o "$build/glue/openbgi_core.o"
"$cxx" "${cxxflags[@]}" -c "$top/cores/libretro/libretro_core.cpp" -o "$build/glue/libretro_core.o"
"$cxx" "${cxxflags[@]}" -c "$top/shared/reader/core/crt.cpp" -o "$build/glue/crt.o"
mapfile -t engine < <(find "$objects" -name '*.o' | sort)
# FreeType and Vorbis with everything they need, as their pkg-config files say (MSYS2's FreeType
# takes HarfBuzz, and HarfBuzz GLib).
read -ra media <<<"$(PKG_CONFIG_LIBDIR="$windows/lib/pkgconfig" "$host/bin/pkg-config.bin" --static --libs \
  --define-variable=prefix="$windows" freetype2 vorbisfile)"
# Only reader_core_get is exported (it is marked so in the glue); the rest stays inside.
"${limit[@]}" "$cxx" -shared -o "$out/reader_core_openbgi.dll" "${engine[@]}" "$build/glue"/*.o \
  -L"$ffmpeg/lib" -lavformat -lavcodec -lswscale -lswresample -lavutil \
  -Wl,-Bstatic "${media[@]}" -lstdc++ -lwinpthread -Wl,-Bdynamic \
  -lopengl32 -lgdi32 -luser32 -lshell32 -ladvapi32 -lole32 -luuid -lbcrypt -lwinmm -lws2_32 -lsecur32 -ldwrite \
  -lshlwapi -lusp10 -lrpcrt4 -static-libgcc -static-libstdc++
"${t}strip" --strip-unneeded "$out/reader_core_openbgi.dll"
echo "$out/reader_core_openbgi.dll"
