#!/usr/bin/env bash
# Configure and build PPSSPP as a core of Furoshiki for Windows (x86-64), cross-compiled with
# MinGW: build-core-windows/reader_core_ppsspp.dll (reader/core_library). It cannot be run
# on this machine (no Wine here). FFmpeg is built with it from ext/ffmpeg.
#   tools/reader/build-core-windows.sh [ninja targets...]
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$here/env.sh"
root="$(cd "$here/../.." && pwd)"
build="${READER_CORE_WINDOWS_BUILD:-$root/build-core-windows}"
P="$READER_HOST_PREFIX/bin"
limit=("$here/limit.sh" -m "${READER_BUILD_MEMORY_MAX:-12G}")
mkdir -p "$build"
export TMPDIR="${TMPDIR_CORE:-$build}"
# The compiler was unpacked from its packages, not installed: it finds the libraries it was
# linked against here.
export LD_LIBRARY_PATH="$READER_MINGW/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# The sources spell Windows' headers as Windows users do; MinGW on Linux has one spelling.
python3 "$here/win_headers.py" "$READER_MINGW/share/mingw-w64/include" "$build/win-include" \
  "$root/Common" "$root/Core" "$root/GPU" "$root/UI" "$root/Windows" "$root/ext" "$root/libretro" >/dev/null
if [ ! -f "$build/build.ninja" ]; then
  "${limit[@]}" "$READER_CMAKE" -S "$root" -B "$build" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$here/cmake/mingw-toolchain.cmake" \
    -DCMAKE_MAKE_PROGRAM="$P/ninja" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER_LAUNCHER="$P/ccache" \
    -DCMAKE_CXX_COMPILER_LAUNCHER="$P/ccache" \
    -DUSE_CCACHE=OFF \
    -DCMAKE_C_FLAGS="-isystem $build/win-include" -DCMAKE_CXX_FLAGS="-isystem $build/win-include" \
    -DCMAKE_JOB_POOLS="compile=${READER_JOBS};link=2" \
    -DCMAKE_JOB_POOL_COMPILE=compile -DCMAKE_JOB_POOL_LINK=link \
    -DCMAKE_FIND_ROOT_PATH="$READER_MINGW/x86_64-w64-mingw32" \
    -DLIBRETRO=ON -DREADER_CORE=ON -DHEADLESS=OFF -DUNITTEST=OFF -DATLAS_TOOL=OFF \
    -DUSE_DISCORD=OFF -DUSE_MINIUPNPC=OFF -DUSE_SYSTEM_LIBPNG=OFF \
    -DCMAKE_SHARED_LINKER_FLAGS="-static-libstdc++ -static-libgcc -static" \
    -DUSE_SYSTEM_ZSTD=OFF -DUSE_SYSTEM_SNAPPY=OFF \
    ${READER_CORE_CMAKE_ARGS:-}
fi
if [ "${1:-}" = "--configure-only" ]; then exit 0; fi
[ $# -gt 0 ] || set -- ppsspp_libretro
exec "${limit[@]}" "$P/ninja" -C "$build" "$@"
