#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""The System 4 core's library can be loaded again as a copy, with an engine that starts
(second_game_driver.cpp). Needs the Linux core:

    python3 reader/tests/test_second_game.py [CORE.so]
"""
import os
import pathlib
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
core = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build-core/out/reader_core_xsystem4.so").resolve()
if not core.exists():
    sys.exit(f"no core at {core}: run tools/reader/build-core.sh")
with tempfile.TemporaryDirectory(dir=ROOT / "build-core" if (ROOT / "build-core").is_dir() else None) as folder:
    driver = pathlib.Path(folder) / "driver"
    libretro = HERE.parent / "libretro"
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++20", "-Wall", "-I", libretro, "-I", libretro / "deps/include",
                    HERE / "second_game_driver.cpp", "-o", driver, "-ldl"], check=True)
    sys.exit(subprocess.run([driver, core, folder], timeout=60).returncode)
