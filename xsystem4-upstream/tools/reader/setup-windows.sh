#!/usr/bin/env bash
# Fetch the Windows libraries xsystem4's core links (build-core-windows.sh): MSYS2's mingw64
# packages of freetype, libffi, libjpeg-turbo, libwebp, libpng, libsndfile, GLEW and zlib, with
# every package they depend on, unpacked into one folder, and SDL2's own MinGW release (MSYS2's
# SDL2 is sdl2-compat, which needs SDL3's DLL at run time). The core links them statically, as
# upstream's Windows build does, so it needs no DLLs of theirs at run time.
#   tools/reader/setup-windows.sh
#
# Where: XSYSTEM4_WINDOWS_PREFIX, by default ~/.local/share/xsystem4-reader/windows (pkgs/ holds
# the downloaded packages, root/ what they unpack to: root/mingw64/{include,lib}).
# The compiler is the other forks' MinGW (GCC 13, MSVCRT, the same C runtime as mingw64's).
set -euo pipefail
prefix="${XSYSTEM4_WINDOWS_PREFIX:-$HOME/.local/share/xsystem4-reader/windows}"
repo="https://repo.msys2.org/mingw/mingw64"
mkdir -p "$prefix/pkgs" "$prefix/root"
cd "$prefix"
curl -fsSL --retry 3 -o mingw64.db "$repo/mingw64.db"
# The packages wanted and every one they need, from the repository's database; the toolchain's
# own (the compiler's runtime, the C runtime, the headers) are the cross-compiler's instead.
python3 -I - "$prefix/mingw64.db" > want.txt <<'PY'
import io, re, subprocess, sys, tarfile
raw = subprocess.run(["zstd", "-dc", sys.argv[1]], capture_output=True).stdout
if not raw:
    raw = open(sys.argv[1], "rb").read()
packages, provides = {}, {}
with tarfile.open(fileobj=io.BytesIO(raw)) as db:
    for member in db:
        if not member.name.endswith("/desc"):
            continue
        fields, key = {}, None
        for line in db.extractfile(member).read().decode().splitlines():
            if line.startswith("%") and line.endswith("%"):
                key = line.strip("%"); fields[key] = []
            elif line and key:
                fields[key].append(line)
        name = fields["NAME"][0]
        packages[name] = fields
        for p in fields.get("PROVIDES", []):
            provides[re.split("[<>=]", p)[0]] = name
skip = {"mingw-w64-x86_64-gcc-libs", "mingw-w64-x86_64-libwinpthread", "mingw-w64-x86_64-crt",
        "mingw-w64-x86_64-headers", "mingw-w64-x86_64-winpthreads", "mingw-w64-x86_64-libwinpthread-git",
        "mingw-w64-x86_64-crt-git", "mingw-w64-x86_64-headers-git", "mingw-w64-x86_64-gcc-libgfortran",
        "mingw-w64-x86_64-python", "mingw-w64-x86_64-tcl", "mingw-w64-x86_64-tk", "mingw-w64-x86_64-ncurses",
        "mingw-w64-x86_64-readline", "mingw-w64-x86_64-sqlite3", "mingw-w64-x86_64-tzdata",
        "mingw-w64-x86_64-mpdecimal", "mingw-w64-x86_64-openssl", "mingw-w64-x86_64-ca-certificates",
        "mingw-w64-x86_64-p11-kit", "mingw-w64-x86_64-libtasn1", "mingw-w64-x86_64-gettext-tools",
        "mingw-w64-x86_64-vulkan-loader", "mingw-w64-x86_64-vulkan-headers"}
wanted = ["freetype", "libffi", "libjpeg-turbo", "libwebp", "libpng", "libsndfile",
          "glew", "zlib"]
todo = ["mingw-w64-x86_64-" + w for w in wanted]
seen = set()
while todo:
    name = todo.pop()
    name = name if name in packages else provides.get(name, name)
    if name in seen or name in skip:
        continue
    if name not in packages:
        sys.exit(f"no package {name}")
    seen.add(name)
    for dep in packages[name].get("DEPENDS", []):
        todo.append(re.split("[<>=]", dep)[0])
for name in sorted(seen):
    print(packages[name]["FILENAME"][0])
PY
while read -r file; do
  [ -f "pkgs/$file" ] || curl -fsSL --retry 3 -o "pkgs/$file" "$repo/$file"
  zstd -dc "pkgs/$file" | tar -x -C root --exclude='.*' --exclude='mingw64/share/doc' \
    --exclude='mingw64/share/man' --exclude='mingw64/bin/*.exe'
done < want.txt
sdl=2.32.10
if [ ! -f root/mingw64/lib/libSDL2.a ]; then
  curl -fsSL --retry 3 -o "pkgs/SDL2-devel-$sdl-mingw.tar.gz" \
    "https://github.com/libsdl-org/SDL/releases/download/release-$sdl/SDL2-devel-$sdl-mingw.tar.gz"
  rm -rf sdl2 && mkdir sdl2 && tar -xzf "pkgs/SDL2-devel-$sdl-mingw.tar.gz" -C sdl2
  cp -r "sdl2/SDL2-$sdl/x86_64-w64-mingw32/include/SDL2" root/mingw64/include/
  cp "sdl2/SDL2-$sdl/x86_64-w64-mingw32/lib/"libSDL2*.a root/mingw64/lib/
  sed 's|^prefix=.*|prefix=/mingw64|' "sdl2/SDL2-$sdl/x86_64-w64-mingw32/lib/pkgconfig/sdl2.pc" \
    > root/mingw64/lib/pkgconfig/sdl2.pc
  rm -rf sdl2
fi
# The packages' pkg-config files name /mingw64: made absolute, so no sysroot is needed.
sed -i "s|=/mingw64|=$prefix/root/mingw64|g; s| /mingw64/| $prefix/root/mingw64/|g" root/mingw64/lib/pkgconfig/*.pc
# libdeflate's flags declare its functions as the DLL's; they are linked from its static library.
sed -i 's| -DLIBDEFLATE_DLL||' root/mingw64/lib/pkgconfig/libdeflate.pc
# GLEW's names its DLL's import library; the static one, with the define its header needs for it.
sed -i "s|^Libs: .*|Libs: $prefix/root/mingw64/lib/libglew32.a -lopengl32|; s|^Cflags: \(.*\)|Cflags: \1 -DGLEW_STATIC|" \
  root/mingw64/lib/pkgconfig/glew.pc
echo "$(wc -l < want.txt) packages in $prefix/root/mingw64"
