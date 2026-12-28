#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""The index of cores Settings › Cores lists (docs/cores.md, "Index format"):

    tools/cores-index.py add INDEX --zip ZIP --platform PLATFORM --url URL [--notes TEXT]
                         [--kind console|"pc engine"] [--runs-on TEXT] [--saves-note TEXT]
                         [--unique-types a,b]
    tools/cores-index.py check INDEX
    tools/cores-index.py sign INDEX --key KEY [--out SIG]
    tools/cores-index.py verify INDEX [--sig SIG] --pubkey HEX

add: the release in ZIP (tools/core-zip.py) put into INDEX (made when there is none): the core's
entry from its core.json, the release by its revision, the platform's download with its size,
unpacked size and sha256. Of the older releases, each kept that is the newest of its interface
version for a platform, or the newest that an older Furoshiki runs (min_program).
check: INDEX read as the program reads it; exit status 1 on what it would skip or refuse.
"""
import argparse
import datetime
import hashlib
import json
import pathlib
import sys
import zipfile

PLATFORMS = ("windows-x64", "linux-x64", "android-arm64", "android-x64")


# The consoles whose cores play a PC game engine's games (play_settings.h's IsPcEngine).
PC_ENGINES = {"system4", "bgi", "lucifen", "kirikiri", "nscripter", "catsystem2", "siglus"}
# Cores of the dev line alone: Eden's (the Switch), the System 4 cores of Rance X and Dohna Dohna, KiriKiri's,
# CatSystem2's and siglus_rs's, Ymir's (the Saturn) and Neko Project II kai's (the PC-98).
NEVER_PUBLIC = {"eden", "xsystem4_rancex", "xsystem4_dohna", "kirikiri", "catsystem2", "siglus", "saturn", "pc98"}


# Where each console's game scripts are listed: the scripts repository, as the program reads it
# (ScriptListOf in src/core_session.cpp). A core built before the scripts moved there still names
# its emulator's old repository in its core.json, so the index never takes that address.
SCRIPT_LISTS = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/%s/index.json"
SCRIPT_FOLDERS = {"psp": "psp", "dc": "dreamcast", "ps2": "ps2", "ps1": "ps1", "3ds": "3ds", "nds": "nds",
                  "psvita": "vita", "system4": "system4", "bgi": "bgi", "lucifen": "lucifen",
                  "kirikiri": "kirikiri", "nscripter": "nscripter", "catsystem2": "catsystem2", "siglus": "siglus", "saturn": "saturn", "pc98": "pc98"}


def script_list(console: str, given: str) -> str:
    return SCRIPT_LISTS % SCRIPT_FOLDERS[console] if console in SCRIPT_FOLDERS else given


def load(path: pathlib.Path) -> dict:
    if path.is_file():
        return json.loads(path.read_text(encoding="utf-8"))
    return {"format": 1, "generated": "", "cores": []}


def version(text: str) -> tuple:
    return tuple(int(part) if part.isdigit() else 0 for part in text.split("-")[0].split("."))


def prune(releases: list) -> list:
    """Releases newest first, each kept that is the newest of an (interface, platform) for some
    Furoshiki: one that asks for an older Furoshiki than every newer one of them does is kept."""
    releases = sorted(releases, key=lambda r: r["revision"], reverse=True)
    oldest, kept = {}, []
    for release in releases:
        needs = version(release.get("min_program", ""))
        wanted = False
        for platform in release.get("platforms", {}):
            key = (release.get("api_version"), platform)
            if key not in oldest or needs < oldest[key]:
                oldest[key] = needs
                wanted = True
        if wanted:
            kept.append(release)
    return kept


def add(args) -> int:
    with zipfile.ZipFile(args.zip) as archive:
        core = json.loads(archive.read("core.json"))
        unpacked = sum(info.file_size for info in archive.infolist())
    data = args.zip.read_bytes()
    index = load(args.index)
    if index.get("format") != 1:
        print(f"cores-index: {args.index} is of format {index.get('format')}", file=sys.stderr)
        return 1
    entry = next((c for c in index["cores"] if c["id"] == core["id"]), None)
    if entry is None:
        entry = {"id": core["id"], "releases": []}
        index["cores"].append(entry)
    entry.update({
        "console": core["key"],
        "kind": args.kind or entry.get("kind") or ("pc engine" if core["key"] in PC_ENGINES else "console"),
        "name": core.get("name", ""),
        "system": core.get("system", ""),
        "short_name": core.get("short", ""),
        "file_types": core.get("types", []),
        "script_index_url": script_list(core["key"], core.get("script_index_url", "")),
        "licence": core.get("licence", ""),
        "source_url": core.get("source_url", ""),
    })
    if args.unique_types is not None:
        entry["unique_file_types"] = [t for t in args.unique_types.split(",") if t]
    entry.setdefault("unique_file_types", [])
    for field, value in (("runs_on", args.runs_on), ("saves_note", args.saves_note)):
        if value is not None:
            entry[field] = value
        entry.setdefault(field, "")
    release = next((r for r in entry["releases"] if r["revision"] == core["revision"]), None)
    if release is None:
        release = {"revision": core["revision"], "platforms": {}}
        entry["releases"].append(release)
    if release.get("source_commit") not in (None, core["source_commit"]):
        print(f"cores-index: r{core['revision']} of {core['id']} is listed from commit {release['source_commit']}, "
              f"this zip from {core['source_commit']}: a new revision for a new build", file=sys.stderr)
        return 1
    release.update({
        "upstream_version": core.get("upstream_version", ""),
        "api_version": core["api_version"],
        "min_program": core.get("min_program", ""),
        "source_commit": core["source_commit"],
        "source_tag": core.get("source_tag", f"cores-{core['id']}-r{core['revision']}"),
    })
    if args.notes is not None:
        release["notes"] = args.notes
    release.setdefault("notes", "")
    asset = {"url": args.url, "size": len(data), "unpacked_size": unpacked, "sha256": hashlib.sha256(data).hexdigest()}
    if args.max_glibc:
        asset["max_glibc"] = args.max_glibc
    release["platforms"][args.platform] = asset
    entry["releases"] = prune(entry["releases"])
    for other in index["cores"]:  # entries of cores added before the scripts repository
        other["script_index_url"] = script_list(other.get("console", ""), other.get("script_index_url", ""))
    index["cores"].sort(key=lambda c: (c.get("kind") == "pc engine", c["id"]))
    index["generated"] = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    args.index.parent.mkdir(parents=True, exist_ok=True)
    args.index.write_text(json.dumps(index, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    print(f"cores-index: {core['id']} r{core['revision']} {args.platform} in {args.index}")
    return 0


def check(args) -> int:
    index = load(args.index)
    problems = []
    if index.get("format") != 1:
        problems.append(f"format {index.get('format')}")
    ids = set()
    for core in index.get("cores", []):
        if not core.get("id") or not core.get("console"):
            problems.append(f"a core without its id or console: {core}")
            continue
        if core["id"] in ids:
            problems.append(f"{core['id']} twice")
        ids.add(core["id"])
        if core["id"] in NEVER_PUBLIC:
            problems.append(f"{core['id']}: never in the public index")
        listed = core.get("script_index_url", "")
        if listed != script_list(core["console"], listed):
            problems.append(f"{core['id']}: its scripts are listed at {listed}, not in the scripts repository")
        revisions = [r.get("revision", 0) for r in core.get("releases", [])]
        if revisions != sorted(revisions, reverse=True):
            problems.append(f"{core['id']}: releases not newest first")
        for release in core.get("releases", []):
            for platform, asset in release.get("platforms", {}).items():
                if platform not in PLATFORMS:
                    problems.append(f"{core['id']} r{release.get('revision')}: platform {platform}?")
                if len(asset.get("sha256", "")) != 64 or not asset.get("url"):
                    problems.append(f"{core['id']} r{release.get('revision')} {platform}: no url or sha256")
                if not asset.get("url", "").startswith("https://"):
                    problems.append(f"{core['id']} r{release.get('revision')} {platform}: not an https address")
    for problem in problems:
        print(problem)
    print(f"cores-index: {len(ids)} cores, {len(problems)} problem(s)", file=sys.stderr)
    return 1 if problems else 0


def sign(args) -> int:
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    seed = bytes.fromhex(args.key.read_text(encoding="utf-8").strip())
    if len(seed) != 32:
        print(f"cores-index: {args.key} must hold 64 hex chars (32-byte Ed25519 seed)", file=sys.stderr)
        return 1
    priv = Ed25519PrivateKey.from_private_bytes(seed)
    data = args.index.read_bytes()
    sig = priv.sign(data).hex()
    out = args.out or pathlib.Path(str(args.index) + ".sig")
    out.write_text(sig + "\n", encoding="utf-8")
    print(f"cores-index: signed {args.index} -> {out}")
    return 0


def verify(args) -> int:
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
    sig_path = args.sig or pathlib.Path(str(args.index) + ".sig")
    try:
        pub = Ed25519PublicKey.from_public_bytes(bytes.fromhex(args.pubkey.strip()))
        sig = bytes.fromhex(sig_path.read_text(encoding="utf-8").strip())
        pub.verify(sig, args.index.read_bytes())
    except Exception as exc:
        print(f"cores-index: signature verification failed: {exc}", file=sys.stderr)
        return 1
    print(f"cores-index: signature OK ({args.index})")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    one = sub.add_parser("add")
    one.add_argument("index", type=pathlib.Path)
    one.add_argument("--zip", type=pathlib.Path, required=True)
    one.add_argument("--platform", choices=PLATFORMS, required=True)
    one.add_argument("--url", required=True)
    one.add_argument("--notes")
    one.add_argument("--kind", choices=("console", "pc engine"))
    one.add_argument("--runs-on")
    one.add_argument("--saves-note")
    one.add_argument("--unique-types")
    one.add_argument("--max-glibc", default="")
    two = sub.add_parser("check")
    two.add_argument("index", type=pathlib.Path)
    three = sub.add_parser("sign")
    three.add_argument("index", type=pathlib.Path)
    three.add_argument("--key", type=pathlib.Path, required=True)
    three.add_argument("--out", type=pathlib.Path)
    four = sub.add_parser("verify")
    four.add_argument("index", type=pathlib.Path)
    four.add_argument("--sig", type=pathlib.Path)
    four.add_argument("--pubkey", required=True)
    args = parser.parse_args()
    if args.command == "add":
        return add(args)
    if args.command == "check":
        return check(args)
    if args.command == "sign":
        return sign(args)
    return verify(args)


if __name__ == "__main__":
    sys.exit(main())
