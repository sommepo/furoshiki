#!/usr/bin/env bash
# Configure and build xsystem4 as a core of Furoshiki (Linux): build-core/out/reader_core_xsystem4.so
# and, beside it, xsystem4/ with the engine's shaders and fonts. Copy both into the program's
# cores folder (home/private/desktop/cores for tools/desktop.sh).
#   tools/reader/build-core.sh [ninja targets...]
#
# The toolchain and libraries are a conda prefix (XSYSTEM4_HOST_PREFIX, by default
# ~/.local/share/xsystem4-reader/host): gcc, meson, ninja, pkg-config, SDL2, freetype, libffi,
# libpng, libwebp, libjpeg-turbo, libsndfile, GLEW, libdeflate, EGL and X11.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# The engine's source and the core's name: the Rance X fork's scripts (xsystem4/) give their own.
root="${XSYSTEM4_ROOT:-$(cd "$here/../.." && pwd)}"
name="${XSYSTEM4_CORE:-xsystem4}"
host="${XSYSTEM4_HOST_PREFIX:-$HOME/.local/share/xsystem4-reader/host}"
build="${READER_CORE_BUILD_DIR:-$root/build-core}"
# The main core is built from a copy with reader/patches/ applied; the others give their own source.
[ -n "${XSYSTEM4_ROOT:-}" ] || root="$("$here/patched-tree.sh" "$build")"
jobs="${READER_JOBS:-4}"
export PATH="$host/bin:$PATH"
export PKG_CONFIG_PATH="$host/lib/pkgconfig:$host/share/pkgconfig"
export CC="$host/bin/x86_64-conda-linux-gnu-gcc" CXX="$host/bin/x86_64-conda-linux-gnu-g++"
export AR="$host/bin/x86_64-conda-linux-gnu-gcc-ar"
mkdir -p "$build"
export TMPDIR="$build"
limit=(systemd-run --user --scope -q -p "MemoryMax=${READER_BUILD_MEMORY_MAX:-6G}")
if [ ! -f "$build/build.ninja" ]; then
  "${limit[@]}" meson setup "$build" "$root" -Dlibretro=true -Ddefault_library=static \
    -Ddebugger=disabled -Dopengles=disabled -Dbuildtype=release \
    --prefix="$build/out" --datadir=share \
    -Dc_link_args="-Wl,-rpath,$host/lib" -Dcpp_link_args="-Wl,-rpath,$host/lib"
fi
"${limit[@]}" ninja -C "$build" -j "$jobs" "$@"
if [ $# -eq 0 ]; then
  "${limit[@]}" ninja -C "$build" install >/dev/null
  rm -rf "$build/out/$name"
  mkdir -p "$build/out/$name"
  cp -r "$root/shaders" "$root/fonts" "$build/out/$name/"
  echo "$build/out/reader_core_$name.so"
fi
