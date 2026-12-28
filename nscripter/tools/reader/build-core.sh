#!/usr/bin/env bash
# Build the NScripter engine as a core of Furoshiki: reader_core_nscripter.so or .dll.
#   tools/reader/build-core.sh [linux | windows | android [arm64-v8a | x86_64]]
# Out: build-core/out (Linux), build-core-windows/out, build-core-android/<abi>/out. The Windows
# one cannot be run on this machine (no Wine here).
#
# The engines (src/onsyuri for NScripter and src/ponscripter for Ponscripter, with the few lines
# under READER_CORE), their platform and reading layer (reader/engine), what Ponscripter needs
# besides (reader/ponscripter), the libretro front (reader/libretro), the libretro host every libretro-made core
# shares (cores/libretro) and this core's glue (reader/core_library) become one library. Its own
# libraries are linked in; tools/reader/build-deps.sh builds them once, into NSCRIPTER_TOOLS
# (by default ~/.local/share/nscripter-reader).
#
# The engines are copied into the build folder and the patch files of reader/patches/ are applied to
# the copy, never to the tree.
set -euo pipefail
. "$(dirname "${BASH_SOURCE[0]}")/env.sh" "$@"
[ -f "$prefix/lib/libSDL2.a" ] || "$root/tools/reader/build-deps.sh" "$target" "$abi"
name=reader_core_nscripter.so
# UTF8_FILESYSTEM: names in a script are Shift_JIS and are looked for in UTF-8.
defines=(-DREADER_CORE -DUTF8_FILESYSTEM -DUSE_LUA -DUSE_BUILTIN_EFFECTS -DUSE_BUILTIN_LAYER_EFFECTS -DENABLE_1BYTE_CHAR
         -DUSE_SIMD)
simd=(-DUSE_SIMD_X86_SSE2)
pons_simd=(-DUSE_X86_GFX)
case "$target" in
  linux)
    flags+=(-I"$host/include")
    libs=(-L"$host/lib" -lEGL -lX11 -lpthread -ldl -lm -Wl,-rpath,"$host/lib" -static-libstdc++ -static-libgcc) ;;
  windows)
    name=reader_core_nscripter.dll
    libs=(-Wl,-Bstatic -lstdc++ -lwinpthread -Wl,-Bdynamic -lopengl32 -lgdi32 -luser32 -lshell32 -ladvapi32 -lole32
          -loleaut32 -luuid -lbcrypt -lwinmm -lsetupapi -limm32 -lversion -lws2_32 -static-libgcc -static-libstdc++) ;;
  android)
    [ "$abi" != arm64-v8a ] || { simd=(-DUSE_SIMD_ARM_NEON); pons_simd=(); }
    # char is unsigned on ARM. Both engines were written for PCs, where it is signed, and compare
    # it with -1 (Ponscripter's codes for a text's size in Fontinfo.cpp, for one).
    flags+=(-fsigned-char)
    libs=(-Wl,-z,max-page-size=16384 -lz -lEGL -lGLESv3 -landroid -lOpenSLES -llog -ldl -lm -static-libstdc++) ;;
esac
mkdir -p "$build/out" "$build/objects"
# Patched aside and then copied by content, so that only what changed is compiled again.
rm -rf "$build/patched"
mkdir -p "$build/patched"
cp -r "$root/src" "$build/patched/"
for patch in "$root"/reader/patches/*.patch; do
  patch -s -p1 -d "$build/patched" <"$patch"
done
src="$build/src"
rsync -r --checksum --delete "$build/patched/src/" "$src/"
rm -rf "$build/patched"
# The font as the numbers of an array.
font="$top/openbgi/fonts/BIZUDGothic-Regular.ttf"
if [ ! -s "$build/reader_font.inc" ] || [ "$font" -nt "$build/reader_font.inc" ]; then
  od -An -v -tu1 "$font" | sed 's/  */,/g; s/^,//; s/$/,/' >"$build/reader_font.inc"
fi
# WIN32: Ponscripter's own Windows code is for a program with a window and a folder of its own.
# clang takes the "register" of the string library for an error.
pons_defines=(-Wno-register -DREADER_CORE -UWIN32 -DMP3_MAD -DUSE_OGG_VORBIS "${pons_simd[@]}")
q() { printf '%q ' "$@"; }
includes=(-I"$prefix/include" -I"$prefix/include/SDL2" -I"$src/onsyuri" -I"$root/reader/engine" -I"$build")
{
  echo "ninja_required_version = 1.5"
  echo "cxx = $(q "$cxx")"
  echo "engine = $(q -std=gnu++20 -O2 -w "${flags[@]}" "${defines[@]}" "${simd[@]}" "${includes[@]}" -include "$root/reader/engine/reader_platform.h")"
  echo "pons = $(q -std=gnu++20 -O2 -w -I"$root/reader/ponscripter" -I"$src/ponscripter" "${flags[@]}" "${pons_defines[@]}" -I"$root/reader/engine" -I"$prefix/include" -I"$prefix/include/SDL2" -I"$prefix/include/freetype2" -include "$root/reader/ponscripter/pons_platform.h")"
  echo "front = $(q -std=c++20 -O2 -w -DREADER_CORE "${flags[@]}" -I"$root/reader/libretro" -I"$root/reader/core_library" -I"$root/reader/engine" -I"$src/onsyuri" -I"$top/xsystem4-upstream/reader/libretro/deps/include" -I"$top/cores" -I"$top/cores/libretro" -I"$top/shared")"
  printf 'rule engine\n command = $cxx $engine $extra -MMD -MF $out.d -c $in -o $out\n depfile = $out.d\n deps = gcc\n'
  printf 'rule pons\n command = $cxx $pons $extra -MMD -MF $out.d -c $in -o $out\n depfile = $out.d\n deps = gcc\n'
  printf 'rule front\n command = $cxx $front -MMD -MF $out.d -c $in -o $out\n depfile = $out.d\n deps = gcc\n'
  objects=""
  for source in "$src"/onsyuri/*.cpp "$src"/onsyuri/builtin_dll/*.cpp "$root"/reader/engine/*.cpp; do
    object="$build/objects/$(basename "$source" .cpp).o"
    echo "build $object: engine $source"
    case "$source" in
      # These call SDL and the C library themselves.
      */reader_platform.cpp | */reader_files.cpp) echo " extra = -DREADER_PLATFORM_NO_REDIRECT" ;;
    esac
    objects+=" $object"
  done
  for source in "$src"/ponscripter/*.cpp "$root"/reader/ponscripter/*.cpp; do
    object="$build/objects/pons_$(basename "$source" .cpp).o"
    echo "build $object: pons $source"
    case "$source" in
      */graphics_ssse3.cpp) [ "${#pons_simd[@]}" = 0 ] || echo " extra = -mssse3" ;;
    esac
    objects+=" $object"
  done
  echo "build $build/objects/pons_bstrlib.o: pons $src/ponscripter/bstrlib.c"
  objects+=" $build/objects/pons_bstrlib.o"
  for source in "$root/reader/libretro/nscripter_libretro.cpp" "$root/reader/core_library/nscripter_core.cpp" \
                "$top/cores/libretro/libretro_core.cpp" "$top/shared/reader/core/crt.cpp"; do
    object="$build/objects/$(basename "$source" .cpp).o"
    echo "build $object: front $source"
    objects+=" $object"
  done
  echo "build all: phony$objects"
} >"$build/build.ninja"
"${limit[@]}" "$host/bin/ninja" -C "$build" -j "$jobs" ${READER_NINJA_FLAGS:-} all >"$build/build.log" 2>&1 ||
  { grep -E 'error|undefined|FAILED' "$build/build.log" | head -${READER_ERRORS:-40} >&2; exit 1; }
link=("$cxx" -shared -o "$build/out/$name" "$build/objects"/*.o -L"$prefix/lib"
      -lSDL2_mixer -lSDL2_ttf -lSDL2_image -lfreetype -lSDL2 -lbz2 -llua)
if [ "$target" != windows ]; then
  echo "{ global: reader_core_get; local: *; };" >"$build/exports.map"
  link+=(-Wl,--version-script="$build/exports.map" -Wl,--no-undefined -Wl,-Bsymbolic -Wl,--gc-sections)
fi
"${limit[@]}" "${link[@]}" "${libs[@]}"
# The library with its symbols stays beside the packaged one, to read crash and profile addresses.
cp "$build/out/$name" "$build/$name.symbols"
[ -z "$strip" ] || "$strip" --strip-unneeded "$build/out/$name"
echo "$build/out/$name"
