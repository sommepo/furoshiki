#!/usr/bin/env bash
# Build the libraries of the NScripter core as static libraries, from sources of fixed versions:
# SDL2, SDL2_image, SDL2_ttf (with FreeType), SDL2_mixer, bzip2 and Lua; pl_mpeg is one header.
#   tools/reader/build-deps.sh linux | windows | android [arm64-v8a | x86_64]
# Out: ~/.local/share/nscripter-reader/<target>/ (NSCRIPTER_TOOLS names another place).
#
# SDL2 is built without any window, sound or controller system: only its "dummy" video and the
# software renderer, which is all the core uses. The mixer's sound device is the core's own
# (reader/engine/reader_audio.h). Pictures are read by stb_image, sound by dr_wav, stb_vorbis
# and minimp3, which SDL2_image and SDL2_mixer bring with them.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$here/env.sh" "$@"
downloads="$tools/downloads"
mkdir -p "$downloads" "$prefix/lib" "$prefix/include"
work="$build/deps"
rm -rf "$work"
mkdir -p "$work"

get() { # get FILE SHA256 URL
  if [ ! -f "$downloads/$1" ]; then
    curl -sfL --retry 3 -o "$downloads/$1.part" "$3"
    mv "$downloads/$1.part" "$downloads/$1"
  fi
  echo "$2  $downloads/$1" | sha256sum -c --quiet -
  case "$1" in *.tar.gz) tar -xzf "$downloads/$1" -C "$work" ;; esac
}
sdl=https://github.com/libsdl-org
get SDL2-2.32.10.tar.gz 5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165 "$sdl/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz"
get SDL2_image-2.8.8.tar.gz 2213b56fdaff2220d0e38c8e420cbe1a83c87374190cba8c70af2156097ce30a "$sdl/SDL_image/releases/download/release-2.8.8/SDL2_image-2.8.8.tar.gz"
get SDL2_mixer-2.8.1.tar.gz cb760211b056bfe44f4a1e180cc7cb201137e4d1572f2002cc1be728efd22660 "$sdl/SDL_mixer/releases/download/release-2.8.1/SDL2_mixer-2.8.1.tar.gz"
get SDL2_ttf-2.24.0.tar.gz 0b2bf1e7b6568adbdbc9bb924643f79d9dedafe061fa1ed687d1d9ac4e453bfd "$sdl/SDL_ttf/releases/download/release-2.24.0/SDL2_ttf-2.24.0.tar.gz"
get freetype-2.13.3.tar.gz 5c3a8e78f7b24c20b25b54ee575d6daa40007a5f4eea2845861c3409b3021747 https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.gz
get lua-5.4.7.tar.gz 9fbf5e28ef86c69858f6d3d34eccc32e911c1a28b4120ff3e84aaa70cfbf1e30 https://www.lua.org/ftp/lua-5.4.7.tar.gz
get bzip2-1.0.8.tar.gz ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269 https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz
get pl_mpeg.h 3a8cb30c83c2a1147719c30fe0c8b93da2987aa43140077c575b39aaa75fc2c9 https://raw.githubusercontent.com/phoboslab/pl_mpeg/c871f2be022ece7ef4f64230b4fb8e1fb9eb6023/pl_mpeg.h
cp "$downloads/pl_mpeg.h" "$prefix/include/"

cmake="$host/bin/cmake" ninja="$host/bin/ninja"
common=(-G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF
        "-DCMAKE_INSTALL_PREFIX=$prefix" -DCMAKE_INSTALL_LIBDIR=lib "-DCMAKE_C_FLAGS=${flags[*]}" "${cmake_target[@]}")
off() { local name; for name in "$@"; do echo "-D$name=OFF"; done; }
mapfile -t sdl_off < <(off SDL_SHARED SDL_TEST SDL_OPENGL SDL_OPENGLES SDL_VULKAN SDL_METAL SDL_X11 SDL_WAYLAND \
  SDL_KMSDRM SDL_OFFSCREEN SDL_RPI SDL_VIVANTE SDL_DIRECTX SDL_RENDER_D3D SDL_WASAPI SDL_ALSA SDL_JACK SDL_ESD \
  SDL_PIPEWIRE SDL_PULSEAUDIO SDL_ARTS SDL_NAS SDL_SNDIO SDL_FUSIONSOUND SDL_LIBSAMPLERATE SDL_OSS SDL_DISKAUDIO \
  SDL_HIDAPI SDL_POWER SDL_LOCALE SDL_MISC SDL_DBUS SDL_IBUS SDL_XINPUT SDL_LIBUDEV)
# SDL's Android part calls these whether they are built or not.
[ "$target" = android ] || mapfile -t -O "${#sdl_off[@]}" sdl_off < <(off SDL_JOYSTICK SDL_HAPTIC SDL_SENSOR)
"$cmake" -S "$work/SDL2-2.32.10" -B "$work/sdl" "${common[@]}" "${sdl_off[@]}" -DSDL_STATIC=ON -DSDL_DUMMYVIDEO=ON \
  -DSDL_DUMMYAUDIO=ON -DSDL_STATIC_PIC=ON >"$work/sdl.log" 2>&1 || { tail -40 "$work/sdl.log" >&2; exit 1; }
"${limit[@]}" "$ninja" -C "$work/sdl" -j "$jobs" install >>"$work/sdl.log" 2>&1 || { tail -40 "$work/sdl.log" >&2; exit 1; }
"$cmake" -S "$work/freetype-2.13.3" -B "$work/ft" "${common[@]}" -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON \
  -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON >"$work/ft.log" 2>&1 || { tail -40 "$work/ft.log" >&2; exit 1; }
"${limit[@]}" "$ninja" -C "$work/ft" -j "$jobs" install >>"$work/ft.log" 2>&1 || { tail -40 "$work/ft.log" >&2; exit 1; }

compile() { # compile NAME FLAGS... -- FILES...: lib/libNAME.a
  local name="$1" options=() objects=() file object
  shift
  while [ "$1" != -- ]; do options+=("$1"); shift; done
  shift
  mkdir -p "$work/$name.o"
  for file in "$@"; do
    object="$work/$name.o/$(basename "$file" .c).o"
    objects+=("$object")
    while [ "$(jobs -rp | wc -l)" -ge "$jobs" ]; do wait -n; done
    "$cc" -O2 -w "${flags[@]}" "${options[@]}" -I"$prefix/include" -I"$prefix/include/SDL2" -c "$file" -o "$object" &
  done
  while [ -n "$(jobs -rp)" ]; do wait -n; done
  rm -f "$prefix/lib/lib$name.a"
  "$ar" rcs "$prefix/lib/lib$name.a" "${objects[@]}"
}
bz="$work/bzip2-1.0.8"
compile bz2 -D_FILE_OFFSET_BITS=64 -- "$bz"/{blocksort,huffman,crctable,randtable,compress,decompress,bzlib}.c
cp "$bz/bzlib.h" "$prefix/include/"
# A stop is a C++ exception that may pass through the interpreter: it needs unwind tables.
lua="$work/lua-5.4.7/src"
rm "$lua/lua.c" "$lua/luac.c"
compile lua -fexceptions -DLUA_COMPAT_5_3 -- "$lua"/*.c
cp "$lua"/{lua.h,luaconf.h,lualib.h,lauxlib.h,lua.hpp} "$prefix/include/"
image="$work/SDL2_image-2.8.8"
compile SDL2_image -DUSE_STBIMAGE -DLOAD_BMP -DLOAD_GIF -DLOAD_JPG -DLOAD_PNG -DLOAD_TGA -DLOAD_PCX -DLOAD_PNM -I"$image/include" -- "$image"/src/IMG*.c
cp "$image/include/SDL_image.h" "$prefix/include/SDL2/"
compile SDL2_ttf -DTTF_USE_HARFBUZZ=0 -I"$prefix/include/freetype2" -- "$work/SDL2_ttf-2.24.0/SDL_ttf.c"
cp "$work/SDL2_ttf-2.24.0/SDL_ttf.h" "$prefix/include/SDL2/"
mixer="$work/SDL2_mixer-2.8.1"
compile SDL2_mixer -DMUSIC_WAV -DMUSIC_OGG -DOGG_USE_STB -DMUSIC_MP3_MINIMP3 -include "$root/reader/engine/reader_audio.h" \
  -I"$mixer/include" -I"$mixer/src" -I"$mixer/src/codecs" -- "$mixer"/src/*.c "$mixer"/src/codecs/{load_aiff,load_voc,music_wav,music_ogg_stb,music_minimp3,mp3utils}.c
cp "$mixer/include/SDL_mixer.h" "$prefix/include/SDL2/"
# The headers of the mixer's decoders, which play Ponscripter's music too.
mkdir -p "$prefix/include/codecs"
cp "$mixer"/src/codecs/minimp3/*.h "$mixer/src/codecs/stb_vorbis/stb_vorbis.h" "$prefix/include/codecs/"
[ -n "${NSCRIPTER_KEEP_WORK:-}" ] || rm -rf "$work"
echo "$prefix"
