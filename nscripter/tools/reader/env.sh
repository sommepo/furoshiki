# Sourced by build-deps.sh and build-core.sh: the compilers and the places of a target.
#   . env.sh linux | windows | android [arm64-v8a | x86_64]
# Sets cc, cxx, ar, strip, flags, triple, abi, build, prefix, cmake_target and limit.
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
top="$(cd "$root/.." && pwd)"
target="${1:-linux}"
abi="${2:-arm64-v8a}"
tools="${NSCRIPTER_TOOLS:-$HOME/.local/share/nscripter-reader}"
host="${XSYSTEM4_HOST_PREFIX:-$HOME/.local/share/xsystem4-reader/host}"
jobs="${READER_JOBS:-4}"
flags=() cmake_target=()
case "$target" in
  linux)
    build="${READER_CORE_BUILD_DIR:-$root/build-core}"
    prefix="$tools/linux"
    t="$host/bin/x86_64-conda-linux-gnu-"
    cc="${t}gcc" cxx="${t}g++" ar="${t}ar" strip=""
    flags=(-fPIC -fvisibility=hidden)
    ;;
  windows)
    build="${READER_CORE_WINDOWS_BUILD:-$root/build-core-windows}"
    prefix="$tools/windows"
    mingw="${READER_MINGW:-$(env -i HOME="$HOME" ${READER_FORK_ENV:+READER_FORK_ENV="$READER_FORK_ENV"} bash -c '. "$1" >/dev/null 2>&1; echo "${READER_MINGW:-}"' _ "$top/home/tools/env.sh")}"
    t="$mingw/bin/x86_64-w64-mingw32-"
    [ -x "${t}gcc-posix" ] || { echo "no MinGW compiler at $mingw: set READER_MINGW" >&2; exit 1; }
    cc="${t}gcc-posix" cxx="${t}g++-posix" ar="${t}ar" strip="${t}strip"
    export PATH="$mingw/bin:$PATH"
    # The compiler was unpacked from its packages, not installed: it finds its libraries here.
    export LD_LIBRARY_PATH="$mingw/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    cmake_target=(-DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=x86_64 "-DCMAKE_RC_COMPILER=${t}windres")
    ;;
  android)
    build="$root/build-core-android/$abi"
    prefix="$tools/android/$abi"
    api=29
    case "$abi" in
      arm64-v8a) triple=aarch64-linux-android ;;
      x86_64) triple=x86_64-linux-android ;;
      *) echo "abi: arm64-v8a or x86_64" >&2; exit 1 ;;
    esac
    ndk="${ANDROID_HOME:-$HOME/.local/share/azahar-reader/android-sdk}/ndk/${READER_NDK:-28.2.13676358}"
    bin="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"
    cc="$bin/$triple$api-clang" cxx="$bin/$triple$api-clang++" ar="$bin/llvm-ar" strip="$bin/llvm-strip"
    flags=(-fPIC -fvisibility=hidden)
    cmake_target=("-DCMAKE_TOOLCHAIN_FILE=$ndk/build/cmake/android.toolchain.cmake" "-DANDROID_ABI=$abi" "-DANDROID_PLATFORM=android-$api")
    ;;
  *) echo "linux, windows or android" >&2; exit 1 ;;
esac
[ -x "$cxx" ] || { echo "no compiler at $cxx" >&2; exit 1; }
[ "$target" = android ] || cmake_target+=("-DCMAKE_C_COMPILER=$cc" "-DCMAKE_CXX_COMPILER=$cxx" "-DCMAKE_AR=$ar")
# The names that asserts keep say where a file is in the source, not on this machine.
flags+=("-ffile-prefix-map=$top=/furoshiki" "-ffile-prefix-map=$tools=/nscripter-libraries" "-ffile-prefix-map=$HOME=/home")
# More flags for a test build, such as -fsanitize=address, with READER_CORE_BUILD_DIR.
read -r -a more <<<"${READER_MORE_FLAGS:-}"
flags+=("${more[@]}")
mkdir -p "$build/tmp"
export TMPDIR="$build/tmp"
limit=(systemd-run --user --scope -q -p "MemoryMax=${READER_BUILD_MEMORY_MAX:-4G}" nice)
