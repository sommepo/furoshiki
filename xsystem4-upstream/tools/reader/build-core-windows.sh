#!/usr/bin/env bash
# Configure and build xsystem4 as a core of Furoshiki for Windows (x86-64), cross-compiled with
# MinGW: build-core-windows/out/reader_core_xsystem4.dll and, beside it, xsystem4/ with the
# engine's shaders and fonts. It cannot be run on this machine (no Wine here).
#   tools/reader/build-core-windows.sh [ninja targets...]
#
# The libraries come from tools/reader/setup-windows.sh (XSYSTEM4_WINDOWS_PREFIX); the compiler
# is the other forks' MinGW (READER_MINGW, or where home/tools/env.sh finds it); meson,
# ninja, pkg-config, flex and bison come from the Linux build's conda prefix (its pkg-config
# itself, not the wrapper that adds the prefix's own libraries). cglm is built from upstream's wrap.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# The engine's source and the core's name: the Rance X fork's scripts (xsystem4/) give their own.
root="${XSYSTEM4_ROOT:-$(cd "$here/../.." && pwd)}"
name="${XSYSTEM4_CORE:-xsystem4}"
host="${XSYSTEM4_HOST_PREFIX:-$HOME/.local/share/xsystem4-reader/host}"
windows="${XSYSTEM4_WINDOWS_PREFIX:-$HOME/.local/share/xsystem4-reader/windows}/root"
top="$(cd "$root/.." && pwd)"
mingw="${READER_MINGW:-$(env -i HOME="$HOME" bash -c '. "$1" >/dev/null 2>&1; echo "${READER_MINGW:-}"' _ "$top/home/tools/env.sh")}"
build="${READER_CORE_WINDOWS_BUILD:-$root/build-core-windows}"
# The main core is built from a copy with reader/patches/ applied; the others give their own source.
[ -n "${XSYSTEM4_ROOT:-}" ] || root="$("$here/patched-tree.sh" "$build")"
jobs="${READER_JOBS:-4}"
[ -f "$windows/mingw64/lib/libSDL2.a" ] || { echo "no Windows libraries: run $here/setup-windows.sh" >&2; exit 1; }
[ -x "$mingw/bin/x86_64-w64-mingw32-gcc-posix" ] || { echo "no MinGW compiler at $mingw: set READER_MINGW" >&2; exit 1; }
export PATH="$host/bin:$PATH"
# The compiler was unpacked from its packages, not installed: it finds its libraries here.
export LD_LIBRARY_PATH="$mingw/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
mkdir -p "$build"
export TMPDIR="$build"
limit=(systemd-run --user --scope -q -p "MemoryMax=${READER_BUILD_MEMORY_MAX:-6G}"
       -E "PATH=$PATH" -E "LD_LIBRARY_PATH=$LD_LIBRARY_PATH" -E "TMPDIR=$TMPDIR")
if [ ! -f "$build/build.ninja" ]; then
  # The sources include <Windows.h>, which Windows' file system finds; MinGW's header is windows.h.
  mkdir -p "$build/include"
  echo '#include <windows.h>' > "$build/include/Windows.h"
  t="$mingw/bin/x86_64-w64-mingw32"
  cat > "$build/cross.ini" <<EOF
[binaries]
c = '$t-gcc-posix'
cpp = '$t-g++-posix'
ar = '$t-gcc-ar-posix'
strip = '$t-strip'
windres = '$t-windres'
pkg-config = '$host/bin/pkg-config.bin'

[properties]
pkg_config_libdir = '$windows/mingw64/lib/pkgconfig'

[host_machine]
system = 'windows'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
EOF
  "${limit[@]}" meson setup "$build" "$root" --cross-file "$build/cross.ini" \
    -Dlibretro=true -Ddefault_library=static -Ddebugger=disabled -Dopengles=disabled \
    -Dbuildtype=release --prefix="$build/out" --datadir=share \
    -Dc_args="-I$build/include" -Dcpp_args="-I$build/include"
fi
"${limit[@]}" ninja -C "$build" -j "$jobs" "$@"
if [ $# -eq 0 ]; then
  "${limit[@]}" ninja -C "$build" install >/dev/null
  # A library that is not Windows' own would have to be shipped beside the core, and without it the
  # core does not load.
  strays="$("$mingw/bin/x86_64-w64-mingw32-objdump" -p "$build/out/reader_core_$name.dll" | sed -n 's/^\s*DLL Name: //p' |
    grep -E '^lib.*\.dll$|^(SDL2|zlib1)\.dll$' || true)"
  if [ -n "$strays" ]; then
    echo "reader_core_$name.dll needs these beside it: "$strays >&2
    exit 1
  fi
  rm -rf "$build/out/$name"
  mkdir -p "$build/out/$name"
  cp -r "$root/shaders" "$root/fonts" "$build/out/$name/"
  echo "$build/out/reader_core_$name.dll"
fi
