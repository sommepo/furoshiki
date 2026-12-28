#!/usr/bin/env python3
"""Tests reader/engine/original_parts.c on made-up records.

    python3 reader/tests/test_original_parts.py            the tests
    python3 reader/tests/test_original_parts.py FILE...     translate private samples too: each file
                                                            is one array of a save, as int32 values

It needs a C compiler and zlib: those of the core's build (~/.local/share/xsystem4-reader/host, or
XSYSTEM4_HOST_PREFIX) or the system's (CC).
"""
import collections
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

HERE = pathlib.Path(__file__).resolve().parent
PREFIX = pathlib.Path(os.environ.get("XSYSTEM4_HOST_PREFIX", pathlib.Path.home() / ".local/share/xsystem4-reader/host"))
WINDOW = 1000000001


def build(folder):
    """The driver, with the compiler's checks for reads outside memory."""
    cc = PREFIX / "bin/x86_64-conda-linux-gnu-gcc"
    command = [str(cc)] if cc.exists() and "CC" not in os.environ else [os.environ.get("CC", "cc")]
    if cc.exists():
        command += [f"-I{PREFIX}/include", f"-L{PREFIX}/lib", f"-Wl,-rpath,{PREFIX}/lib"]
    out = str(pathlib.Path(folder) / "driver")
    command += ["-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                str(HERE / "original_parts_driver.c"), str(HERE / "../engine/original_parts.c"), "-lz", "-o", out]
    subprocess.run(command, check=True)
    return out


def translate(driver, arrays):
    data = b"".join(struct.pack("<i", len(a) // 4) + a for a in arrays)
    done = subprocess.run([driver], input=data, stdout=subprocess.PIPE, check=True).stdout
    results, at = [], 0
    while at < len(done):
        n, = struct.unpack_from("<i", done, at)
        at += 4
        if n < 0:
            length, = struct.unpack_from("<i", done, at)
            results.append(done[at + 4:at + 4 + length].decode())
            at += 4 + length
        else:
            results.append(list(struct.unpack_from(f"<{n}i", done, at)))
            at += 4 * n
    assert len(results) == len(arrays)
    return results


def pack(record, extra=b""):
    data = struct.pack("<i", len(record)) + zlib.compress(record) + extra
    return data + b"\0" * (-len(data) % 4)


# The Windows program's form.
def i(*values): return struct.pack(f"<{len(values)}i", *values)
def f(*values): return struct.pack(f"<{len(values)}f", *values)
def o(*values): return bytes(values)
def s(text): return text.encode("cp932") + b"\0"
def cg(name="", area=(0, 0, 0, 0), unknown=0): return i(1) + s(name) + i(unknown, *area)
def drawn(*steps, area=(0, 0, 0, 0)): return i(8, len(steps)) + b"".join(steps) + i(*area)


def part(no, parent=0, link=0, clipper=0, x=0, y=0, z=1, show=1, alpha=255, add=(0, 0, 0), mul=(255, 255, 255),
         filter=0, origin=1, flags=(0, 0, 0), lists=0, shake=(0, 0), pair=(0, 0), sounds=(0, 0), mag=(1.0, 1.0),
         rotation=(0.0, 0.0, 0.0), window=0, pixels=0, count=4, pair2=(0, 0), states=None, kind=11, model=1,
         delegate=-1):
    states = states or [cg(), cg(), cg(), cg()]
    return (i(1, no) + o(model) + i(delegate, kind, parent, link, clipper, x, y, z) + o(show) + i(alpha, *add, *mul)
            + i(filter, origin) + o(*flags) + i(*[lists] * 16) + i(*shake, *pair, *sounds) + f(*mag, *rotation)
            + o(window, pixels) + i(count) + i(*[0] * 6) + i(*pair2) + i(len(states)) + b"".join(states))


def record(*parts, version=1, head=(0, 0), events=(0, 0, 0), value=0, taken=(1, 1, 0), controllers=1,
           settings=(0, 0), pair=(0, 0), messages=0, end=b""):
    return (i(version, *head, *events, value, len(taken), *taken, controllers, 1000001001) + o(*settings)
            + i(*pair, len(parts)) + b"".join(parts) + i(messages) + end)


# This engine's form (version 10), read as src/parts/save.c does.
Part = collections.namedtuple("Part", "no states local parent clickable sounds origin linked filter window controller pass_cursor drag want_save")


class Xpe:
    def __init__(self, data):
        self.data, self.at = data, 0
        assert self.ints(5) == [ord("X"), ord("P"), ord("E"), 0, 10]
        assert self.int() == 0  # numeral fonts
        self.controllers = self.ints(2)
        self.parts = [self.part() for _ in range(self.int())]
        assert self.at == len(data), "not read to the end"

    def int(self):
        self.at += 1
        return self.data[self.at - 1]

    def ints(self, n): return [self.int() for _ in range(n)]
    def float(self): return struct.unpack("<f", struct.pack("<i", self.int()))[0]

    def string(self):
        out = bytearray()
        while c := self.int():
            out += bytes([c & 0xff]) + (bytes([c >> 8 & 0xff]) if c & 0xe0 in (0x80, 0xe0) else b"")
        return out.decode("cp932")

    def step(self):
        kind = self.int()
        if kind in (0, 1): return kind, self.ints(2)
        if kind == 2: return kind, self.string()
        if kind in (3, 4, 5, 6, 12): return kind, self.ints(8)
        assert kind in (9, 10), kind
        text, place = self.string(), self.ints(3)
        style = [self.int()] + [self.float(), self.float(), self.int()] + [self.float() for _ in range(4)]
        return kind, (text, place, style, self.ints(4), self.ints(4), [self.float() for _ in range(3)])

    def state(self):
        kind, size, area = self.int(), self.ints(8), self.ints(4)
        if kind == 0: return kind, area, None
        if kind == 1: return kind, area, (self.int(), self.string())
        assert kind == 7, kind
        return kind, area, [self.step() for _ in range(self.int())]

    def params(self):
        return (self.ints(5), [self.float() for _ in range(5)], self.ints(4), self.ints(4), self.int())

    def part(self):
        no, state = self.int(), self.int()
        assert state == 0
        states = [self.state() for _ in range(3)]
        local, whole = self.params(), self.params()
        parent, delegate, deform, clickable = self.ints(4)
        sounds, origin, linked, filter_, window = self.ints(2), self.int(), self.ints(2), self.int(), self.int()
        controller, pass_cursor, locked = self.ints(3)
        margins, drag, names = self.ints(4), self.int(), [self.string() for _ in range(3)]
        want_save, motions, checkbox, kind = self.ints(4)
        assert (delegate, deform, locked, margins, names, motions, checkbox, kind) == (-1, 0, 0, [0] * 4, [""] * 3, 0, 0, 10)
        return Part(no, states, local, parent, clickable, sounds, origin, linked, filter_, window, controller, pass_cursor, drag, want_save)


STEPS = [i(0, 188, 22), i(1, 5, 6), i(2) + s("システム／ボタン"), i(3, 1, 2, 3, 4, 5, 6, 7), i(4, 1, 2, 3, 4, 5, 6, 7, 8),
         i(5, 1, 2, 3, 4, 9), i(6, 1, 2, 3, 4, 5, 6, 7, 8), i(10, 1, 2, 3, 4, 5, 6, 7),
         i(7, 1, 2) + s("上") + i(256, 20, 10, 20, 30) + f(0.5) + i(40, 50, 60) + f(1.5) + i(-1, 3),
         i(8, 1, 2) + s("ｱa") + i(256, 20, 10, 20, 30) + f(0.5) + i(40, 50, 60) + f(1.5) + i(-1, 3)]
SAMPLE = [part(1000, z=5, mag=(1.4, 1.0), rotation=(0.0, 0.0, 30.0), alpha=128, add=(1, 2, 3), mul=(4, 5, 6)),
          part(1002, parent=1000, link=1003, clipper=1000, x=-7, y=9, show=0, filter=1, origin=5, flags=(1, 1, 1), sounds=(3, 4),
               states=[cg(), cg("ボタン", (0, 1, 2, 3)), drawn(*STEPS, area=(0, 0, 840, 40)), cg()]),
          part(1003),
          part(WINDOW, x=-40, y=592, z=500, window=1, states=[cg(), cg("システム／メッセージウィンドウ"), cg(), cg()])]


class OriginalParts(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.folder = tempfile.TemporaryDirectory()
        cls.driver = build(cls.folder.name)

    @classmethod
    def tearDownClass(cls): cls.folder.cleanup()

    def one(self, array): return translate(self.driver, [array])[0]

    def test_every_field(self):
        out = Xpe(self.one(pack(record(*SAMPLE))))
        self.assertEqual(out.controllers, [0, 1])
        first, second, third, window = out.parts
        self.assertEqual([p.no for p in out.parts], [1000, 1002, 1003, WINDOW])
        self.assertEqual(first.local[0], [5, 0, 0, 1, 128])
        self.assertEqual([round(v, 3) for v in first.local[1]], [1.4, 1.0, 0.0, 0.0, 30.0])
        self.assertEqual(first.local[2:], ([1, 2, 3, 0], [4, 5, 6, 255], 0))
        self.assertEqual((first.parent, first.linked, first.sounds, first.window), (-1, [-1, -1], [-1, -1], 0))
        self.assertEqual([x[0] for x in first.states], [0, 0, 0])
        self.assertEqual((second.parent, second.linked, second.local[0], second.local[4]), (1000, [1003, -1], [1, -7, 9, 0, 255], 1000))
        self.assertEqual((second.clickable, second.pass_cursor, second.drag, second.filter, second.origin, second.sounds), (1, 1, 1, 1, 5, [3, 4]))
        self.assertEqual(second.states[0], (1, [0, 1, 2, 3], (0, "ボタン")))
        self.assertEqual(second.states[1][:2], (7, [0, 0, 840, 40]))
        style = [256, 20.0, 0.5, 0, 1.5, 1.5, 1.5, 1.5], [10, 20, 30, 255], [40, 50, 60, 255], [1.0, 1.0, -1.0]
        self.assertEqual(second.states[1][2], [
            (0, [188, 22]), (1, [5, 6]), (2, "システム／ボタン"), (3, [1, 2, 3, 4, 5, 6, 7, 255]), (4, [1, 2, 3, 4, 5, 6, 7, 8]),
            (5, [1, 2, 3, 4, 0, 0, 0, 9]), (12, [1, 2, 3, 4, 5, 6, 7, 8]), (6, [1, 2, 3, 4, 5, 6, 7, 255]),
            (9, ("上", [1, 2, 3], *style)), (10, ("ｱa", [1, 2, 3], *style))])
        self.assertEqual(third.linked, [-1, 1002])
        self.assertEqual((window.window, window.local[0], window.states[0][2]), (1, [500, -40, 592, 1, 255], (0, "システム／メッセージウィンドウ")))
        self.assertTrue(all(p.want_save == 1 and p.controller == 0 for p in out.parts))

    def test_no_parts(self): self.assertEqual(Xpe(self.one(pack(record()))).parts, [])

    def test_a_record_cut_anywhere_is_refused(self):
        whole = record(*SAMPLE)
        for n, result in enumerate(translate(self.driver, [pack(whole[:n]) for n in range(1, len(whole))]), 1):
            self.assertIsInstance(result, str, n)

    def test_a_changed_byte_never_loses_the_window_or_breaks_the_form(self):
        whole = record(*SAMPLE)
        changed = [whole[:n] + bytes([whole[n] ^ bit]) + whole[n + 1:] for n in range(len(whole)) for bit in (1, 0x80, 0xff)]
        for result in translate(self.driver, [pack(c) for c in changed]):
            if not isinstance(result, str):
                parts = Xpe([v if v < 1 << 31 else v - (1 << 32) for v in result]).parts if self.decodes(result) else None
                self.assertTrue(parts is None or len(parts) == len(SAMPLE))

    @staticmethod
    def decodes(result):
        try: Xpe(result)
        except UnicodeDecodeError: return False  # a changed letter that Python's CP932 does not have
        return True

    def test_packed_data(self):
        whole = record(*SAMPLE)
        good = pack(whole)
        cases = [good[:n] for n in range(0, len(good), 4)]  # cut
        cases += [i(len(whole) + 1) + good[4:], i(len(whole) - 1) + good[4:], i(0) + good[4:], i(-1) + good[4:],
                  i(0x7fffffff) + good[4:], good + i(0), good + i(5), pack(whole, b"\1\2\3\4"), good[:4] + b"\0" * (len(good) - 4),
                  good[:40] + b"\xff\xff\xff\xff" + good[44:], i(ord("X"), ord("P"), ord("E"), 0, 10, 0, 0, 1, 0)]
        for n, result in enumerate(translate(self.driver, cases)): self.assertIsInstance(result, str, n)

    def test_what_is_not_understood_is_refused(self):
        p = SAMPLE[0]
        bad = {
            "version": record(p, version=2), "head": record(p, head=(0, 1)), "event": record(p, events=(0, 1, 0)), "value": record(p, value=1),
            "taken": record(p, taken=(2,)), "no controller": record(p, controllers=0), "controllers": record(p, controllers=2),
            "controller's setting": record(p, settings=(0, 1)), "controller's pair": record(p, pair=(1, 0)), "message": record(p, messages=1),
            "after the end": record(p, end=b"\0"), "twice": record(p, p),
        }
        for name, change in {
                "number": dict(no=0), "parent": dict(parent=77), "itself": dict(parent=5), "link": dict(link=77), "clipper": dict(clipper=77),
                "show": dict(show=2), "alpha": dict(alpha=256), "add": dict(add=(0, -1, 0)), "mul": dict(mul=(0, 0, 300)), "filter": dict(filter=9),
                "origin": dict(origin=0), "motion": dict(lists=1), "shake": dict(shake=(1, 0)), "pair": dict(pair=(0, 1)), "sound": dict(sounds=(-1, 0)),
                "size": dict(mag=(float("nan"), 1.0)), "pixels": dict(pixels=1), "count": dict(count=3), "pair 2": dict(pair2=(1, 0)), "button": dict(kind=0),
                "model": dict(model=0), "delegate": dict(delegate=0), "three states": dict(states=[cg()] * 3), "state 0": dict(states=[cg("x"), cg(), cg(), cg()]),
                "state 0 drawn": dict(states=[drawn(), cg(), cg(), cg()]), "picture's value": dict(states=[cg(), cg("x", unknown=1), cg(), cg()]),
                "area": dict(states=[cg(), cg("x", (-1, 0, 1, 1)), cg(), cg()])}.items():
            bad[name] = record(part(**{"no": 5, **change}))
        for kind in (0, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12): bad[f"state kind {kind}"] = record(part(5, states=[cg(), i(kind) + i(*[0] * 40), cg(), cg()]))
        for kind in (-1, 9, 11, 12, 13, 14, 15, 16, 17): bad[f"step {kind}"] = record(part(5, states=[cg(), drawn(i(kind, *[1] * 20)), cg(), cg()]))
        results = translate(self.driver, [pack(b) for b in bad.values()])
        for name, result in zip(bad, results): self.assertIsInstance(result, str, name)


if __name__ == "__main__":
    files = [a for a in sys.argv[1:] if not a.startswith("-")]
    if files:
        with tempfile.TemporaryDirectory() as folder:
            results = translate(build(folder), [pathlib.Path(a).read_bytes() for a in files])
        reasons = collections.Counter(r if isinstance(r, str) else "translated" for r in results)
        parts = [Xpe(r).parts for r in results if not isinstance(r, str)]
        print(dict(reasons), "parts:", sum(map(len, parts)), "without a message window:", sum(all(p.no != WINDOW for p in x) for x in parts))
        sys.exit(set(reasons) != {"translated"})
    unittest.main()
