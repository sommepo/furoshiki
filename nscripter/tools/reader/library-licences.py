#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""The licence texts of the libraries linked into the NScripter core, for its zip:

    tools/reader/library-licences.py DIR

Writes DIR/LIBRARIES-BUILT-IN.txt (each library with its licence and where its source is) and
DIR/libraries/<library>/ (its licence texts). They are the same on every platform. The texts come
from the sources that build-deps.sh fetched (NSCRIPTER_TOOLS, by default
~/.local/share/nscripter-reader), whose versions and addresses are read from that script. Stops when
a text is missing, or when build-deps.sh fetches something that has no entry here.
"""
import html
import os
import pathlib
import re
import sys
import tarfile

HERE = pathlib.Path(__file__).resolve().parent
TOOLS = pathlib.Path(os.environ.get("NSCRIPTER_TOOLS") or pathlib.Path.home() / ".local/share/nscripter-reader")
# What build-deps.sh fetches: the licence, and the files with its text (the library's folder left out).
FETCHED = {
    "SDL2": ("zlib", ["LICENSE.txt"]),
    "SDL2_image": ("zlib; stb_image in it: MIT or public domain", ["LICENSE.txt", "src/stb_image.h"]),
    "SDL2_mixer": ("zlib; minimp3 in it: CC0-1.0; stb_vorbis in it: MIT or public domain",
                   ["LICENSE.txt", "src/codecs/minimp3/LICENSE", "src/codecs/stb_vorbis/stb_vorbis.h"]),
    "SDL2_ttf": ("zlib", ["LICENSE.txt"]),
    "freetype": ("FreeType License", ["docs/FTL.TXT"]),
    "lua": ("MIT", ["doc/readme.html"]),
    "bzip2": ("bzip2 licence (BSD style)", ["LICENSE"]),
    "pl_mpeg": ("MIT", None),
}
MIT = re.compile(r"(Copyright[^\n]*\n(?:[^\n]*\n){0,3}?\s*Permission is hereby granted.*?SOFTWARE\.)", re.S)
BSTRING = "nscripter/src/ponscripter (the Better String Library, Paul Hsieh): BSD licence or the GPL, used here under the GPL"


def notice(name: str, text: str) -> str:
    """The licence in a source file or a page, without the rest of it."""
    if name.endswith(".html"):
        text = html.unescape(re.sub(r"<[^>]+>", "", text))
    found = MIT.search(text)
    if not found:
        sys.exit(f"library-licences: no licence text in {name}")
    return found.group(1).strip() + "\n"


def main() -> None:
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = pathlib.Path(sys.argv[1])
    script = (HERE / "build-deps.sh").read_text(encoding="utf-8")
    script = script.replace("$sdl", re.search(r"^sdl=(\S+)$", script, re.M).group(1))
    rows, texts_of = [], {}
    fetched = re.findall(r'^get (\S+) [0-9a-f]{64} "?([^"\s]+)"?$', script, re.M)
    if {re.sub(r"(-[\d.]+\.tar\.gz|\.h)$", "", file) for file, _ in fetched} != set(FETCHED):
        sys.exit("library-licences: build-deps.sh and this list do not name the same libraries")
    for file, address in fetched:
        name = re.sub(r"(-[\d.]+\.tar\.gz|\.h)$", "", file)
        licence, texts = FETCHED[name]
        source = TOOLS / "downloads" / file
        if not source.is_file():
            sys.exit(f"library-licences: no {source}: run build-deps.sh")
        folder = out / "libraries" / name
        folder.mkdir(parents=True, exist_ok=True)
        if texts is None:
            header = source.read_text(encoding="utf-8")
            if "SPDX-License-Identifier: MIT" not in header[:400]:
                sys.exit(f"library-licences: {file} no longer says MIT")
            # It names the licence and its author; the licence's text is the same in every library.
            title = header[:header.index("-- Synopsis")].strip("/* \n")
            permission = MIT.search(texts_of["lua"]).group(1)
            (folder / "LICENSE.txt").write_text(title + "\n\n" + permission[permission.index("Permission is"):] + "\n", encoding="utf-8")
        else:
            with tarfile.open(source) as archive:
                for text in texts:
                    member = archive.extractfile(f"{file.removesuffix('.tar.gz')}/{text}")
                    data = member.read().decode("utf-8", "replace")
                    target = pathlib.PurePath(text)
                    if target.suffix in (".h", ".html"):
                        data = notice(text, data)
                        texts_of[name] = data
                        target = target.with_suffix(".txt") if target.suffix == ".h" else pathlib.PurePath("LICENSE.txt")
                    elif len(texts) > 1 and target.parent.name:
                        target = pathlib.PurePath(f"{target.parent.name}-{target.name}.txt")
                    (folder / target.name).write_text(data, encoding="utf-8")
        rows.append(f"{file.removesuffix('.tar.gz')}: {licence} ({address})")
    (out / "LIBRARIES-BUILT-IN.txt").write_text(
        "The libraries linked into this core, with their licences and where their source is. They are\n"
        "unchanged. Their licence texts are in libraries/.\n\n" + "\n".join(rows) + f"\n\nIn the source of the core itself:\n{BSTRING}\n",
        encoding="utf-8")
    print(f"library-licences: {len(rows)} libraries", file=sys.stderr)


main()
