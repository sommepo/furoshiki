#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Make one core's zip for one platform, as Settings › Cores installs it (docs/cores.md, "Inside
one core zip"):

    tools/core-zip.py --id ID --platform PLATFORM --folder FOLDER --core-json FILE
                      --revision N --upstream-version V --source-commit SHA
                      [--min-program 0.7.0] [--licence SPDX-ID] [--source-url URL]
                      [--forks REPO] [--copying FILE] [--third-party FILE]
                      [--libraries DIR] --out ZIP

FOLDER holds what the core runs with: its file (reader_core_<id>.dll or .so, or on Android
libreader_core_<id>.so), and on Linux its lib/ and data folders (tools/core-folder-linux.sh makes
one). FILE is the core's core.json as the program writes it (the core-json tool, or a kept
program/core-info/<id>.json, whose "core" is taken). The zip gets:
  core.json   the core's, with its revision, versions, licence and source added, and the version
              of the script interface it offers ("script_api", 1 where FILE does not say)
  COPYING.txt the licence the core is distributed under: the fork's own file (tools/licences.py's
              FORKS), or the GPL version 3's text where the core is GPL-3.0 and the fork's file
              is version 2's (that file is then in licenses/), or --copying
  SOURCE.txt  where its source is: the repository, the tag cores-<id>-r<N> and the commit
  licenses/   the fork's other licence texts, and third-party/<id>.txt (tools/licences.py), or
              --third-party; with --libraries, every file under DIR as well (the licence texts
              of the libraries in a Linux core's lib/ or linked into it, tools/lib_licences.py)
--licence is the core's licence as core.json says it: tools/licences.py's FORKS has it for each
core (GPL-3.0 where it says none; xsystem4 and openbgi are under the GPL version 2).
Files are stored in name order with one date, so the same folder makes the same zip. Prints the
asset's line for the index (cores-index.py takes the zip itself): size, unpacked size, sha256.
"""
import argparse
import hashlib
import json
import pathlib
import sys
import zipfile

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import licences  # noqa: E402

PLATFORMS = ("windows-x64", "linux-x64", "android-arm64", "android-x64")
DATE = (2026, 1, 1, 0, 0, 0)


def core_file(core_id: str, platform: str) -> str:
    if platform == "windows-x64":
        return f"reader_core_{core_id}.dll"
    if platform.startswith("android"):
        return f"libreader_core_{core_id}.so"
    return f"reader_core_{core_id}.so"


def max_glibc(folder: pathlib.Path) -> str:
    """The newest GLIBC_x.y a file in the folder needs (Linux), or empty."""
    import re
    newest = (0, 0)
    for path in folder.rglob("*"):
        if path.is_file() and not path.is_symlink():
            data = path.read_bytes()
            if not data.startswith(b"\x7fELF"):
                continue
            for match in re.finditer(rb"GLIBC_(\d+)\.(\d+)", data):
                newest = max(newest, (int(match.group(1)), int(match.group(2))))
    return f"{newest[0]}.{newest[1]}" if newest != (0, 0) else ""


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--id", required=True)
    parser.add_argument("--platform", choices=PLATFORMS, required=True)
    parser.add_argument("--folder", type=pathlib.Path, required=True)
    parser.add_argument("--core-json", type=pathlib.Path, required=True)
    parser.add_argument("--revision", type=int, required=True)
    parser.add_argument("--upstream-version", required=True)
    parser.add_argument("--source-commit", required=True)
    parser.add_argument("--min-program", default="0.7.0")
    parser.add_argument("--licence")
    parser.add_argument("--source-url", default="https://github.com/sommepo/furoshiki")
    parser.add_argument("--forks", type=pathlib.Path, default=HERE.parents[1])
    parser.add_argument("--copying", type=pathlib.Path)
    parser.add_argument("--third-party", type=pathlib.Path)
    parser.add_argument("--libraries", type=pathlib.Path)
    parser.add_argument("--out", type=pathlib.Path, required=True)
    args = parser.parse_args()

    folder = args.folder
    binary = core_file(args.id, args.platform)
    if not (folder / binary).is_file():
        print(f"core-zip: no {binary} in {folder}", file=sys.stderr)
        return 1
    given = json.loads(args.core_json.read_text(encoding="utf-8"))
    core = given.get("core", given)  # a kept program/core-info/<id>.json, or core.json itself
    if core.get("format") != 1 or not core.get("key") or not core.get("app"):
        print(f"core-zip: {args.core_json} is not a core.json", file=sys.stderr)
        return 1
    fork = licences.FORKS.get(args.id)
    licence = args.licence or (fork or {}).get("licence", "GPL-3.0")
    tag = f"cores-{args.id}-r{args.revision}"
    core.update({
        "id": args.id,
        "revision": args.revision,
        "upstream_version": args.upstream_version,
        "min_program": args.min_program,
        "licence": licence,
        "source_url": args.source_url,
        "source_commit": args.source_commit,
        "source_tag": tag,
    })
    core.pop("source", None)
    core.setdefault("script_api", 1)  # a core.json kept by a program from before the field

    members: dict[str, bytes | pathlib.Path] = {}
    for path in sorted(folder.rglob("*")):
        if path.is_symlink():
            print(f"core-zip: {path} is a link; a core's zip has none", file=sys.stderr)
            return 1
        if path.is_file():
            name = path.relative_to(folder).as_posix()
            if name in ("core.json", "COPYING.txt", "SOURCE.txt") or name.startswith("licenses/"):
                continue
            members[name] = path
    members["core.json"] = (json.dumps(core, ensure_ascii=False, indent=1) + "\n").encode()

    if args.copying:
        members["COPYING.txt"] = args.copying
    elif fork:
        source, own_name = fork["licences"][0]
        own = args.forks / source
        gpl3 = HERE.parent / "COPYING"
        if licence == "GPL-3.0" and "Version 3, 29 June 2007" not in own.read_text(encoding="utf-8", errors="replace")[:2000]:
            # The project's own file is the GPL version 2's text ("or any later version"), and the
            # core is distributed under version 3: the zip has version 3's text as its licence and
            # the project's file beside the other licence texts.
            members["COPYING.txt"] = gpl3
            members[f"licenses/{own_name}"] = own
        else:
            members["COPYING.txt"] = own
        for other, name in fork["licences"][1:]:
            members[f"licenses/{name}"] = args.forks / other
    else:
        print(f"core-zip: {args.id} is not in tools/licences.py's FORKS: give --copying and --third-party", file=sys.stderr)
        return 1
    if args.third_party:
        members[f"licenses/third-party/{args.id}.txt"] = args.third_party
    elif fork:
        text, _ = licences.third_party(args.forks, args.id)
        members[f"licenses/third-party/{args.id}.txt"] = text.encode()
    if args.libraries:
        for path in sorted(args.libraries.rglob("*")):
            if path.is_file():
                members[f"licenses/{path.relative_to(args.libraries).as_posix()}"] = path
    if args.id == "vita3k" and args.platform == "windows-x64":
        openssl_lic = args.forks / "vita3k/build-core-windows/external/openssl/LICENSE.txt"
        if not openssl_lic.is_file():
            print(f"core-zip: no OpenSSL licence at {openssl_lic}: the Vita3K core for Windows links OpenSSL "
                  "and its zip must carry the licence (build the core first)", file=sys.stderr)
            return 1
        members["licenses/OpenSSL-LICENSE.txt"] = openssl_lic
    if args.id == "ppsspp" and args.platform in ("windows-x64", "linux-x64"):
        for font in sorted((args.forks / "ppsspp/assets").glob("*.ttf")):
            members[f"licenses/PPSSPP-font-{font.stem}.txt"] = licences.font_notice(font, HERE.parents[1]).encode()
    if args.id == "armsx2" and args.platform.startswith("android"):
        import html as html_mod
        import re as re_mod
        listing = args.forks / "armsx2/bin/docs/ThirdPartyLicenses.html"
        found = re_mod.search(r'<div id="fontawesome">(.*?)</div>', listing.read_text(encoding="utf-8"), re_mod.S) \
            if listing.is_file() else None
        if found:
            members["licenses/FontAwesome-LICENSE.txt"] = (
                html_mod.unescape(re_mod.sub(r"<[^>]+>", "", found.group(1))).strip() + "\n"
            ).encode()
    members["SOURCE.txt"] = (
        f"The source of this core is in {args.source_url}\n"
        f"at the tag {tag}, commit {args.source_commit}.\n"
        f"It is {core.get('name') or args.id} {args.upstream_version}, revision {args.revision} of Furoshiki's {core.get('system') or args.id} core,\n"
        f"built for {args.platform}. The fork's folder in that tree, with its submodules, is what it was built from.\n"
    ).encode()
    for name, value in members.items():
        if isinstance(value, pathlib.Path) and not value.is_file():
            print(f"core-zip: {value} is missing (for {name})", file=sys.stderr)
            return 1

    args.out.parent.mkdir(parents=True, exist_ok=True)
    unpacked = 0
    with zipfile.ZipFile(args.out, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name in sorted(members):
            value = members[name]
            data = value.read_bytes() if isinstance(value, pathlib.Path) else value
            info = zipfile.ZipInfo(name, DATE)
            executable = isinstance(value, pathlib.Path) and value.stat().st_mode & 0o111
            info.external_attr = (0o100755 if executable else 0o100644) << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(info, data)
            unpacked += len(data)
    data = args.out.read_bytes()
    asset = {"size": len(data), "unpacked_size": unpacked, "sha256": hashlib.sha256(data).hexdigest()}
    if args.platform == "linux-x64":
        asset["max_glibc"] = max_glibc(folder)
    print(json.dumps({"zip": str(args.out), "platform": args.platform, **asset}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
