#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""Makes shared/reader/lookup/words.bin, the word list and grammar costs of the tokenizer.

  tools/word-model.py DICDIR shared/reader/lookup/words.bin

DICDIR is a UniDic compiled for MeCab: `dicdir` of the PyPI package unidic-lite 1.0.8 (UniDic 2.1.2).
Needs numpy. The format is described in shared/reader/lookup/tokenizer.cpp. What is left out of UniDic:
accents, pronunciations and the grammar details that dividing a line does not need. The table of
connection costs (5,981 by 5,981) is replaced by two factors of a low rank.
"""
import argparse, os, pathlib, struct
os.environ["OPENBLAS_NUM_THREADS"] = "1"  # the same file from every computer's number of cores
import numpy as np

TOKEN = np.dtype([("left", "<u2"), ("right", "<u2"), ("pos", "<u2"), ("cost", "<i2"), ("feature", "<u4"), ("compound", "<u4")])


def kana(text):
    """Katakana as hiragana."""
    return "".join(chr(ord(c) - 0x60) if "ァ" <= c <= "ヶ" else c for c in text)


def read_dic(path):
    """[(surface, tokens)] and the features of a compiled dictionary."""
    data = path.read_bytes()
    head = struct.unpack("<10I", data[:40])
    double, tokens, features = head[6], head[7], head[8]
    trie = np.frombuffer(data, np.dtype([("base", "<i4"), ("check", "<u4")]), double // 8, 72)
    rows = np.frombuffer(data, TOKEN, tokens // TOKEN.itemsize, 72 + double)
    text = data[72 + double + tokens:72 + double + tokens + features]
    base, check, size, found = trie["base"].astype(np.int64), trie["check"].astype(np.int64), len(trie), []
    todo = [(int(base[0]), b"")]
    while todo:
        at, surface = todo.pop()
        if at < size and check[at] == at and base[at] < 0:
            value = -int(base[at]) - 1
            found.append((surface.decode(), rows[value >> 8:(value >> 8) + (value & 255)]))
        places = np.arange(at + 1, min(at + 257, size))
        for place in places[check[places] == at]:
            todo.append((int(base[place]), surface + bytes([int(place) - at - 1])))
    return found, text


def word_of(surface, feature):
    """(dictionary form, its spelling with kanji, its reading) of one entry; empty where it adds nothing."""
    f = feature.split(",")
    f += ["*"] * (29 - len(f))
    get = lambda i: "" if f[i] == "*" else f[i]
    base, lemma, reading = get(10) or surface, get(7).split("-")[0], kana(get(18) or get(6))
    has_kana_only = all("\u3041" <= c <= "\u30ff" for c in surface)
    return ("" if base == surface else base, lemma if has_kana_only and lemma != base else "",
            "" if has_kana_only or f[0] in ("補助記号", "記号", "空白") else reading)


def factors(costs, rank):
    """`costs` as a product of two narrow tables of 16-bit numbers, a factor and a constant."""
    mean = float(costs.mean())
    left = costs.astype(np.float64) - mean
    random = np.random.default_rng(1)
    q = np.linalg.qr(left @ random.standard_normal((left.shape[1], rank + 24)))[0]
    for _ in range(5):
        q = np.linalg.qr(left @ (left.T @ q))[0]
    u, s, v = np.linalg.svd(q.T @ left, full_matrices=False)
    a, b = (q @ u)[:, :rank] * np.sqrt(s[:rank]), v[:rank].T * np.sqrt(s[:rank])
    # The signs are fixed, so that the same input gives the same file.
    sign = np.sign(a[np.abs(a).argmax(axis=0), np.arange(rank)])
    a, b = a * sign, b * sign
    most = 4000  # the sum of `rank` products stays within 32 bits
    sa, sb = np.abs(a).max() / most, np.abs(b).max() / most
    return np.rint(a / sa).astype("<i2"), np.rint(b / sb).astype("<i2"), sa * sb, mean


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("dicdir", type=pathlib.Path)
    parser.add_argument("out", type=pathlib.Path)
    parser.add_argument("--rank", type=int, default=128)
    options = parser.parse_args()

    matrix = (options.dicdir / "matrix.bin").read_bytes()
    lefts, rights = struct.unpack("<HH", matrix[:4])
    # By the right word's left number, then the left word's right number.
    costs = np.frombuffer(matrix, "<i2", offset=4).reshape(rights, lefts)
    after, before, scale, mean = factors(costs, options.rank)

    strings, pool, words, rows = {"": 0}, [0], {}, []
    def string(text):
        if text not in strings:
            strings[text] = len(pool)
            units = np.frombuffer(text.encode("utf-16-le"), "<u2").tolist()
            pool.append(len(units))
            pool.extend(units)
        return strings[text]
    def word(surface, text, at):
        parts = word_of(surface, text[at:text.index(b"\0", at)].decode())
        return words.setdefault(tuple(map(string, parts)), len(words))

    entries, text = read_dic(options.dicdir / "sys.dic")
    entries = sorted(((s.encode("utf-16-be"), s, t) for s, t in entries), key=lambda e: e[0])
    units, lengths, counts = [], [], []
    for _, surface, tokens in entries:
        best = {}
        for t in tokens:
            w = word(surface, text, int(t["feature"]))
            key = (int(t["left"]), int(t["right"]))
            if key not in best or int(t["cost"]) < best[key][0]:
                best[key] = (int(t["cost"]), w)
        line = np.frombuffer(surface.encode("utf-16-le"), "<u2").tolist()
        units.extend(line)
        lengths.append(len(line))
        counts.append(len(best))
        rows.extend((l, r, c, w) for (l, r), (c, w) in best.items())

    # Characters' classes, as ranges, and the words made of characters that no entry has.
    data = (options.dicdir / "char.bin").read_bytes()
    kinds = struct.unpack("<I", data[:4])[0]
    names = [data[4 + 32 * i:36 + 32 * i].split(b"\0")[0].decode() for i in range(kinds)]
    table = np.frombuffer(data, "<u4", 65535, 4 + 32 * kinds)
    starts = [0] + (np.nonzero(np.diff(table.astype(np.int64)))[0] + 1).tolist()
    ranges = [(i, int(table[i])) for i in starts]
    unknown, _ = read_dic(options.dicdir / "unk.dic")
    unknown = {name: tokens for name, tokens in unknown}
    unknown_rows = []
    for index, name in enumerate(names):
        for t in unknown[name]:
            unknown_rows.append((index, int(t["left"]), int(t["right"]), int(t["cost"])))

    BLOCK = 64
    lengths, counts = np.array(lengths, "u1"), np.array(counts, "u1")
    blocks = np.stack([np.concatenate([[0], np.cumsum(x.astype(np.int64))])[:-1][::BLOCK] for x in (lengths, counts)], 1).astype("<u4")
    column = lambda i, kind: np.array([r[i] for r in rows], kind)
    listed = list(words)
    sections = [
        after, before,
        np.array(units, "<u2"), lengths, counts, blocks,
        column(0, "<u2"), column(1, "<u2"), column(2, "<i2"), column(3, "<u4"),
        np.array(listed, "<u4"), np.array(pool, "<u2"),
        np.array(ranges, "<u4"), np.array(unknown_rows, "<i4"),
    ]
    head = struct.pack("<8sIIIIIIIIIdd", b"FWORDS1\0", options.rank, rights, lefts, len(lengths), len(rows), len(listed), len(pool),
                       len(ranges), len(unknown_rows), scale, mean)
    body, offsets, at = [], [], len(head) + 8 * len(sections)
    at += -at % 8
    start = at
    for section in sections:
        raw = section.tobytes()
        offsets.append((at, len(raw)))
        raw += b"\0" * (-len(raw) % 8)
        body.append(raw)
        at += len(raw)
    head += b"".join(struct.pack("<II", *o) for o in offsets)
    head += b"\0" * (start - len(head))
    options.out.write_bytes(head + b"".join(body))
    print(f"{len(lengths)} spellings, {len(rows)} entries, {len(listed)} words, {at / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
