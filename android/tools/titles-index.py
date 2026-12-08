#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""The title records as the page reads them (docs/titles.md), and their box pictures.

  titles-index.py OUT

writes OUT/front/titles.json, `{"<game ID>": {key, title, english, jiten, jiten_difficulty,
jiten_words, jiten_none, tracker_title, guide, summary, summary_ja, people, more, spine, cover}}`, one entry for every ID a record names: what the desktop's shelf
and stage know of a title (home/src/shelf_page.inc: RecordOf, CastOf, SpineOf). The people are a
title's first names (titles/names/<key>.json), the leads first, none that is a spoiler. The box
pictures are copied beside it (OUT/front/spines, OUT/front/covers) where a checkout has them
(titles/build, tools/titles.py spines and covers: not in Git), each the console's own, never
another console's.
"""
import importlib.util
import json
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PEOPLE = 8
RANK = {"main": 0, "primary": 1, "side": 2}


def titles_tool():
    spec = importlib.util.spec_from_file_location("titles_tool", ROOT / "tools" / "titles.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def people_of(key: str):
    file = ROOT / "titles" / "names" / f"{key}.json"
    if not file.is_file():
        return [], 0
    entries = json.loads(file.read_text(encoding="utf-8")).get("entries", [])
    cast = [e for e in entries if e.get("kind") == "person" and not e.get("spoiler")]
    cast.sort(key=lambda e: RANK.get(e.get("role"), 3))
    shown = [{"name": e.get("name", ""), "romaji": e.get("romaji", "")} for e in cast[:PEOPLE]]
    return shown, max(0, len(cast) - PEOPLE)


def summary_of(key: str, folder: str = "summaries") -> str:
    file = ROOT / "titles" / folder / f"{key}.json"
    if not file.is_file():
        return ""
    return json.loads(file.read_text(encoding="utf-8")).get("text", "")


def jiten_of(record: dict) -> dict:
    return {}


def credit_summaries(assets: Path) -> None:
    """The Japanese summaries' credit (Wikipedia's licence asks for it): each game's article, its
    authors and the licence, for the licences page (LicencesActivity)."""
    lines = []
    for file in sorted((ROOT / "titles" / "summaries-ja").glob("*.json")):
        found = json.loads(file.read_text(encoding="utf-8"))
        record = ROOT / "titles" / file.name
        title = json.loads(record.read_text(encoding="utf-8")).get("title", file.stem) if record.is_file() else file.stem
        if found.get("url"):
            lines.append(f"{title}\n{found['url']}")
    target = assets / "credits" / "japanese-summaries.txt"
    if not lines:
        target.unlink(missing_ok=True)
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text("Japanese game summaries\n\n"
                      "The Japanese summaries on the game pages are the opening of each game's article on the\n"
                      "Japanese Wikipedia, shortened, by Wikipedia's contributors. Licence: Creative Commons\n"
                      "Attribution-ShareAlike 4.0 International (CC BY-SA 4.0).\n"
                      "https://creativecommons.org/licenses/by-sa/4.0/\n\n" + "\n\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    out = Path(sys.argv[1]) / "front"
    credit_summaries(Path(sys.argv[1]))
    # A published checkout has no tools/titles.py and no box pictures (titles/build): the records alone.
    platform_of = titles_tool().spine_platform if (ROOT / "tools" / "titles.py").is_file() else (lambda _: "")
    index = {}
    for kind in ("spines", "covers"):
        shutil.rmtree(out / kind, ignore_errors=True)
    for file in sorted((ROOT / "titles").glob("*.json")):
        record = json.loads(file.read_text(encoding="utf-8"))
        key = file.stem
        people, more = people_of(key)
        for game_id in record.get("ids", []):
            entry = {
                "key": key,
                "title": record.get("title", ""),
                "english": record.get("english", ""),
                "jiten": record.get("jiten") or 0,
                # Its figures on Jiten for the shelf's badge (docs/titles.md, "jiten"), where a deck was
                # chosen and fetched; else whether it was looked for there and not found.
                **jiten_of(record),
                "tracker_title": record.get("tracker_title", ""),
                "guide": record.get("guide") or "",
                "summary_ja": summary_of(key, "summaries-ja"),
                "people": people,
                "more": more,
                # Its VNDB entry, where a box's art is looked for by it (ArtFinder.kt).
                "vndb": (record.get("vndb") or [""])[0] if isinstance(record.get("vndb"), list) else (record.get("vndb") or ""),
            }
            platform = platform_of(game_id)
            # Its game on GameTDB, of this ID's console (docs/titles.md, "gametdb"; Covers.kt).
            if platform and (record.get("gametdb") or {}).get(platform):
                entry["gametdb"] = record["gametdb"][platform]
            for kind in ("spines", "covers"):
                picture = ROOT / "titles" / "build" / kind / f"{key}.{platform}.jpg"
                if platform and picture.is_file():
                    (out / kind).mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(picture, out / kind / picture.name)
                    entry[kind[:-1]] = f"{kind}/{picture.name}"
            index[game_id] = entry
    out.mkdir(parents=True, exist_ok=True)
    (out / "titles.json").write_text(json.dumps(index, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
