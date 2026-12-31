#!/usr/bin/env python3
"""The licence texts of the Rust libraries linked into a Rust core (Lucifen, Siglus), for its zip:

    tools/reader/crate-licences.py linux|windows|android DIR [lucifen | siglus]

Writes DIR/LIBRARIES-RUST.txt (each library with its version, its licence and where its source is)
and DIR/libraries/rust/<library>/ (its licence files). The list is Cargo's own for the platform,
from the lock file the core is built with. Stops when a library says no licence, or one that the
GPL version 3 does not go with. Uses the Rust of build-core.sh and downloads nothing.
"""
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

REPOSITORY = pathlib.Path(__file__).resolve().parents[3]
TRIPLES = {"linux": "x86_64-unknown-linux-gnu", "windows": "x86_64-pc-windows-gnu", "android": "aarch64-linux-android"}
# Every one of these goes with the GPL version 3, under which the core is distributed.
KNOWN = {"MIT", "Apache-2.0", "MPL-2.0", "Unicode-3.0", "Zlib", "BSD-3-Clause", "BSD-2-Clause", "ISC", "Unlicense",
         "CC0-1.0", "MIT-0", "BSL-1.0", "0BSD", "GPL-2.0-only", "LLVM-exception", "CDLA-Permissive-2.0"}
LICENCE = re.compile(r"^(licen[cs]e|copying|copyright|notice|unlicense|patents)", re.I)


def main() -> int:
    core = sys.argv[3] if len(sys.argv) == 4 else "lucifen"
    if len(sys.argv) not in (3, 4) or sys.argv[1] not in TRIPLES or core not in ("lucifen", "siglus"):
        print(__doc__, file=sys.stderr)
        return 2
    root = REPOSITORY / core
    triple, out = TRIPLES[sys.argv[1]], pathlib.Path(sys.argv[2])
    tools = pathlib.Path(os.environ.get("LUCIFEN_TOOLS", pathlib.Path.home() / ".local/share/lucifen-reader"))
    env = dict(os.environ, RUSTUP_HOME=str(tools / "rustup"), CARGO_HOME=str(tools / "cargo"))
    env["PATH"] = f"{tools}/rustup/toolchains/1.99.0-x86_64-unknown-linux-gnu/bin:{env['PATH']}"

    def cargo(*words):
        return subprocess.run(["cargo", *words, "--offline", "--locked"], cwd=root, env=env, check=True,
                              capture_output=True, text=True).stdout

    tree = cargo("tree", "-p", f"reader-{core}", "--target", triple, "-e", "normal", "--prefix", "none", "-f", "{p}")
    linked = {tuple(line.split()[:2]) for line in tree.splitlines() if line.strip()}
    packages = json.loads(cargo("metadata", "--format-version", "1", "--filter-platform", triple))["packages"]
    rows, without = [], []
    for package in sorted(packages, key=lambda p: (p["name"], p["version"])):
        if (package["name"], "v" + package["version"]) not in linked:
            continue
        folder = pathlib.Path(package["manifest_path"]).parent
        if root in folder.parents:
            continue  # this folder's own, under the core's licence
        licence = package.get("license") or ""
        words = set(re.findall(r"[A-Za-z0-9.-]+", licence)) - {"OR", "AND", "WITH"}
        if not words or words - KNOWN:
            print(f"crate-licences: {package['name']} {package['version']}: licence {licence!r} is not known here", file=sys.stderr)
            return 1
        name = f"{package['name']}-{package['version']}"
        files = [f for f in sorted(folder.iterdir()) if f.is_file() and LICENCE.match(f.name)]
        # A library of a repository with several keeps its licence at the repository's top.
        for parent in list(folder.parents)[:4]:
            if files or not (package.get("source") or "").startswith("git+"):
                break
            files = [f for f in sorted(parent.iterdir()) if f.is_file() and LICENCE.match(f.name)]
        for file in files:
            target = out / "libraries/rust" / name / file.name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(file, target)
        if not files:
            without.append(name)
        source = package.get("source") or ""
        where = source[4:] if source.startswith("git+") else f"https://crates.io/crates/{package['name']}/{package['version']}"
        rows.append(f"{name}: {licence} ({where})")
    out.mkdir(parents=True, exist_ok=True)
    text = ("The Rust libraries linked into this core, with their licences and where their source is. They are\n"
            "unchanged. Their licence texts are in libraries/rust/.\n\n" + "\n".join(rows) + "\n")
    if without:
        text += ("\nThese carry no licence file of their own. The licence each one names above is the standard text,\n"
                 "which other libraries here carry:\n" + "\n".join(without) + "\n")
    (out / "LIBRARIES-RUST.txt").write_text(text, encoding="utf-8")
    print(f"crate-licences: {len(rows)} libraries, {len(without)} without a file: {' '.join(without)}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
