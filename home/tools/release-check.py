#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Whether a Windows package, a Linux tarball or an Android APK of Furoshiki may be published.

    tools/release-check.py [--eden | --no-cores] ZIP-OR-APK-OR-TARBALL
    tools/release-check.py [--eden | --no-cores] --folder FOLDER
    tools/release-check.py --core CORE-ZIP

--no-cores: reject bundled cores on every platform, including those available separately.

--core: one core's zip for Settings › Cores (tools/core-zip.py; docs/cores.md, "GPL compliance").
Refused besides what is refused in a package: Eden's core or files, a core that is not one of the
published ones (PUBLIC_CORES: the Rance X fork's xsystem4_rancex never is), a core whose RUNPATH or RPATH
names a folder of the build machine (/home/..., /srv/...), no valid core.json (its id, console,
interface version, revision and source commit), no core file named by its id, and no
COPYING.txt, SOURCE.txt or licenses/third-party/<id>.txt.

--eden: a build with Eden's core (READER_HOME_EDEN=1), which is never published and carries Eden's
core, its driver hooks and every game script and character table; the rest is refused as for
a published package.

Refuses (exit 1, each finding on a line) a package that has
- Eden's core (reader_core_eden*) or the driver hooks it loads Turnip with (adrenotools'):
  the maintainer's alone, never published;
- a core that is not one of the published ones (PUBLIC_CORES below), or one that is published
  only as a core's own zip (DOWNLOADED_ONLY: the PC engines' xsystem4, openbgi, lucifen, nscripter and siglus, and pc98,
  which no package carries; from 0.7 every public core is downloaded);
- the text server (its WebSocket handshake), the dev line's;
- in the program, what the public tree leaves out between its dev-only marks: a program built from
  the private repository and not from public-tree.py export (DEV_ONLY; in the private repository
  every text between the marks of the program's C++ is looked for as well);
- a game script (.lua) or a character table (.charset), as files or built into the program
  (a Qt resource's name in reader-home.exe): a published build installs them from the
  published lists;
- in any program, library or text file (settings, JSON, web pages, scripts, Android's compiled
  XML and string resources): a save sync service's address (a private network's address with
  the service's port, a Tailscale name), the maintainer's address or devices' serials; and, in
  a core, save sync of its own (the words "save sync" and the like, as the reader forks' public
  builds were checked with strings); in the program, the pairing link (a published build has
  no save sync: HOME_PUBLIC; the names of its settings stay, in the shared settings);
- no licence, notices or source offer (COPYING.txt, NOTICES.txt, SOURCE.txt), or not the licence
  texts tools/licences.py writes (licenses/: the LGPL, the Apache licence, the names data's ODbL,
  the fonts' OFL; third-party/ for each core).
In the private repository the markers of ../../publish.json are looked for as well. Paths
of the machine the build was made on (where a library's asserts keep their source file's
name) are counted and said, not refused: the forks' published packages have them too. In a
text file such a path is refused.
"""
import json
import pathlib
import re
import sys
import tarfile
import zipfile

HERE = pathlib.Path(__file__).resolve().parent
POLICY = HERE.parents[1] / "publish.json"

# A save sync service's address: a private or Tailscale network's address with its port
# (8642), or any *.ts.net name. Examples of the code and its tests (192.168.1.5, .50,
# example.ts.net, your-tailnet) are not addresses of anyone's.
ADDRESS = re.compile(rb"(?:\b(?:192\.168|10\.\d{1,3}|172\.(?:1[6-9]|2\d|3[01])|100\.(?:6[4-9]|[7-9]\d|1[01]\d|12[0-7]))"
                     rb"\.\d{1,3}\.\d{1,3}:8642\b|\b[A-Za-z0-9-]+\.[A-Za-z0-9-]+\.ts\.net\b)")
EXAMPLES = re.compile(rb"192\.168\.1\.50?:|example|your-tailnet", re.I)
SAVE_SYNC = re.compile(rb"save[ _-]?sync", re.I)
# What only the private line's program has: the pairing link.
PAIRING = re.compile(rb"readersync:", re.I)
BUILD_PATH = re.compile(rb"(?:/srv/[a-z][a-z0-9_-]*/|/home/[a-z][a-z0-9_-]*/)")
NEEDED = ("COPYING.txt", "NOTICES.txt", "SOURCE.txt", "licenses/LGPL-3.0.txt", "licenses/Apache-2.0.txt",
          "licenses/Names-data-ODbL-DbCL.txt", "licenses/OFL-DotGothic16.txt", "licenses/OFL-ZenKakuGothicNew.txt",
          "licenses/OFL-ZenOldMincho.txt", "licenses/OFL-MPLUSRounded1c.txt")
# The text server answers a WebSocket handshake with this (RFC 6455). Its key's GUID is no mark:
# the program's own client of a texthooker (src/ws_client.cpp, public) hashes the same one.
WEBSOCKET = b"101 Switching Protocols"
# The published cores, by the id in their file's name. A new public core is added here.
PUBLIC_CORES = {"station", "flycast", "ppsspp", "azahar", "pcsx2", "armsx2", "vita3k", "melonds", "xsystem4", "openbgi", "lucifen", "nscripter", "siglus", "pc98"}
# Published only as their own zips for Settings › Cores, never inside a package.
DOWNLOADED_ONLY = {"xsystem4", "openbgi", "lucifen", "nscripter", "siglus", "pc98"}
# What Eden's, ARMSX2's and Vita3K's cores open a GPU driver with on Android (adrenotools). In a published
# file only beside those of DRIVER_CORES.
DRIVER_HOOKS = ("libhook_impl.so", "libmain_hook.so", "libfile_redirect_hook.so", "libgsl_alloc_hook.so")
DRIVER_CORES = {"armsx2", "vita3k"}
# Texts that only the dev line's program has: from between dev-only marks (public-tree.py cuts them) or
# outside READER_NO_DEV_FEATURES. A part that becomes public is taken out here.
DEV_ONLY = {b"ff7-hand": "the popup's FF7 style", b"krkrrel": "how KiriKiri games are recognised",
            b"cs2conf": "how CatSystem2 games are recognised",
            b"Skip to &unread text": "Skip to unread text",
            b"&Open up the line": "Open up the line"}
# The folders whose C++ the program is built from.
PROGRAM_SOURCES = ("home/src", "shared", "cores")
# The marks, put together here so that public-tree.py does not take these lines for them.
MARKED = re.compile(r"(?ms)^[^\n]*\[dev{0}[^\n]*$(.*?)^[^\n]*dev{0}\][^\n]*$".replace("{0}", " only"))


def texts_of(code: str) -> set[bytes]:
    """The texts of C++ code as a program holds them: string literals, and the lines of raw ones."""
    texts = set()
    for line in code.splitlines():
        literals = re.findall(r'"((?:[^"\\]|\\.)*)"', line)
        # A stylesheet or a page in a raw string is in the program line by line.
        texts.update(text for text in (*literals, line.strip()) if len(text) >= 12 and "\\" not in text)
    return {text.encode() for text in texts}


def dev_only_texts(root: pathlib.Path) -> set[bytes]:
    """The texts between dev-only marks in the program's C++ that are nowhere outside them."""
    private, public = set(), []
    for folder in PROGRAM_SOURCES:
        for path in sorted((root / folder).rglob("*")):
            if path.suffix not in (".cpp", ".h", ".inc") or "tests" in path.parts or "libchdr" in path.parts:
                continue
            code = path.read_text(encoding="utf-8", errors="replace")
            for part in MARKED.findall(code):
                private |= texts_of(part)
            public.append(MARKED.sub("", code))
    everything = "\n".join(public).encode()
    return {text for text in private if text not in everything}


MACHINE_PATH = "a path of the maintainer's machine"


def markers():
    """publish.json's markers (pattern, what, allowed), where this is the private repository."""
    if not POLICY.is_file():
        return []
    rules = json.loads(POLICY.read_text(encoding="utf-8"))
    allowed = [re.compile(re.escape(word).encode(), re.I) for word in rules.get("allowed", [])]
    found = []
    for marker in rules["markers"]:
        found.append((re.compile(marker["pattern"].encode()), marker["what"], [] if marker.get("always") else allowed))
    return found


def runs(data: bytes):
    """The text in a binary as strings(1) finds it: ASCII, UTF-16LE and UTF-16BE runs."""
    for match in re.finditer(rb"[\x20-\x7e]{5,}", data):
        yield match.group()
    for encoding, pattern in (("utf-16-le", rb"(?:[\x20-\x7e]\x00){5,}"), ("utf-16-be", rb"(?:\x00[\x20-\x7e]){5,}")):
        for match in re.finditer(pattern, data):
            yield match.group().decode(encoding).encode()


# --eden: Eden's core and the game scripts are this package's (a build with Eden's core).
EDEN = False


def check_binary(name: str, data: bytes, personal, dev_only=frozenset()) -> tuple[list, int]:
    problems, paths = [], 0
    core = re.search(r"(?:^|/)(?:lib)?reader_core_[^/]+\.(?:dll|so)$", name) is not None
    # The program: Windows' executable, and on Android the app's native library and its code.
    program = name.endswith(("Furoshiki.exe", "reader-home.exe", "reader-home.bin", "libfuroshiki.so")) or re.search(r"(^|/)classes\d*\.dex$", name) is not None
    sync_words = 0
    if program and not EDEN and not name.endswith(".dex"):
        has = lambda text: text in data or text.decode().encode("utf-16-le") in data
        problems += [f"{name}: {what} built in: not a build of the public tree"
                     for text, what in DEV_ONLY.items() if has(text)]
        found = sorted(text for text in dev_only if has(text))
        if found:
            problems.append(f"{name}: {len(found)} texts from between dev-only marks: not a build of the public tree: "
                            + found[0][:100].decode())
    for text in runs(data):
        if ADDRESS.search(text) and not EXAMPLES.search(text):
            problems.append(f"{name}: a save sync address: {text[:100].decode(errors='replace')}")
        for pattern, what, allowed in personal:
            # The machine's paths are build paths in a binary (counted below), not findings.
            if what != MACHINE_PATH and pattern.search(text) and not any(word.search(text) for word in allowed):
                problems.append(f"{name}: {what}: {text[:100].decode(errors='replace')}")
        if BUILD_PATH.search(text):
            paths += 1
        if SAVE_SYNC.search(text):
            sync_words += 1
        if program and WEBSOCKET in text:
            problems.append(f"{name}: the text server built in (its WebSocket handshake)")
        # A script's name in the app's code is an example of one (Console.kt); a resource's
        # name in a native program is a file built in. A script is named by its game's ID, four
        # characters at least: "1.lua" is machine code or two strings side by side, not a file.
        if program:
            if not EDEN and not name.endswith(".dex") and re.fullmatch(rb"[A-Za-z0-9_.-]{4,}\.(lua|charset)", text):
                problems.append(f"{name}: a game script or character table built in: {text.decode()}")
            if PAIRING.search(text):
                problems.append(f"{name}: save sync's pairing built in: {text[:100].decode(errors='replace')}")
    if core and sync_words:
        problems.append(f"{name}: save sync in a core ({sync_words} strings): the cores carry none of their own")
    if program and sync_words:
        print(f"release-check: {name}: {sync_words} save sync strings (the shared settings' names, no address in it)")
    return problems, paths


# Files that hold text in a form of their own: Android's compiled XML and its string resources.
COMPILED_TEXT = (".xml", ".arsc")


def check_text(name: str, data: bytes, personal) -> list:
    """The addresses and personal markers in a text file, or in a file that holds compiled text.
    Nothing for any other binary file (pictures, fonts, sounds)."""
    binary = b"\0" in data[:65536]
    if binary and data[:2] in (b"\xff\xfe", b"\xfe\xff"):
        lines = data.decode("utf-16", errors="replace").encode().splitlines()
    elif binary and not name.lower().endswith(COMPILED_TEXT):
        return []
    else:
        lines = runs(data) if binary else data.splitlines()
    problems = []
    for line in lines:
        if ADDRESS.search(line) and not EXAMPLES.search(line):
            problems.append(f"{name}: a save sync address: {line[:100].decode(errors='replace')}")
        for pattern, what, allowed in personal:
            if pattern.search(line) and not any(word.search(line) for word in allowed):
                problems.append(f"{name}: {what}: {line[:100].decode(errors='replace')}")
    return problems


def check(members, no_cores=False) -> int:
    """MEMBERS: (name, read()) of the package's files, names relative to its folder."""
    personal = markers()
    dev_only = dev_only_texts(POLICY.parent) if POLICY.is_file() and not EDEN else frozenset()
    problems, paths, names = [], 0, []
    for name, read in members:
        names.append(name)
        base = name.rsplit("/", 1)[-1]
        if "reader_core_eden" in base.lower() and not EDEN:
            problems.append(f"{name}: Eden's core")
        core = re.match(r"(?:lib)?reader_core_([a-z0-9_]+?)(?:_android)?\.", base.lower())
        if no_cores and core:
            problems.append(f"{name}: unexpected bundled core")
        elif core and core.group(1) not in PUBLIC_CORES and core.group(1) != "eden":
            problems.append(f"{name}: not a published core (PUBLIC_CORES in release-check.py)")
        elif core and core.group(1) in DOWNLOADED_ONLY:
            problems.append(f"{name}: a core published only as its own zip, never in a package (DOWNLOADED_ONLY)")
        if base in DRIVER_HOOKS and not EDEN and no_cores:
            problems.append(f"{name}: a core's driver hooks in a package without cores")
        if base.lower().endswith((".lua", ".charset")) and not EDEN:
            problems.append(f"{name}: a game script or character table")
        # Linux's: a library with its version after .so, the program (reader-home.bin), WebEngine's process.
        if base.lower().endswith((".exe", ".dll", ".so", ".dex", ".bin")) or re.search(r"\.so(\.\d+)+$", base) or base == "QtWebEngineProcess":
            found, count = check_binary(name, read(), personal, dev_only)
            problems += found
            paths += count
        else:
            problems += check_text(name, read(), personal)
    for needed in NEEDED:
        if not any(n == needed or n.endswith("/" + needed) for n in names):
            problems.append(f"no {needed} in the package")
    # Each core's list of its fork's libraries (licenses/third-party/<fork>.txt).
    for name in names:
        core = re.search(r"(?:^|/)(?:lib)?reader_core_([a-z0-9]+)\.(?:dll|so)$", name)
        if core and not any(n.endswith(f"licenses/third-party/{core.group(1)}.txt") for n in names):
            problems.append(f"{name}: no licenses/third-party/{core.group(1)}.txt in the package")
    for problem in dict.fromkeys(problems):
        print(problem)
    if paths:
        print(f"release-check: {paths} paths of the build machine in the binaries (source file names of asserts)")
    print(f"release-check: {len(names)} files, {len(dict.fromkeys(problems))} problem(s)", file=sys.stderr)
    return 1 if problems else 0


def elf_run_paths(data: bytes) -> list[str]:
    """An ELF file's DT_RPATH and DT_RUNPATH entries (64-bit little-endian only)."""
    import struct
    if not data.startswith(b"\x7fELF") or data[4] != 2 or data[5] != 1:
        return []
    shoff, = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum = struct.unpack_from("<HH", data, 0x3A)
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + i * shentsize) for i in range(shnum)]
    paths = []
    for name, kind, flags, addr, offset, size, link, info, align, entsize in sections:
        if kind != 6:  # SHT_DYNAMIC
            continue
        strtab = sections[link]
        for at in range(offset, offset + size, 16):
            tag, value = struct.unpack_from("<qQ", data, at)
            if tag in (15, 29):  # DT_RPATH, DT_RUNPATH
                start = strtab[4] + value
                paths.append(data[start:data.index(b"\0", start)].decode(errors="replace"))
    return paths


def check_core(path: str) -> int:
    """One core's zip (--core)."""
    problems = []
    with zipfile.ZipFile(path) as archive:
        infos = [info for info in archive.infolist() if not info.is_dir()]
        names = [info.filename for info in infos]
        for info in infos:
            if (info.external_attr >> 16) & 0o170000 == 0o120000:
                problems.append(f"{info.filename}: a link")
            if info.filename.startswith("/") or ".." in info.filename.split("/"):
                problems.append(f"{info.filename}: a path outside the core's folder")
        try:
            core = json.loads(archive.read("core.json"))
        except (KeyError, ValueError) as error:
            core = {}
            problems.append(f"no valid core.json: {error}")
        core_id = core.get("id", "")
        for field in ("id", "key", "app", "system", "api_version", "revision", "source_commit"):
            if not core.get(field):
                problems.append(f"core.json has no {field}")
        if core.get("format") != 1:
            problems.append("core.json is not of format 1")
        if core.get("source") == "local":
            problems.append("core.json says it was installed from a file")
        if core_id == "eden" or any("eden" in n.lower() for n in names):
            problems.append("Eden's core or files: never published")
        elif core_id and core_id not in PUBLIC_CORES:
            problems.append(f"{core_id}: not a published core (PUBLIC_CORES in release-check.py)")
        binaries = [n for n in names if re.fullmatch(rf"(?:lib)?reader_core_{re.escape(core_id)}\.(?:dll|so)", n)]
        if core_id and not binaries:
            problems.append(f"no reader_core_{core_id} file at the top of the zip")
        for needed in ("COPYING.txt", "SOURCE.txt", f"licenses/third-party/{core_id}.txt"):
            if needed not in names:
                problems.append(f"no {needed}")
        # Android's core file is libreader_core_<id>.so; Linux's, without "lib", needs no driver hooks.
        if core_id in DRIVER_CORES and f"libreader_core_{core_id}.so" in names:
            problems += [f"no {hook}: GPU drivers would not open" for hook in DRIVER_HOOKS if hook not in names]
        for name in names:
            data = archive.read(name)
            if data.startswith(b"\x7fELF"):
                for run_path in elf_run_paths(data):
                    if BUILD_PATH.search(run_path.encode()):
                        problems.append(f"{name}: RUNPATH names the build machine's folder: {run_path}")
    # The checks of a package: driver hooks, scripts, character tables, save sync, addresses.
    with zipfile.ZipFile(path) as archive:
        infos = [info for info in archive.infolist() if not info.is_dir()]
        problems_of_package = []
        personal = markers()
        for info in infos:
            base = info.filename.rsplit("/", 1)[-1]
            if base in DRIVER_HOOKS and core_id not in DRIVER_CORES:
                problems_of_package.append(f"{info.filename}: the driver hooks of another core")
            if base.lower().endswith((".lua", ".charset")):
                problems_of_package.append(f"{info.filename}: a game script or character table")
            if base.lower().endswith((".dll", ".so")) or re.search(r"\.so(\.\d+)+$", base):
                found, _ = check_binary(info.filename, archive.read(info), personal)
                problems_of_package += found
            else:
                problems_of_package += check_text(info.filename, archive.read(info), personal)
        problems += problems_of_package
    for problem in dict.fromkeys(problems):
        print(problem)
    print(f"release-check: core {path}: {len(dict.fromkeys(problems))} problem(s)", file=sys.stderr)
    return 1 if problems else 0


def main(argv) -> int:
    global EDEN
    if len(argv) == 2 and argv[0] == "--core":
        return check_core(argv[1])
    no_cores = argv[:1] == ["--no-cores"]
    if no_cores:
        argv = argv[1:]
    elif argv[:1] == ["--eden"]:
        EDEN, argv = True, argv[1:]
    if len(argv) == 2 and argv[0] == "--folder":
        root = pathlib.Path(argv[1])
        files = sorted(p for p in root.rglob("*") if p.is_file())
        return check(((p.relative_to(root).as_posix(), p.read_bytes) for p in files), no_cores)
    if len(argv) == 1 and argv[0].endswith((".tar.gz", ".tgz")):
        # Read as a stream, each file as it comes (check reads a member before asking for the next).
        with tarfile.open(argv[0], "r|gz") as archive:
            return check(((info.name, lambda info=info: archive.extractfile(info).read()) for info in archive if info.isfile()), no_cores)
    if len(argv) == 1:
        with zipfile.ZipFile(argv[0]) as archive:
            infos = [info for info in archive.infolist() if not info.is_dir()]
            return check(((info.filename, lambda info=info: archive.read(info)) for info in infos), no_cores)
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
