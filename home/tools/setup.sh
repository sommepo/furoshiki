#!/usr/bin/env bash
# Fetch what builds and tests Furoshiki on Linux, into one folder outside the repository
# (READER_HOME, ~/.local/share/flycast-reader unless set). Nothing is installed into the system
# and nothing needs root: the compiler and the libraries are conda-forge packages, fetched with
# micromamba, and Qt is unpacked from an archive.
#
#   tools/setup.sh
#
# Then, from the repository's top folder:
#   git submodule update --init -- shared/identify/libchdr
#   HOME_PUBLIC=1 home/tools/test.sh
#
# Safe to run again: what is there is kept. Needs Linux on x86-64 (on Windows: inside WSL) with
# bash, curl, tar and git, about 4 GB of disk, and a repository path without spaces. It does not
# fetch what the Windows and Android builds need (docs/building.md).
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
case "${1:-}" in
  "") ;;
  -h|--help) sed -n '2,16s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; exit 0 ;;
  *) echo "setup.sh: takes no arguments (--help)" >&2; exit 64 ;;
esac
. "$here/env.sh"

[ "$(uname -s)-$(uname -m)" = Linux-x86_64 ] || {
  echo "setup.sh: this needs Linux on x86-64 (on Windows: run it inside WSL)" >&2; exit 1; }
case "$here" in *" "*) echo "setup.sh: the repository's path has a space in it, which the build can't take" >&2; exit 1 ;; esac
for tool in curl tar git; do
  command -v "$tool" >/dev/null || { echo "setup.sh: '$tool' is missing" >&2; exit 1; }
done

say() { printf '\n== %s\n' "$*"; }
micromamba="$READER_TOOLCHAINS/bin/micromamba"
export MAMBA_ROOT_PREFIX="$READER_TOOLCHAINS/mamba"
mkdir -p "$READER_TOOLCHAINS/bin"
if [ ! -x "$micromamba" ]; then
  say "micromamba"
  curl -fsSL --retry 3 -o "$micromamba.part" \
    "https://github.com/mamba-org/micromamba-releases/releases/latest/download/micromamba-linux-64"
  chmod +x "$micromamba.part"
  mv "$micromamba.part" "$micromamba"
fi

conda_env() { # folder, a file that says it is complete, packages...
  local prefix="$1" marker="$2"
  shift 2
  [ -e "$prefix/$marker" ] && return 0
  say "$prefix: $*"
  "$micromamba" create -y -q -p "$prefix" -c conda-forge --override-channels "$@"
  [ -e "$prefix/$marker" ] || { echo "setup.sh: $prefix has no $marker after its packages were installed" >&2; exit 1; }
}
# The compiler with a C library of its own, so that a build does not depend on this system's.
conda_env "$READER_HOST_PREFIX" bin/cmake \
  gcc_linux-64=14 gxx_linux-64=14 "cmake=3.31.*" ninja ccache pkg-config make python zstd
# OpenGL that draws on the processor, for the windows drawn without a display, and the libraries
# that Qt and the program link.
conda_env "$READER_MESA_PREFIX" lib/libEGL.so \
  mesalib libgl-devel libegl-devel libgles-devel libglx-devel libopengl-devel libxcb xorg-libx11 xorg-xorgproto \
  zlib fontconfig freetype harfbuzz graphite2 pcre2 libjpeg-turbo dbus libxkbcommon
conda_env "$HOME_SDL2_PREFIX" lib/cmake/SDL2/sdl2-config.cmake sdl2

if [ ! -d "$READER_QT_LINUX/lib" ]; then
  say "Qt $READER_QT_VERSION"
  mkdir -p "$READER_QT_LINUX.part"
  curl -fsSL --retry 3 \
    "https://github.com/crueter-ci/Qt/releases/download/v$READER_QT_VERSION/qt-linux-amd64-$READER_QT_VERSION.tar.zst" |
    "$READER_HOST_PREFIX/bin/zstd" -dc | tar -x -C "$READER_QT_LINUX.part"
  mv "$READER_QT_LINUX.part" "$READER_QT_LINUX"
fi
if [ ! -f "$READER_PREVIEW_FONT_FILE" ]; then
  say "a Japanese font, for windows drawn without a display"
  mkdir -p "$(dirname "$READER_PREVIEW_FONT_FILE")"
  curl -fsSL --retry 3 -o "$READER_PREVIEW_FONT_FILE.part" \
    "https://github.com/notofonts/noto-cjk/raw/main/Sans/SubsetOTF/JP/NotoSansJP-Regular.otf"
  mv "$READER_PREVIEW_FONT_FILE.part" "$READER_PREVIEW_FONT_FILE"
fi

say "done: everything is in $READER_HOME"
