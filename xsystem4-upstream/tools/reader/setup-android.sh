#!/usr/bin/env bash
# Build the libraries xsystem4's core needs for Android, as static libraries with the NDK, into
# ~/.local/share/xsystem4-reader/android/<abi> (XSYSTEM4_ANDROID_PREFIX), with their pkg-config
# files. Run once before tools/reader/build-core-android.sh.
#   tools/reader/setup-android.sh [abi]
#
# zlib and OpenGL ES 3 are the NDK's own. SDL2 is built without its Java side: the core uses it
# for threads, timers, surfaces and reading files, never for a window, sound or input.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
abi="${1:-arm64-v8a}"
api=29
base="${XSYSTEM4_ANDROID_PREFIX:-$HOME/.local/share/xsystem4-reader/android}"
prefix="$base/$abi"
src="$base/src"
sdk="${ANDROID_HOME:-$HOME/.local/share/azahar-reader/android-sdk}"
ndk="$sdk/ndk/${READER_NDK:-28.2.13676358}"
cmake="$sdk/cmake/3.31.6/bin/cmake"
ninja="$sdk/cmake/3.31.6/bin/ninja"
jobs="${READER_JOBS:-4}"
limit=(systemd-run --user --scope -q -p "MemoryMax=${READER_BUILD_MEMORY_MAX:-4G}")
mkdir -p "$prefix" "$src"
export TMPDIR="$src"

case "$abi" in
  arm64-v8a) triple=aarch64-linux-android ;;
  x86_64) triple=x86_64-linux-android ;;
  *) echo "abi: arm64-v8a or x86_64" >&2; exit 1 ;;
esac
bin="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"

fetch() { # url folder
  local url="$1" dir="$2" file="$src/$(basename "$1")"
  [ -d "$src/$dir" ] && return
  [ -f "$file" ] || curl -fL --retry 3 -o "$file" "$url"
  tar -C "$src" -xf "$file"
}

cmake_build() { # folder name [options...]
  local dir="$1" name="$2"; shift 2
  [ -f "$prefix/.done-$name" ] && return
  local build="$src/build-$abi-$name"
  rm -rf "$build"
  "${limit[@]}" "$cmake" -S "$src/$dir" -B "$build" -G Ninja -DCMAKE_MAKE_PROGRAM="$ninja" \
    -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI="$abi" -DANDROID_PLATFORM="android-$api" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_PREFIX_PATH="$prefix" -DCMAKE_FIND_ROOT_PATH="$prefix" \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 "$@"
  "${limit[@]}" "$ninja" -C "$build" -j "$jobs" install
  touch "$prefix/.done-$name"
}

fetch https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz SDL2-2.32.10
fetch https://github.com/pnggroup/libpng/archive/refs/tags/v1.6.50.tar.gz libpng-1.6.50
fetch https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.1.1/libjpeg-turbo-3.1.1.tar.gz libjpeg-turbo-3.1.1
fetch https://github.com/webmproject/libwebp/archive/refs/tags/v1.5.0.tar.gz libwebp-1.5.0
fetch https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.xz freetype-2.13.3
fetch https://github.com/libffi/libffi/releases/download/v3.4.8/libffi-3.4.8.tar.gz libffi-3.4.8
fetch https://github.com/xiph/ogg/releases/download/v1.3.5/libogg-1.3.5.tar.gz libogg-1.3.5
fetch https://github.com/xiph/vorbis/releases/download/v1.3.7/libvorbis-1.3.7.tar.gz libvorbis-1.3.7
fetch https://github.com/xiph/flac/releases/download/1.4.3/flac-1.4.3.tar.xz flac-1.4.3
fetch https://github.com/xiph/opus/releases/download/v1.5.2/opus-1.5.2.tar.gz opus-1.5.2
fetch https://github.com/libsndfile/libsndfile/releases/download/1.2.2/libsndfile-1.2.2.tar.xz libsndfile-1.2.2

# SDL reads its hints through the environment every frame, and on Android each read asks its
# activity first and warns that there is none; a core never has one, so the warning goes.
if grep -q "before JNI is ready" "$src/SDL2-2.32.10/src/core/android/SDL_android.c"; then
  sed -i '/Request to get environment variables before JNI is ready/d' "$src/SDL2-2.32.10/src/core/android/SDL_android.c"
  rm -f "$prefix/.done-sdl2"
fi
cmake_build SDL2-2.32.10 sdl2 -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_STATIC_PIC=ON -DSDL_TEST=OFF \
  -DSDL_HIDAPI=OFF -DSDL_VULKAN=OFF
cmake_build libpng-1.6.50 png -DPNG_SHARED=OFF -DPNG_STATIC=ON -DPNG_TESTS=OFF -DPNG_TOOLS=OFF \
  -DPNG_FRAMEWORK=OFF
cmake_build libjpeg-turbo-3.1.1 jpeg -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_TURBOJPEG=ON
cmake_build libwebp-1.5.0 webp -DWEBP_BUILD_ANIM_UTILS=OFF -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF \
  -DWEBP_BUILD_GIF2WEBP=OFF -DWEBP_BUILD_IMG2WEBP=OFF -DWEBP_BUILD_VWEBP=OFF -DWEBP_BUILD_WEBPINFO=OFF \
  -DWEBP_BUILD_WEBPMUX=OFF -DWEBP_BUILD_EXTRAS=OFF
cmake_build freetype-2.13.3 freetype -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON -DFT_DISABLE_BZIP2=ON \
  -DFT_DISABLE_PNG=ON -DFT_REQUIRE_ZLIB=ON
cmake_build libogg-1.3.5 ogg -DINSTALL_DOCS=OFF
cmake_build libvorbis-1.3.7 vorbis
cmake_build flac-1.4.3 flac -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOCS=OFF -DINSTALL_MANPAGES=OFF \
  -DBUILD_CXXLIBS=OFF -DWITH_OGG=ON
cmake_build opus-1.5.2 opus -DOPUS_BUILD_PROGRAMS=OFF -DOPUS_BUILD_TESTING=OFF
cmake_build libsndfile-1.2.2 sndfile -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DENABLE_CPACK=OFF \
  -DENABLE_EXTERNAL_LIBS=ON -DENABLE_MPEG=OFF -DINSTALL_MANPAGES=OFF -DBUILD_REGTEST=OFF

# libffi has no CMake build.
if [ ! -f "$prefix/.done-ffi" ]; then
  build="$src/build-$abi-ffi"
  rm -rf "$build"; mkdir -p "$build"
  (cd "$build" && "${limit[@]}" env CC="$bin/$triple$api-clang" CXX="$bin/$triple$api-clang++" \
     AR="$bin/llvm-ar" RANLIB="$bin/llvm-ranlib" CFLAGS="-O2 -fPIC" \
     "$src/libffi-3.4.8/configure" --host="$triple" --prefix="$prefix" --disable-shared --enable-static \
       --disable-docs --disable-multi-os-directory \
   && "${limit[@]}" make -j "$jobs" install)
  touch "$prefix/.done-ffi"
fi

# libsys4 asks for libwebp without `static`, which leaves out its private libsharpyuv.
sed -i 's|^Libs: -L${libdir} -lwebp$|Libs: -L${libdir} -lwebp -lsharpyuv|' "$prefix/lib/pkgconfig/libwebp.pc"

# zlib and OpenGL ES 3 from the NDK's sysroot, for meson's dependency().
mkdir -p "$prefix/lib/pkgconfig"
cat > "$prefix/lib/pkgconfig/zlib.pc" <<EOF
Name: zlib
Description: the NDK's zlib
Version: 1.3
Libs: -lz
Cflags:
EOF
cat > "$prefix/lib/pkgconfig/glesv2.pc" <<EOF
Name: glesv2
Description: the NDK's OpenGL ES 3
Version: 3.0
Libs: -lGLESv3 -lEGL
Cflags:
EOF
echo "$prefix"
