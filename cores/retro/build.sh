#!/usr/bin/env bash
# Builds the cores that use the system's own emulators (Linux): build-core/bin/reader_core_<key>.so
# for gba, md, nes, pce (a libretro emulator loaded as it is) and wii, gc, ps3, xbox, app
# (a program in its own window).
#   cores/retro/build.sh [ninja targets...]
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "${READER_FORK_ENV:-$root/../../flycast/tools/reader/env.sh}"
build="${READER_CORE_BUILD_DIR:-$root/build-core}"
P="$READER_HOST_PREFIX/bin"
limit=("$root/../../flycast/tools/reader/limit.sh" -m "${READER_BUILD_MEMORY_MAX:-4G}")
mkdir -p "$build"
export TMPDIR="$build"
link="-static-libstdc++ -static-libgcc -Wl,-rpath-link,$READER_MESA_PREFIX/lib"
if [ ! -f "$build/build.ninja" ]; then
  "${limit[@]}" "$READER_CMAKE" -S "$root" -B "$build" -G Ninja -DCMAKE_MAKE_PROGRAM="$P/ninja" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="$P/x86_64-conda-linux-gnu-g++" \
    -DCMAKE_CXX_COMPILER_LAUNCHER="$P/ccache" -DCMAKE_PREFIX_PATH="$READER_MESA_PREFIX" \
    -DCMAKE_MODULE_LINKER_FLAGS="$link" -DCMAKE_EXE_LINKER_FLAGS="$link"
fi
exec "${limit[@]}" "$P/ninja" -C "$build" -j "${READER_JOBS:-6}" "$@"
