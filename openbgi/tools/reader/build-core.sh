#!/usr/bin/env bash
# Build OpenBGI as a core of Furoshiki (Linux): build-core/out/reader_core_openbgi.so.
# Copy it into the program's cores folder (home/tools/desktop.sh links it there).
#   tools/reader/build-core.sh
#
# The tree is copied into the build folder and the patch files of reader/patches/ are applied to
# the copy, never to the tree. OpenBGI's own Makefile builds its libretro core there with the
# reading layer on (BGI_READER: src/core/reader_text.c and the "Reader fork" hooks); its objects
# are then linked with the libretro host every libretro-made core shares (cores/libretro) and
# this core's glue (reader/core_library/openbgi_core.cpp).
#
# The toolchain and libraries are the conda prefix the System 4 cores use (XSYSTEM4_HOST_PREFIX,
# by default ~/.local/share/xsystem4-reader/host: gcc, pkg-config, FreeType, libvorbisfile, EGL
# and X11 for the libretro host).
# The movie decoder takes FFmpeg's static libraries from the Vita3K core's build
# (vita3k/build-core/external/ffmpeg, FFmpeg 7), or from OPENBGI_FFMPEG_LIB and
# OPENBGI_FFMPEG_INCLUDE.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
top="$(cd "$root/.." && pwd)"
host="${XSYSTEM4_HOST_PREFIX:-$HOME/.local/share/xsystem4-reader/host}"
build="${READER_CORE_BUILD_DIR:-$root/build-core}"
jobs="${READER_JOBS:-4}"
ff_lib="${OPENBGI_FFMPEG_LIB:-$top/vita3k/build-core/external/ffmpeg/lib}"
ff_include="${OPENBGI_FFMPEG_INCLUDE:-$top/vita3k/external/ffmpeg/include}"
export PATH="$host/bin:$PATH"
export PKG_CONFIG_PATH="$host/lib/pkgconfig:$host/share/pkgconfig"
cc="$host/bin/x86_64-conda-linux-gnu-gcc"
cxx="$host/bin/x86_64-conda-linux-gnu-g++"
if [ ! -f "$ff_lib/libavcodec.a" ]; then
  echo "no FFmpeg libraries in $ff_lib: build the Vita3K core first (vita3k/tools/reader/build-core.sh), or set OPENBGI_FFMPEG_LIB" >&2
  exit 1
fi
mkdir -p "$build"
export TMPDIR="$build/tmp"
mkdir -p "$TMPDIR"
limit=(systemd-run --user --scope -q -p "MemoryMax=${READER_BUILD_MEMORY_MAX:-4G}" -E PATH -E PKG_CONFIG_PATH -E TMPDIR)

# The tree, patched. Objects already built stay (make rebuilds what changed): the copy keeps the
# files' times when their content is the same.
src="$build/tree"
mkdir -p "$src"
rsync -a --checksum --delete --exclude /build-core --exclude /build-core-windows --exclude /build-core-android \
  --exclude /reader --exclude /obj --exclude /bin --exclude /deps "$root/" "$src/"
for patch in "$root"/reader/patches/*.patch; do
  [ -e "$patch" ] || continue
  patch -s -p1 -d "$src" < "$patch"
done
mkdir -p "$src/deps/ffmpeg/posix-x86_64"
ln -sfn "$ff_lib" "$src/deps/ffmpeg/posix-x86_64/lib"
ln -sfn "$ff_include" "$src/deps/ffmpeg/posix-x86_64/include"

# Warnings that this compiler (gcc 16) gives on upstream's code, which upstream's -Werror stops at.
quiet="-Wno-clobbered -Wno-maybe-uninitialized"
"${limit[@]}" make -C "$src" -j "$jobs" libretro "CC=$cc -DBGI_READER $quiet" PKG_CONFIG=pkg-config PKGCONF=pkg-config >"$build/make.log" 2>&1 \
  || { tail -30 "$build/make.log" >&2; exit 1; }

objects="$src/obj/libretro-posix-x86_64"
out="$build/out"
mkdir -p "$out" "$build/glue"
"$cc" -std=c99 -O2 -g -fPIC -fvisibility=hidden -DBGI_READER -I"$src/include" -I"$src/src/include" -I"$src/src" \
  -c "$root/reader/libretro/reader_identify.c" -o "$build/glue/reader_identify.o"
cxxflags=(-std=c++20 -O2 -g -fPIC -fvisibility=hidden -DREADER_CORE -w
          -I"$src/src/host/libretro" -I"$top/cores" -I"$top/cores/libretro" -I"$top/shared" -I"$host/include")
"$cxx" "${cxxflags[@]}" -c "$root/reader/core_library/openbgi_core.cpp" -o "$build/glue/openbgi_core.o"
"$cxx" "${cxxflags[@]}" -c "$top/cores/libretro/libretro_core.cpp" -o "$build/glue/libretro_core.o"
"$cxx" "${cxxflags[@]}" -c "$top/shared/reader/core/crt.cpp" -o "$build/glue/crt.o"
echo "{ global: reader_core_get; local: *; };" >"$build/glue/exports.map"
mapfile -t engine < <(find "$objects" -name '*.o' | sort)
"${limit[@]}" "$cxx" -shared -o "$out/reader_core_openbgi.so" "${engine[@]}" "$build/glue"/*.o \
  -Wl,--version-script="$build/glue/exports.map" -Wl,--no-undefined -Wl,-Bsymbolic -Wl,--exclude-libs,ALL \
  -L"$ff_lib" -lavformat -lavcodec -lswscale -lswresample -lavutil -latomic \
  -L"$host/lib" -lfreetype -lvorbisfile -lvorbis -logg -lEGL -lX11 -lpthread -ldl -lm \
  -Wl,-rpath,"$host/lib" -static-libstdc++ -static-libgcc
echo "$out/reader_core_openbgi.so"
