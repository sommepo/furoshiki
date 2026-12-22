#!/usr/bin/env python3
# SPDX-FileCopyrightText: PCSX2 Reader fork contributors
# SPDX-License-Identifier: GPL-3.0+
"""Writes reader/core/disc_sets.inc: for each later disc of a game on several discs, the first
disc's serial, from PCSX2's game index (bin/resources/GameIndex.yaml).

    tools/reader/disc-sets.py

The index marks a disc in its names: "[Disc 2 of 2]", "[ディスク2/2]", "(Disc 2)". A set's discs
have the same first four letters. A later disc goes to the first disc of the same name, the one
with the nearest serial (a lower one first) where a name was sold more than once; else to the serial as many
places before it as its disc number says, where that is a first disc. A disc with neither is
left out and printed. Run it again when the index changes.
"""
import re
import sys
import unicodedata
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[2]
DISC = re.compile(r"[\[(]?\s*(?:disc|ディスク)\s*(\d)(?!\d)\s*(?:(?:of|/)\s*\d+)?\s*[\])]?", re.IGNORECASE)
SERIAL = re.compile(r"^([A-Z]{4})-(\d{5})$")


def names_of(entry):
    """The disc's number and its names without the disc; the English name's number counts first."""
    number, names = None, set()
    for key in ("name", "name-en"):
        text = unicodedata.normalize("NFKC", str(entry.get(key) or ""))
        found = DISC.search(text)
        if found:
            number = int(found.group(1))
            names.add(re.sub(r"\W+", " ", DISC.sub(" ", text)).strip().lower())
    return number, names


def main():
    text = (ROOT / "bin/resources/GameIndex.yaml").read_text(encoding="utf-8")
    index = yaml.load(text, getattr(yaml, "CSafeLoader", yaml.SafeLoader))
    firsts, later = {}, []
    for serial, entry in index.items():
        found = SERIAL.match(serial)
        if not found:
            continue
        number, names = names_of(entry)
        if number == 1:
            firsts.setdefault(found.group(1), {})[int(found.group(2))] = names
        elif number:
            later.append((serial, found.group(1), int(found.group(2)), number, names))
    pairs, without = {}, []
    for serial, letters, digits, number, names in later:
        known = firsts.get(letters, {})
        same = [at for at, theirs in known.items() if names & theirs]
        if same:
            pairs[serial] = f"{letters}-{min(same, key=lambda at: (at > digits, abs(digits - at))):05}"
        elif digits - (number - 1) in known:
            pairs[serial] = f"{letters}-{digits - (number - 1):05}"
        else:
            without.append(f"{serial}  {index[serial].get('name-en') or index[serial].get('name')}")
    lines = [
        "// Written by tools/reader/disc-sets.py from bin/resources/GameIndex.yaml: do not edit.",
        "// A later disc's serial, then its game's first disc's (sorted for a binary search).",
    ]
    lines += [f'{{"{serial}", "{first}"}},' for serial, first in sorted(pairs.items())]
    out = ROOT / "reader/core/disc_sets.inc"
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"{out.relative_to(ROOT)}: {len(pairs)} later discs", file=sys.stderr)
    for line in without:
        print(f"no first disc: {line}", file=sys.stderr)
    if "--list" in sys.argv:
        for serial, first in sorted(pairs.items()):
            name = lambda key: index[key].get("name-en") or index[key].get("name")
            print(f"{serial} -> {first}\n    {name(serial)}\n    {name(first)}")


if __name__ == "__main__":
    main()
