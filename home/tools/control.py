#!/usr/bin/env python3
# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-3.0+
"""Send commands to Furoshiki started with home/tools/desktop.sh and print its replies.

    control.py [--socket PATH] status "click 400 520" "grab /absolute/path/a.png"
    control.py [--socket PATH] < commands.txt

One command per argument (or per line of standard input). The socket defaults to
$READER_DESKTOP_CONTROL, then to sock in $READER_DESKTOP_HOME, then to home/private/desktop/sock.
Exit status is 1 when any command answered ERR. Give absolute paths: the program's working folder is
the test home. The commands are in shared/reader/qt/reader_control.cpp and home/src/reader_host.cpp.
"""
import os
import socket
import sys
from pathlib import Path


def send(path: str, commands: list[str]) -> str:
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
        s.connect(path)
        s.sendall(("\n".join(commands) + "\n").encode())
        chunks = []
        answered = 0
        # One line comes back per command.
        while answered < len(commands):
            data = s.recv(1 << 20)
            if not data:
                break
            chunks.append(data)
            answered += data.count(b"\n")
    return b"".join(chunks).decode("utf-8", "replace")


def main() -> int:
    args = sys.argv[1:]
    home = os.environ.get("READER_DESKTOP_HOME") or Path(__file__).resolve().parent.parent / "private/desktop"
    path = os.environ.get("READER_DESKTOP_CONTROL") or str(Path(home) / "sock")
    if args[:1] == ["--socket"]:
        path = args[1]
        args = args[2:]
    commands = args if args else [line.rstrip("\n") for line in sys.stdin if line.strip()]
    reply = send(path, commands)
    sys.stdout.write(reply)
    return 1 if any(line.startswith("ERR") for line in reply.splitlines()) else 0


if __name__ == "__main__":
    sys.exit(main())
