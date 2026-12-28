# Source this file: where the toolchains are, for every script in tools/reader.
#
# Everything the builds need is in one folder outside the repository, READER_HOME
# (~/.local/share/ppsspp-reader unless set). No script here fetches them:
# home/tools/setup.sh has the part that Furoshiki for Linux needs.
# Each path below is a variable: set it before running a script to use something else.
# A file private/env.sh in the repository (not in Git) is read first, for a machine's own
# settings.
_reader_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
# shellcheck disable=SC1091
[ -f "$_reader_root/private/env.sh" ] && . "$_reader_root/private/env.sh"

export READER_HOME="${READER_HOME:-$HOME/.local/share/ppsspp-reader}"
# The compilers, the Android SDK and the analysis tools.
export READER_TOOLCHAINS="${READER_TOOLCHAINS:-$READER_HOME}"
# What the core builds for this machine and for Windows need besides (Mesa, MinGW).
export READER_DESKTOP_TOOLCHAINS="${READER_DESKTOP_TOOLCHAINS:-$READER_HOME}"

# A GCC with its own C library, cmake, ninja, ccache, pkg-config and Python (conda-forge).
export READER_HOST_PREFIX="$READER_TOOLCHAINS/host"
if [ -z "${READER_CMAKE:-}" ]; then
  if [ -x "$READER_HOST_PREFIX/bin/cmake" ]; then
    READER_CMAKE="$READER_HOST_PREFIX/bin/cmake"
  else
    READER_CMAKE="cmake"
  fi
fi
export READER_CMAKE

# Android: a JDK and the SDK. Gradle fetches the NDK and its CMake into the SDK itself.
export JAVA_HOME="${JAVA_HOME:-$READER_TOOLCHAINS/jdk/lib/jvm}"
export ANDROID_HOME="${ANDROID_HOME:-$READER_TOOLCHAINS/android-sdk}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"

# Mesa (software OpenGL, with EGL and the X11 client libraries it is built against): what
# the builds for this machine link.
export READER_MESA_PREFIX="${READER_MESA_PREFIX:-$READER_HOME/gl}"
export CCACHE_DIR="${CCACHE_DIR:-$READER_HOME/ccache}"
export CCACHE_MAXSIZE="${CCACHE_MAXSIZE:-8G}"
export NDK_CCACHE="$READER_HOST_PREFIX/bin/ccache"
# Reverse-engineering helpers for writing text profiles: a Python with the Capstone
# disassembler and Pillow.
export READER_RE_PREFIX="$READER_TOOLCHAINS/re"
export READER_RE_PYTHON="$READER_RE_PREFIX/bin/python"
# A font with Japanese in it, for previews.
export READER_PREVIEW_FONT_FILE="${READER_PREVIEW_FONT_FILE:-$READER_TOOLCHAINS/fonts/NotoSansJP-Regular.otf}"
# Parallel compile jobs.
export READER_JOBS="${READER_JOBS:-8}"
export PATH="$JAVA_HOME/bin:$ANDROID_HOME/platform-tools:$PATH"

# The MinGW compiler for the core for Windows, cross-compiled here.
export READER_MINGW="${READER_MINGW:-$READER_DESKTOP_TOOLCHAINS/mingw/root/usr}"
unset _reader_root
