#!/usr/bin/env bash
# Build the Siglus engine as a core of Furoshiki: reader_core_siglus.so or .dll.
#   tools/reader/build-core.sh [linux | windows | android [arm64-v8a | x86_64]]
# Out: build-core/out (Linux), build-core-windows/out, build-core-android/<abi>/out. The Windows
# one cannot be run on this machine (no Wine here).
#
# Cargo builds the engine with its C interface (reader/engine) into a static library; it is linked
# with the libretro front (reader/libretro), the libretro host every libretro-made core shares
# (cores/libretro) and this core's glue (reader/core_library) into one library with nothing of its
# own beside it.
#
# Rust 1.99 is the one of the Lucifen core (LUCIFEN_TOOLS, by default
# ~/.local/share/lucifen-reader, with rustup/ and cargo/ in it). The C++ compilers are the System 4
# cores' conda gcc on Linux, the other forks' MinGW for Windows, and the NDK's clang for Android.
# A full build takes about five minutes. For a trial, CARGO_PROFILE_RELEASE_LTO=off
# CARGO_PROFILE_RELEASE_CODEGEN_UNITS=16 before the command makes the later ones short.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
top="$(cd "$root/.." && pwd)"
target="${1:-linux}"
tools="${LUCIFEN_TOOLS:-$HOME/.local/share/lucifen-reader}"
host="${XSYSTEM4_HOST_PREFIX:-$HOME/.local/share/xsystem4-reader/host}"
jobs="${READER_JOBS:-4}"
linux_cc="$host/bin/x86_64-conda-linux-gnu-gcc"
flags=()
libs=()
case "$target" in
  linux)
    build="${READER_CORE_BUILD_DIR:-$root/build-core}"
    triple=x86_64-unknown-linux-gnu name=reader_core_siglus.so
    cc="$linux_cc" cxx="$host/bin/x86_64-conda-linux-gnu-g++" ar="$host/bin/x86_64-conda-linux-gnu-ar" strip=""
    flags=(-fPIC -fvisibility=hidden -I"$host/include")
    libs=(-L"$host/lib" -lEGL -lX11 -lpthread -ldl -lm -Wl,-rpath,"$host/lib" -static-libstdc++ -static-libgcc)
    ;;
  windows)
    build="${READER_CORE_WINDOWS_BUILD:-$root/build-core-windows}"
    triple=x86_64-pc-windows-gnu name=reader_core_siglus.dll
    mingw="${READER_MINGW:-$(env -i HOME="$HOME" ${READER_FORK_ENV:+READER_FORK_ENV="$READER_FORK_ENV"} bash -c '. "$1" >/dev/null 2>&1; echo "${READER_MINGW:-}"' _ "$top/home/tools/env.sh")}"
    t="$mingw/bin/x86_64-w64-mingw32-"
    [ -x "${t}gcc-posix" ] || { echo "no MinGW compiler at $mingw: set READER_MINGW" >&2; exit 1; }
    cc="${t}gcc-posix" cxx="${t}g++-posix" ar="${t}ar" strip="${t}strip"
    export PATH="$mingw/bin:$PATH"
    # The compiler was unpacked from its packages, not installed: it finds its libraries here.
    export LD_LIBRARY_PATH="$mingw/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    libs=(-Wl,-Bstatic -lstdc++ -lwinpthread -Wl,-Bdynamic -lopengl32 -lgdi32 -luser32 -lshell32 -ladvapi32
          -lole32 -loleaut32 -lruntimeobject -lpropsys -lcomdlg32 -luuid -lbcrypt -lwinmm -lws2_32 -luserenv -lntdll -static-libgcc -static-libstdc++)
    ;;
  android)
    abi="${2:-arm64-v8a}" api=29
    build="$root/build-core-android/$abi"
    case "$abi" in
      arm64-v8a) triple=aarch64-linux-android ;;
      x86_64) triple=x86_64-linux-android ;;
      *) echo "abi: arm64-v8a or x86_64" >&2; exit 1 ;;
    esac
    name=reader_core_siglus.so
    bin="${ANDROID_HOME:-$HOME/.local/share/azahar-reader/android-sdk}/ndk/${READER_NDK:-28.2.13676358}/toolchains/llvm/prebuilt/linux-x86_64/bin"
    cc="$bin/$triple$api-clang" cxx="$bin/$triple$api-clang++" ar="$bin/llvm-ar" strip="$bin/llvm-strip"
    flags=(-fPIC -fvisibility=hidden)
    libs=(-Wl,-z,max-page-size=16384 -lz -lEGL -lGLESv3 -landroid -llog -ldl -lm -static-libstdc++)
    ;;
  *) echo "linux, windows or android" >&2; exit 1 ;;
esac
[ -x "$cxx" ] || { echo "no compiler at $cxx" >&2; exit 1; }
export RUSTUP_HOME="$tools/rustup" CARGO_HOME="$tools/cargo" TMPDIR="$build/tmp"
export PATH="$tools/rustup/toolchains/1.99.0-x86_64-unknown-linux-gnu/bin:$PATH"
# Build scripts run here: their compiler is always this machine's.
export CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_LINKER="$linux_cc" HOST_CC="$linux_cc" CC_x86_64_unknown_linux_gnu="$linux_cc"
upper="$(tr 'a-z-' 'A-Z_' <<<"$triple")"
export "CC_${triple//-/_}=$cc" "CXX_${triple//-/_}=$cxx" "AR_${triple//-/_}=$ar" "CARGO_TARGET_${upper}_LINKER=$cc"
# The files' names that asserts keep say where they are in the source, not on this machine.
maps=("$top=/furoshiki" "$tools/cargo=/cargo" "$tools/rustup=/rustup" "$HOME=/home")
RUSTFLAGS="" c_maps=""
for map in "${maps[@]}"; do
  # The last rule that fits is the one rustc and the C compilers take: the widest goes first.
  RUSTFLAGS="--remap-path-prefix=$map${RUSTFLAGS:+ $RUSTFLAGS}"
  c_maps="-ffile-prefix-map=$map${c_maps:+ $c_maps}"
done
export RUSTFLAGS "CFLAGS_${triple//-/_}=$c_maps" "CXXFLAGS_${triple//-/_}=$c_maps"
read -r -a map_flags <<<"$c_maps"
mkdir -p "$build/tmp" "$build/out" "$build/glue"
limit=(systemd-run --user --scope -q -p "MemoryMax=${READER_BUILD_MEMORY_MAX:-8G}" nice)

(cd "$root/reader/engine" && CARGO_TARGET_DIR="$build/target" "${limit[@]}" cargo build --release --locked -q -j "$jobs" \
  --target "$triple" -p reader-siglus --lib) 2>"$build/cargo.log" || { tail -40 "$build/cargo.log" >&2; exit 1; }

common=(-std=c++20 -O2 -DREADER_CORE -w "${flags[@]}" "${map_flags[@]}" -I"$root/reader/libretro" -I"$root/reader/core_library"
        -I"$top/xsystem4-upstream/reader/libretro/deps/include" -I"$top/cores" -I"$top/cores/libretro" -I"$top/shared")
for source in "$root/reader/libretro/siglus_libretro.cpp" "$root/reader/core_library/siglus_core.cpp" \
              "$top/cores/libretro/libretro_core.cpp" "$top/shared/reader/core/crt.cpp"; do
  "$cxx" "${common[@]}" -c "$source" -o "$build/glue/$(basename "$source" .cpp).o" &
done
wait -n; wait -n; wait -n; wait -n
link=("$cxx" -shared -o "$build/out/$name" "$build/glue"/*.o "$build/target/$triple/release/libreader_siglus.a")
if [ "$target" != windows ]; then
  echo "{ global: reader_core_get; local: *; };" >"$build/glue/exports.map"
  link+=(-Wl,--version-script="$build/glue/exports.map" -Wl,--no-undefined -Wl,-Bsymbolic -Wl,--gc-sections)
fi
"${limit[@]}" "${link[@]}" "${libs[@]}"
[ -z "$strip" ] || "$strip" --strip-unneeded "$build/out/$name"
echo "$build/out/$name"
