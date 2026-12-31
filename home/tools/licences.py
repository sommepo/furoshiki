#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write the licence texts a published package of Furoshiki carries (publish/NOTICES.md says
which is which).

    tools/licences.py --platform windows|android|linux --root REPO --forks FORKS --out DIR [--cores a,b,...]

REPO is the repository (home/publish/licenses, home/fonts, titles/LICENSE); FORKS is the checkout
whose forks the cores were built from, with their submodules (the same folder in a build of a
whole checkout). --cores names the cores the package has (station, flycast, ppsspp, azahar,
pcsx2, armsx2, vita3k, melonds; the PC engines' xsystem4, openbgi, lucifen, nscripter and siglus, and pc98, which only
their core zips carry); all of the platform's by default.

Into DIR it writes:
- each core's licence (and PCSX2's or ARMSX2's list of its libraries);
- the texts the program and the app need: the LGPL (Qt on Windows, meikiocr's models on
  Android), the Apache licence, the OFL of every font built in (home/fonts/OFL-*.txt), the
  names data's ODbL and DbCL (titles/LICENSE); on Windows the compiler's runtime exception and
  winpthreads' terms, and the OFL or Apache notice of PPSSPP's fonts beside its core; on Android
  ONNX Runtime's licence and Font Awesome's (PCSX2's font for its icons);
- FFmpeg's licence where Vita3K's core is in (FFmpeg is built into it, from Vita3K's ffmpeg-core);
- third-party/<core>.txt: the licence files of every library bundled in the core's fork (its
  dep/, ext/, deps/, externals/, external/ or 3rdparty/ folder), each library under its name,
  a text met before named once. It covers what the fork bundles, a little more than what a core
  links; a library whose terms are only in its source files' headers is listed as such.
Exit status 1 when a file that must be there is missing.
"""
import argparse
import hashlib
import html
import json
import pathlib
import re
import struct
import sys

# Each fork: its licence files (source, name in the package), and where its bundled libraries are:
# "parents" are folders of libraries (each folder in it one library), "libraries" single ones.
FORKS = {
    "station": {"licences": [("station/LICENSE", "DuckStation-LICENSE.txt")], "parents": ["station/dep"]},
    "flycast": {"licences": [("flycast/LICENSE", "Flycast-LICENSE.txt")], "parents": ["flycast/core/deps"]},
    "ppsspp": {"licences": [("ppsspp/LICENSE.TXT", "PPSSPP-LICENSE.txt")], "parents": ["ppsspp/ext"]},
    "azahar": {"licences": [("azahar/license.txt", "Azahar-license.txt")], "parents": ["azahar/externals"]},
    "pcsx2": {"licences": [("pcsx2/COPYING.GPLv3", "PCSX2-COPYING.GPLv3.txt"),
                           ("pcsx2/bin/docs/ThirdPartyLicenses.html", "PCSX2-ThirdPartyLicenses.html")],
              "parents": ["pcsx2/3rdparty"]},
    "armsx2": {"licences": [("armsx2/COPYING.GPLv3", "ARMSX2-COPYING.GPLv3.txt"),
                            ("armsx2/bin/docs/ThirdPartyLicenses.html", "ARMSX2-ThirdPartyLicenses.html")],
               "parents": ["armsx2/platforms/android/app/src/main/cpp/3rdparty", "armsx2/3rdparty"]},
    "vita3k": {"licences": [("vita3k/COPYING.txt", "Vita3K-COPYING.txt"),
                            ("vita3k/external/ffmpeg/copyright", "FFmpeg-LGPL-2.1.txt")],
               "parents": ["vita3k/external"]},
    # Only in a build with Eden's core (READER_HOME_EDEN=1, never published): its libraries are its
    # externals and what CPM fetched into .cache/cpm.
    "eden": {"licences": [("eden/LICENSE.txt", "Eden-LICENSE.txt")], "parents": ["eden/externals", "eden/.cache/cpm"]},
    "melonds": {"licences": [("melonds/LICENSE", "melonDS-LICENSE.txt"),
                             ("melonds/freebios/drastic_bios_readme.txt", "melonDS-FreeBIOS.txt")],
                "libraries": ["melonds/src/teakra", "melonds/src/fatfs", "melonds/src/tiny-AES-c",
                              "melonds/src/sha1", "melonds/src/xxhash", "melonds/src/dolphin", "melonds/freebios"]},
    # The PC engine cores. Their engines are under the GPL version 2: "licence" is what a core's
    # zip says it is under (core-zip.py). "notices" are the fork's own lists of what the core links
    # or carries, put at the head of its third-party/<core>.txt.
    "xsystem4": {"licences": [("xsystem4-upstream/COPYING", "xsystem4-COPYING.txt"),
                              ("xsystem4-upstream/fonts/VL-Gothic-Regular.license", "xsystem4-font-VL-Gothic.txt"),
                              ("xsystem4-upstream/fonts/HanaMinA.license", "xsystem4-font-HanaMinA.txt")],
                 "parents": ["xsystem4-upstream/subprojects"], "notices": ["xsystem4-upstream/reader/NOTICES"],
                 "licence": "GPL-2.0-or-later"},
    "xsystem4_rancex": {"licences": [("xsystem4/COPYING", "xsystem4-rancex-COPYING.txt")],
                        "parents": ["xsystem4/subprojects"], "licence": "GPL-2.0-or-later"},
    "xsystem4_dohna": {"licences": [("xsystem4-dohna/COPYING", "xsystem4-dohna-COPYING.txt")],
                       "parents": ["xsystem4-dohna/subprojects"], "licence": "GPL-2.0-or-later"},
    # Its engine is under MIT or Apache-2.0, and some of its libraries under Apache-2.0 alone, which
    # goes with version 3 of the GPL and not with version 2.
    "lucifen": {"licences": [("lucifen/LICENSE-APACHE", "Lucifen-LICENSE-APACHE.txt"), ("lucifen/LICENSE-MIT", "Lucifen-LICENSE-MIT.txt"),
                             ("lucifen/Assets/Fonts/OFL-NotoSansJP.txt", "Lucifen-font-NotoSansJP.txt"),
                             ("lucifen/Assets/Fonts/OFL-NotoSansSC.txt", "Lucifen-font-NotoSansSC.txt")],
                "notices": ["lucifen/THIRD_PARTY_NOTICES.md"], "licence": "GPL-3.0"},
    "kirikiri": {"licences": [("kirikiri/LICENSE", "KiriKiri-LICENSE.txt"),
                              ("openbgi/fonts/OFL-BIZUDGothic.txt", "KiriKiri-font-BIZUDGothic.txt")],
                 "notices": ["kirikiri/THIRD_PARTY_NOTICES.md"], "licence": "GPL-3.0"},
    "nscripter": {"licences": [("nscripter/COPYING", "NScripter-COPYING.txt"),
                               ("openbgi/fonts/OFL-BIZUDGothic.txt", "NScripter-font-BIZUDGothic.txt")],
                  "notices": ["nscripter/THIRD_PARTY_NOTICES.md"], "licence": "GPL-3.0"},
    "catsystem2": {"licences": [("catsystem2/LICENSE", "CatSystem2-LICENSE.txt"),
                                ("openbgi/fonts/OFL-BIZUDGothic.txt", "CatSystem2-font-BIZUDGothic.txt")],
                   "notices": ["catsystem2/THIRD_PARTY_NOTICES.md"], "licence": "GPL-3.0"},
    "siglus": {"licences": [("siglus/LICENSE-MPL-2.0", "Siglus-LICENSE.txt"),
                            ("openbgi/fonts/OFL-BIZUDGothic.txt", "Siglus-font-BIZUDGothic.txt")],
               "notices": ["siglus/THIRD_PARTY_NOTICES.md"], "licence": "GPL-3.0"},
    "ymir": {"licences": [("ymir/LICENSE", "Ymir-LICENSE.txt")],
             "libraries": ["ymir/vendor/concurrentqueue/concurrentqueue", "ymir/vendor/dr_libs", "ymir/vendor/fmt",
                           "ymir/vendor/libchdr/libchdr", "ymir/vendor/mio", "ymir/vendor/stb/stb", "ymir/vendor/xxHash/xxHash"],
             "licence": "GPL-3.0"},
    # Its folder is np2kai. The other texts that stand loose in its LICENSES folder are of code this core does not build.
    "pc98": {"licences": [("np2kai/LICENSE", "NP2kai-LICENSE.txt"),
                          ("openbgi/fonts/OFL-BIZUDGothic.txt", "NP2kai-font-BIZUDGothic.txt")],
             "parents": ["np2kai/LICENSES"], "notices": ["np2kai/THIRD_PARTY_NOTICES.md", "np2kai/LICENSES/LICENSE-I386C.TXT",
                                                          "np2kai/LICENSES/LICENSE-I386C-FPU.TXT", "np2kai/LICENSES/LICENSE-I386C-SIMD.TXT",
                                                          "np2kai/LICENSES/LICENSE-GD54XX.TXT"],
             "libraries": ["np2kai/sdl/libretro/libretro-common", "np2kai/sdl/libretro/libretro-common/formats/libchdr"],
             "licence": "GPL-3.0"},
    "openbgi": {"licences": [("openbgi/LICENSE", "OpenBGI-LICENSE.txt")], "notices": ["openbgi/NOTICES"],
                "licence": "GPL-2.0-only"},
}
LICENCE_TITLES = {
    "GPL-3.0": "GNU General Public License, version 3",
    "GPL-2.0-or-later": "GNU General Public License, version 2 or (at your option) any later version",
    "GPL-2.0-only": "GNU General Public License, version 2",
}
PLATFORM_CORES = {
    "windows": ["station", "flycast", "ppsspp", "azahar", "pcsx2", "vita3k", "melonds"],
    "android": ["station", "flycast", "ppsspp", "azahar", "armsx2", "vita3k", "melonds"],
    "linux": ["station", "flycast", "ppsspp", "azahar", "pcsx2", "vita3k", "melonds"],
}
# Texts kept in this repository: (source under REPO, name in the package, platforms).
TEXTS = [
    ("home/publish/licenses/LGPL-3.0.txt", "LGPL-3.0.txt", ("windows", "android", "linux")),
    ("home/publish/licenses/Apache-2.0.txt", "Apache-2.0.txt", ("windows", "android", "linux")),
    ("titles/LICENSE", "Names-data-ODbL-DbCL.txt", ("windows", "android", "linux")),
    ("home/publish/licenses/GCC-Runtime-Library-Exception-3.1.txt", "GCC-Runtime-Library-Exception-3.1.txt", ("windows",)),
    ("home/publish/licenses/winpthreads-COPYING.txt", "winpthreads-COPYING.txt", ("windows",)),
    # libwebp, built into Qt's WebP plugin (imageformats/qwebp), which writes WebP card pictures.
    ("home/publish/licenses/libwebp-COPYING.txt", "libwebp-COPYING.txt", ("windows", "linux")),
    ("home/publish/licenses/ONNXRuntime-LICENSE.txt", "ONNXRuntime-LICENSE.txt", ("windows", "android", "linux")),
    ("home/publish/licenses/SileroVAD-LICENSE.txt", "SileroVAD-LICENSE.txt", ("windows", "linux")),
    # libdeflate, which the dictionary engine reads zip entries with (shared/dict/dict.cmake).
    ("home/publish/licenses/libdeflate-COPYING.txt", "libdeflate-COPYING.txt", ("windows", "android", "linux")),
    # The tokenizer's words (shared/reader/lookup/words.bin), made from UniDic.
    ("home/publish/licenses/UniDic-BSD.txt", "UniDic-BSD.txt", ("windows", "android", "linux")),
    # The game ID reader's libchdr (shared/identify) and the zstd and LZMA code it bundles.
    ("shared/identify/libchdr/LICENSE.txt", "libchdr-LICENSE.txt", ("windows", "android", "linux")),
    ("shared/identify/libchdr/deps/zstd-1.5.6/LICENSE", "zstd-LICENSE.txt", ("windows", "android", "linux")),
    ("shared/identify/libchdr/deps/lzma-24.05/LICENSE", "LZMA-SDK-LICENSE.txt", ("windows", "android", "linux")),
]
LICENCE_NAME = re.compile(r"^(licen[cs]e|copying|copyright|notice|unlicense)([._-].*)?$", re.I)
NOT_A_LICENCE = {".py", ".c", ".h", ".hpp", ".cpp", ".cc", ".cmake", ".in", ".html", ".htm", ".sh",
                 ".yml", ".yaml", ".json", ".xml", ".rs", ".go", ".js", ".ts", ".java", ".kt", ".bat"}
SKIP_DIRS = re.compile(r"^(\.git|tests?|testing|testdata|test_data|docs?|examples?|samples?|benchmarks?|fuzz\w*)$", re.I)
LARGEST = 400_000


def decoded(data: bytes) -> str:
    """A licence file's text: UTF-8, or Shift-JIS as some of the PC-98 core's are."""
    for encoding in ("utf-8", "cp932"):
        try:
            return data.decode(encoding)
        except UnicodeDecodeError:
            pass
    return data.decode("utf-8", errors="replace")


def licence_files(library: pathlib.Path) -> list[pathlib.Path]:
    """A library's licence files: in its folder and the folders under it, two levels down."""
    found = []

    def walk(folder: pathlib.Path, depth: int):
        try:
            entries = sorted(folder.iterdir(), key=lambda p: p.name.lower())
        except OSError:
            return
        for entry in entries:
            if entry.is_file() and LICENCE_NAME.match(entry.name) and entry.suffix.lower() not in NOT_A_LICENCE \
                    and entry.stat().st_size <= LARGEST:
                found.append(entry)
        if depth < 2:
            for entry in entries:
                if entry.is_dir() and not entry.is_symlink() and not SKIP_DIRS.match(entry.name):
                    walk(entry, depth + 1)

    walk(library, 0)
    return found


SOURCE_SUFFIXES = (".h", ".hpp", ".hh", ".c", ".cpp", ".cc", ".cxx", ".inl")
COMMENT_LINE = re.compile(r"^\s*(//|/\*|\*|--|;)|^\s*$")


def header_notice(library: pathlib.Path) -> str:
    """Where a library's terms are only in its source files: the comment that holds its
    copyright, from the first of its files (the folder's own, then one level down) that has one."""
    files = sorted((p for p in library.glob("*") if p.suffix.lower() in SOURCE_SUFFIXES),
                   key=lambda p: (p.suffix.lower() not in (".h", ".hpp", ".hh"), p.name.lower()))
    files += sorted((p for p in library.glob("*/*") if p.suffix.lower() in SOURCE_SUFFIXES
                     and not SKIP_DIRS.match(p.parent.name)), key=lambda p: p.as_posix().lower())
    for file in files[:40]:
        try:
            lines = decoded(file.read_bytes()).splitlines()
        except OSError:
            continue
        for i, line in enumerate(lines):
            if re.search(r"copyright|\(c\)|licen[cs]e", line, re.I) and COMMENT_LINE.match(line):
                start = i
                while start > 0 and COMMENT_LINE.match(lines[start - 1]) and lines[start - 1].strip():
                    start -= 1
                end = i
                while end + 1 < len(lines) and COMMENT_LINE.match(lines[end + 1]) and end - start < 80:
                    end += 1
                found = f"--- {file.name} (its header)\n\n" + "\n".join(lines[start:end + 1]).rstrip() + "\n"
                # "See notice at the end of this file" (pugixml, stb): that notice too.
                if re.search(r"end\W+of\W+(this|the)\W+file", "\n".join(lines[start:end + 1]), re.I):
                    for j in range(len(lines) - 1, end, -1):
                        if re.search(r"permission is hereby granted|copyright", lines[j], re.I):
                            first = j
                            while first > end + 1 and lines[first - 1].strip() and COMMENT_LINE.match(lines[first - 1]):
                                first -= 1
                            last = j
                            while last + 1 < len(lines) and COMMENT_LINE.match(lines[last + 1]) and last - first < 60:
                                last += 1
                            found += f"\n--- {file.name} (its end)\n\n" + "\n".join(lines[first:last + 1]).rstrip() + "\n"
                            break
                return found
    return ""


def third_party(forks: pathlib.Path, core: str) -> tuple[str, int]:
    fork = FORKS[core]
    libraries = []
    for parent in fork.get("parents", []):
        folder = forks / parent
        if folder.is_dir():
            # A build folder left in a checkout (name-build, a CMake cache) is no library.
            libraries += sorted((p for p in folder.iterdir() if p.is_dir() and not p.name.startswith(".")
                                 and not p.name.endswith("-build") and p.name != "cmake"
                                 and not (p / "CMakeCache.txt").exists()),
                                key=lambda p: p.name.lower())
    libraries += [forks / lib for lib in fork.get("libraries", []) if (forks / lib).is_dir()]
    parts = [
        f"The libraries bundled in the {core} core's fork, and their licence files as the fork carries them.\n"
        "Each library is under its own terms, as below. The core is distributed, with the rest of\n"
        f"Furoshiki, under the {LICENCE_TITLES[fork.get('licence', 'GPL-3.0')]} (COPYING.txt).\n"
        "This list is made from the fork's folders of bundled libraries: it may name a library the\n"
        "core does not link.\n"]
    for notice in fork.get("notices", []):
        text = decoded((forks / notice).read_bytes()).rstrip()
        parts.append("=" * 78 + f"\n{notice}\n" + "=" * 78 + "\n" + text + "\n")
    seen: dict[str, str] = {}
    unchecked, headers_only = [], []
    for library in libraries:
        name = library.relative_to(forks).as_posix()
        if not any(library.iterdir()):
            unchecked.append(name)
            continue
        files = licence_files(library)
        if not files:
            notice = header_notice(library)
            if notice:
                parts.append("=" * 78 + f"\n{name}\n" + "=" * 78 + "\n" + notice)
            else:
                headers_only.append(name)
            continue
        parts.append("=" * 78 + f"\n{name}\n" + "=" * 78 + "\n")
        for file in files:
            data = file.read_bytes()
            digest = hashlib.sha256(data).hexdigest()
            where = file.relative_to(forks).as_posix()
            if digest in seen:
                parts.append(f"--- {where}: the same text as {seen[digest]}\n")
                continue
            seen[digest] = where
            parts.append(f"--- {where}\n\n" + decoded(data).rstrip() + "\n")
    if headers_only:
        parts.append("=" * 78 + "\nLibraries whose terms are stated in their source files' headers\n" + "=" * 78 + "\n"
                     + "\n".join(headers_only) + "\n")
    if unchecked:
        parts.append("=" * 78 + "\nNot checked out where this list was made (submodules)\n" + "=" * 78 + "\n"
                     + "\n".join(unchecked) + "\n")
        print(f"licences: {core}: {len(unchecked)} empty library folder(s), not checked out: {', '.join(unchecked)}",
              file=sys.stderr)
    return "\n".join(parts), len(libraries)


def font_names(path: pathlib.Path) -> dict[int, str]:
    """A TrueType or OpenType font's name table: copyright (0), licence (13), its address (14)."""
    data = path.read_bytes()
    count = struct.unpack_from(">H", data, 4)[0]
    for i in range(count):
        tag, _, offset, _ = struct.unpack_from(">4sIII", data, 12 + 16 * i)
        if tag != b"name":
            continue
        _, records, strings = struct.unpack_from(">HHH", data, offset)
        names: dict[int, str] = {}
        for r in range(records):
            platform, _, language, name_id, length, at = struct.unpack_from(">HHHHHH", data, offset + 6 + 12 * r)
            raw = data[offset + strings + at: offset + strings + at + length]
            if platform == 3 and language == 0x409:
                names[name_id] = raw.decode("utf-16-be", errors="replace")
            elif platform == 1 and name_id not in names:
                names[name_id] = raw.decode("latin-1")
        return names
    return {}


def ofl_body(root: pathlib.Path) -> str:
    text = (root / "home/fonts/OFL-DotGothic16.txt").read_text(encoding="utf-8")
    return text[text.index("-----"):]


def font_notice(font: pathlib.Path, root: pathlib.Path) -> str:
    names = font_names(font)
    head = f"{font.name}\n\n{names.get(0, '').strip()}\n\n{names.get(13, '').strip()}\n{names.get(14, '').strip()}\n\n"
    if "Open Font License" in names.get(13, "") or "OFL" in names.get(14, ""):
        return head + ofl_body(root)
    if "Apache" in names.get(13, ""):
        return head + "The Apache License, version 2.0: Apache-2.0.txt.\n"
    return head


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--platform", choices=sorted(PLATFORM_CORES), required=True)
    parser.add_argument("--root", type=pathlib.Path, required=True)
    parser.add_argument("--forks", type=pathlib.Path, required=True)
    parser.add_argument("--out", type=pathlib.Path, required=True)
    parser.add_argument("--cores", default="")
    parser.add_argument("--no-cores", action="store_true",
                        help="package carries no cores (write only base program/app licences)")
    parser.add_argument("--lenient", action="store_true",
                        help="report missing texts but do not fail (a dev build in a checkout without every submodule)")
    args = parser.parse_args()
    root, forks, out = args.root.resolve(), args.forks.resolve(), args.out
    if args.no_cores:
        cores = []
    else:
        cores = [c for c in args.cores.split(",") if c] or PLATFORM_CORES[args.platform]
    missing = []
    out.mkdir(parents=True, exist_ok=True)
    if cores:
        (out / "third-party").mkdir(exist_ok=True)

    def put(source: pathlib.Path, name: str):
        if not source.is_file():
            missing.append(str(source))
            return
        (out / name).write_bytes(source.read_bytes())

    for source, name, platforms in TEXTS:
        if args.platform in platforms:
            put(root / source, name)
    for ofl in sorted((root / "home/fonts").glob("OFL-*.txt")):
        put(ofl, ofl.name)
    if args.platform in ("windows", "linux"):
        summary_dir = root / "titles" / "summaries-ja"
        if summary_dir.is_dir():
            summary_lines = []
            for file in sorted(summary_dir.glob("*.json")):
                found = json.loads(file.read_text(encoding="utf-8"))
                record = root / "titles" / file.name
                title = json.loads(record.read_text(encoding="utf-8")).get("title", file.stem) if record.is_file() else file.stem
                if found.get("url"):
                    summary_lines.append(f"{title}\n{found['url']}")
            if summary_lines:
                (out / "Japanese-summaries-CC-BY-SA-4.0.txt").write_text(
                    "Japanese game summaries\n\n"
                    "The Japanese summaries on the game pages are the opening of each game's article on the\n"
                    "Japanese Wikipedia, shortened, by Wikipedia's contributors. Licence: Creative Commons\n"
                    "Attribution-ShareAlike 4.0 International (CC BY-SA 4.0).\n"
                    "https://creativecommons.org/licenses/by-sa/4.0/\n\n" + "\n\n".join(summary_lines) + "\n",
                    encoding="utf-8",
                )
    for core in cores:
        if core not in FORKS:
            missing.append(f"no such core: {core}")
            continue
        for source, name in FORKS[core]["licences"]:
            put(forks / source, name)
        text, count = third_party(forks, core)
        (out / "third-party" / f"{core}.txt").write_text(text, encoding="utf-8")
        print(f"licences: third-party/{core}.txt: {count} libraries")
    if args.platform in ("windows", "linux") and "ppsspp" in cores:
        # PPSSPP's fonts beside its core (cores/ppsspp): Roboto Condensed (Apache), Roboto
        # SemiCondensed and Inconsolata (OFL). Each notice is read from the font's own name table.
        for font in sorted((forks / "ppsspp/assets").glob("*.ttf")):
            (out / f"PPSSPP-font-{font.stem}.txt").write_text(font_notice(font, root), encoding="utf-8")
    if args.platform == "android" and "armsx2" in cores:
        # Font Awesome (fa-solid-900.ttf, PCSX2's icons), from the list of PCSX2's libraries.
        listing = forks / "armsx2/bin/docs/ThirdPartyLicenses.html"
        found = re.search(r'<div id="fontawesome">(.*?)</div>', listing.read_text(encoding="utf-8"), re.S) \
            if listing.is_file() else None
        if found:
            text = html.unescape(re.sub(r"<[^>]+>", "", found.group(1))).strip()
            (out / "FontAwesome-LICENSE.txt").write_text(text + "\n", encoding="utf-8")
        else:
            missing.append(f"{listing}: Font Awesome's licence")
    for problem in missing:
        print(f"licences: missing {problem}", file=sys.stderr)
    return 1 if missing and not args.lenient else 0


if __name__ == "__main__":
    sys.exit(main())
