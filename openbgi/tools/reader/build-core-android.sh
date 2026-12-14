#!/usr/bin/env bash
# Build OpenBGI as a core of Furoshiki for Android (android/ at the top of the repository):
# build-core-android/<abi>/out/reader_core_openbgi.so.
#   tools/reader/build-core-android.sh [abi]
# abi: arm64-v8a by default; x86_64 for an emulator.
#
# As tools/reader/build-core.sh: the tree is copied into the build folder, the patch files of
# reader/patches/ are applied to the copy, OpenBGI's Makefile builds its libretro objects there
# for Android with the reading layer on (BGI_READER), and they are linked with the shared libretro
# host (cores/libretro) and this core's glue into one library.
#
# The compiler is the NDK's clang. FreeType, Vorbis and Ogg are the static libraries that
# xsystem4-upstream/tools/reader/setup-android.sh builds (XSYSTEM4_ANDROID_PREFIX). FFmpeg is the
# Vita3K core's Android build (vita3k/tools/reader/build-core-android.sh), or OPENBGI_ANDROID_FFMPEG.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
top="$(cd "$root/.." && pwd)"
abi="${1:-arm64-v8a}"
api=29
host="${XSYSTEM4_HOST_PREFIX:-$HOME/.local/share/xsystem4-reader/host}"
libs="${XSYSTEM4_ANDROID_PREFIX:-$HOME/.local/share/xsystem4-reader/android}/$abi"
sdk="${ANDROID_HOME:-$HOME/.local/share/azahar-reader/android-sdk}"
ndk="$sdk/ndk/${READER_NDK:-28.2.13676358}"
build="$root/build-core-android/$abi"
jobs="${READER_JOBS:-4}"
case "$abi" in
  arm64-v8a) arch=arm64; triple=aarch64-linux-android ;;
  x86_64) arch=x86_64; triple=x86_64-linux-android ;;
  *) echo "abi: arm64-v8a or x86_64" >&2; exit 1 ;;
esac
main_checkout="$(git -C "$root" worktree list --porcelain 2>/dev/null | sed -n '1s/^worktree //p')"
ffmpeg="${OPENBGI_ANDROID_FFMPEG:-$top/vita3k/build-core-android/$abi/external/ffmpeg}"
[ -f "$ffmpeg/lib/libavcodec.a" ] || ffmpeg="$main_checkout/vita3k/build-core-android/$abi/external/ffmpeg"
[ -f "$ffmpeg/lib/libavcodec.a" ] || { echo "no FFmpeg for Android: build the Vita3K core for Android first, or set OPENBGI_ANDROID_FFMPEG" >&2; exit 1; }
# Its headers are Vita3K's one copy for every platform.
ff_include="${OPENBGI_ANDROID_FFMPEG_INCLUDE:-$ffmpeg/include}"
[ -f "$ff_include/libavcodec/avcodec.h" ] || ff_include="$(cd "$ffmpeg/../../../.." && pwd)/external/ffmpeg/include"
[ -f "$libs/lib/libfreetype.a" ] || { echo "no Android libraries: run xsystem4-upstream/tools/reader/setup-android.sh $abi" >&2; exit 1; }
bin="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"
cc="$bin/$triple$api-clang"
cxx="$bin/$triple$api-clang++"
export PATH="$host/bin:$PATH"
mkdir -p "$build/tmp"
export TMPDIR="$build/tmp"
limit=(systemd-run --user --scope -q -p "MemoryMax=${READER_BUILD_MEMORY_MAX:-4G}" -E "PATH=$PATH" -E "TMPDIR=$TMPDIR")

src="$build/tree"
mkdir -p "$src"
rsync -a --checksum --delete --exclude /build-core --exclude /build-core-windows --exclude /build-core-android \
  --exclude /reader --exclude /obj --exclude /bin --exclude /deps "$root/" "$src/"
for patch in "$root"/reader/patches/*.patch; do
  [ -e "$patch" ] || continue
  patch -s -p1 -d "$src" < "$patch"
done
# ANDROID_DEPS is a prefix with an <arch>/ folder of static libraries and their pkg-config files.
mkdir -p "$build/deps" "$src/deps/ffmpeg"
ln -sfn "$libs" "$build/deps/$arch"
mkdir -p "$src/deps/ffmpeg/android-$arch"
ln -sfn "$ffmpeg/lib" "$src/deps/ffmpeg/android-$arch/lib"
ln -sfn "$ff_include" "$src/deps/ffmpeg/android-$arch/include"
"${limit[@]}" make -C "$src" -j "$jobs" PLATFORM=android ARCH="$arch" ANDROID_NDK="$ndk" ANDROID_API="$api" \
  ANDROID_DEPS="$build/deps" PKGCONF="$host/bin/pkg-config.bin" "CC=$cc -DBGI_READER" "RETRO_SYSLIBS=-lz -llog -landroid -lm" libretro >"$build/make.log" 2>&1 \
  || { tail -30 "$build/make.log" >&2; exit 1; }

objects="$src/obj/libretro-android-$arch"
out="$build/out"
mkdir -p "$out" "$build/glue"
"$cc" -std=c99 -O2 -fPIC -fvisibility=hidden -DBGI_READER -DBGI_POSIX -I"$src/include" -I"$src/src/include" -I"$src/src" \
  -c "$root/reader/libretro/reader_identify.c" -o "$build/glue/reader_identify.o"
cxxflags=(-std=c++20 -O2 -fPIC -fvisibility=hidden -DREADER_CORE -w
          -I"$src/src/host/libretro" -I"$top/cores" -I"$top/cores/libretro" -I"$top/shared")
"$cxx" "${cxxflags[@]}" -c "$root/reader/core_library/openbgi_core.cpp" -o "$build/glue/openbgi_core.o"
"$cxx" "${cxxflags[@]}" -c "$top/cores/libretro/libretro_core.cpp" -o "$build/glue/libretro_core.o"
"$cxx" "${cxxflags[@]}" -c "$top/shared/reader/core/crt.cpp" -o "$build/glue/crt.o"
echo "{ global: reader_core_get; local: *; };" >"$build/glue/exports.map"
mapfile -t engine < <(find "$objects" -name '*.o' | sort)
read -ra media <<<"$(PKG_CONFIG_LIBDIR="$libs/lib/pkgconfig" "$host/bin/pkg-config.bin" --static --libs \
  --define-variable=prefix="$libs" freetype2 vorbisfile)"
"${limit[@]}" "$cxx" -shared -o "$out/reader_core_openbgi.so" "${engine[@]}" "$build/glue"/*.o \
  -Wl,--version-script="$build/glue/exports.map" -Wl,--no-undefined -Wl,-Bsymbolic -Wl,--exclude-libs,ALL \
  -Wl,-z,max-page-size=16384 \
  -L"$ffmpeg/lib" -lavformat -lavcodec -lswscale -lswresample -lavutil \
  "${media[@]}" -lz -lEGL -lGLESv3 -landroid -llog -ldl -lm -static-libstdc++
"$bin/llvm-strip" --strip-unneeded "$out/reader_core_openbgi.so"
echo "$out/reader_core_openbgi.so"
