#!/usr/bin/env bash
# Configure and build xsystem4 as a core of Furoshiki for Android (android/ at the top of the
# repository), with OpenGL ES 3: build-core-android/<abi>/out/reader_core_xsystem4.so and, beside
# it, xsystem4/ with the engine's shaders and fonts, which the app carries in its assets.
#   tools/reader/build-core-android.sh [abi] [ninja targets...]
# abi: arm64-v8a by default; x86_64 for an emulator.
#
# The libraries come from tools/reader/setup-android.sh (XSYSTEM4_ANDROID_PREFIX); the compiler is
# the NDK's clang; meson, ninja, pkg-config, flex and bison come from the Linux build's conda
# prefix. cglm is built from upstream's wrap.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# The engine's source and the core's name: the Rance X fork's scripts (xsystem4/) give their own.
root="${XSYSTEM4_ROOT:-$(cd "$here/../.." && pwd)}"
name="${XSYSTEM4_CORE:-xsystem4}"
abi="${1:-arm64-v8a}"; shift || true
api=29
host="${XSYSTEM4_HOST_PREFIX:-$HOME/.local/share/xsystem4-reader/host}"
libs="${XSYSTEM4_ANDROID_PREFIX:-$HOME/.local/share/xsystem4-reader/android}/$abi"
sdk="${ANDROID_HOME:-$HOME/.local/share/azahar-reader/android-sdk}"
ndk="$sdk/ndk/${READER_NDK:-28.2.13676358}"
build="${READER_CORE_ANDROID_BUILD:-$root/build-core-android}/$abi"
# The main core is built from a copy with reader/patches/ applied; the others give their own source.
[ -n "${XSYSTEM4_ROOT:-}" ] || root="$("$here/patched-tree.sh" "$build")"
jobs="${READER_JOBS:-4}"
[ -f "$libs/.done-ffi" ] || { echo "no Android libraries: run $here/setup-android.sh $abi" >&2; exit 1; }
case "$abi" in
  arm64-v8a) triple=aarch64-linux-android; cpu=aarch64 ;;
  x86_64) triple=x86_64-linux-android; cpu=x86_64 ;;
  *) echo "abi: arm64-v8a or x86_64" >&2; exit 1 ;;
esac
export PATH="$host/bin:$PATH"
mkdir -p "$build"
export TMPDIR="$build"
limit=(systemd-run --user --scope -q -p "MemoryMax=${READER_BUILD_MEMORY_MAX:-6G}"
       -E "PATH=$PATH" -E "TMPDIR=$TMPDIR")
if [ ! -f "$build/build.ninja" ]; then
  t="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"
  cat > "$build/cross.ini" <<EOF
[binaries]
c = '$t/$triple$api-clang'
cpp = '$t/$triple$api-clang++'
ar = '$t/llvm-ar'
strip = '$t/llvm-strip'
pkg-config = '$host/bin/pkg-config.bin'

[properties]
pkg_config_libdir = '$libs/lib/pkgconfig:$libs/share/pkgconfig'

[host_machine]
system = 'android'
cpu_family = '$cpu'
cpu = '$cpu'
endian = 'little'
EOF
  "${limit[@]}" meson setup "$build" "$root" --cross-file "$build/cross.ini" \
    -Dlibretro=true -Ddefault_library=static -Ddebugger=disabled -Dopengles=enabled \
    -Dbuildtype=release --prefix="$build/out" --datadir=share \
    -Dc_args="-fPIC" -Dcpp_args="-fPIC"
fi
"${limit[@]}" ninja -C "$build" -j "$jobs" "$@"
if [ $# -eq 0 ]; then
  "${limit[@]}" ninja -C "$build" install >/dev/null
  rm -rf "$build/out/$name"
  mkdir -p "$build/out/$name"
  cp -r "$root/shaders" "$root/fonts" "$build/out/$name/"
  echo "$build/out/reader_core_$name.so"
fi
