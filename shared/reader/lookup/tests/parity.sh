#!/usr/bin/env bash
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds tests/parity.cpp against the desktop's lookup (home/tools/build-desktop.sh first) and runs
# it on a reader_dict.db: shared/reader/lookup/tests/parity.sh DICT_DB [TEXT_FILE|- [GAME]]
# A database with frequency dictionaries checks their order too. It has to be a file of its own,
# with no folder of the program's beside it: the desktop then reads the database itself.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../../../.." && pwd)"
. "$repo/home/tools/env.sh" >/dev/null
build="$repo/home/build-desktop"
lib="$build/reader_desktop"
out="${PARITY_BUILD:-$build/lookup-parity}"
[ -f "$lib/libreader_desktop.a" ] || { echo "parity.sh: run home/tools/build-desktop.sh first" >&2; exit 1; }
mkdir -p "$out"
qt="$READER_QT_LINUX"
"$repo/home/tools/limit.sh" -m 4G "$READER_HOST_PREFIX/bin/x86_64-conda-linux-gnu-g++" -std=c++20 -O1 -fPIC \
  -I"$repo/shared" -I"$repo/shared/third_party/json" -I"$build/_deps/reader_sqlite_src-src" \
  -I"$qt/include" -I"$qt/include/QtCore" -I"$READER_HOST_PREFIX/include" \
  "$here/parity.cpp" "$repo/shared/reader/lookup/dictionary.cpp" \
  "$lib/libreader_desktop.a" "$lib/libreader_dict.a" "$build/libreader_logic.a" "$lib/libreader_sqlite.a" "$lib/libreader_zstd.a" "$lib/libreader_libdeflate.a" \
  -L"$qt/lib" -L"$READER_HOST_PREFIX/lib" -lQt6Core -lQt6Network -lz -ldl -lpthread -Wl,--allow-shlib-undefined \
  -Wl,-rpath,"$qt/lib:$READER_QT_SYSLIBS:$READER_HOST_PREFIX/lib" -o "$out/parity"
export LD_LIBRARY_PATH="$qt/lib:$READER_QT_SYSLIBS${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$repo/home/tools/limit.sh" -m 2G "$out/parity" "$@"
