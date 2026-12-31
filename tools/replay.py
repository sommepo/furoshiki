#!/usr/bin/env python3
"""Replays every recording of the game scripts and says which scripts changed their output.

    tools/replay.py [--show] [--choices] [--scripts DIR] [PATH...]

A recording (<ID>.<label>.rec, beside its script) holds what a script read from a game during
one session and the texts it produced (shared/reader/core/recording.h). The replay runs the
script again on what it read then, with no game and no emulator, and compares the texts.

With no PATH: every folder of scripts in this repository. A PATH is a recording or a folder.
--scripts DIR: scripts found there are used in place of the repository's (a changed copy to try).
--show prints each recording's texts as the script produces them now.
--choices prints each choice and whether the answer given to it is known (the backlog's Choices page).

The work is done by reader-replay, built with the desktop program
(home/tools/build-desktop.sh reader-replay). The exit status is 0 when every recording is
whole and gave the same output; one that was cut short is said to be PARTIAL.
"""
import importlib.util
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PC_FOLDERS = ["xsystem4-upstream/reader/profiles", "xsystem4/reader/profiles", "xsystem4-dohna/reader/profiles", "openbgi/reader/profiles",
              "lucifen/reader/profiles", "kirikiri/reader/profiles", "nscripter/reader/profiles", "catsystem2/reader/profiles", "siglus/reader/profiles",
              "ymir/reader/profiles", "np2kai/reader/profiles"]


def script_folders():
    if not (ROOT / "tools" / "scripts-repo.py").is_file():
        # The published tree has no list of its script folders: every emulator's.
        return sorted(folder for kind in ("reader", "assets/reader", "src/android/app/src/main/assets/reader")
                      for folder in ROOT.glob(f"*/{kind}/profiles") if folder.is_dir())
    spec = importlib.util.spec_from_file_location("scripts_repo", ROOT / "tools" / "scripts-repo.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    places = [place for places in module.folders(public_only=False).values() for place in places]
    # The PC cores' scripts are not in a published set yet (publish.json).
    places += [place for place in PC_FOLDERS if place not in places]
    return [ROOT / place for place in places if (ROOT / place).is_dir()]


def main():
    built = [ROOT / "home" / folder / "reader-replay" for folder in ("build-desktop", "build-desktop-public")]
    tool = next((path for path in built if path.is_file()), None)
    if tool is None:
        sys.exit("reader-replay is not built: home/tools/build-desktop.sh reader-replay")
    arguments = sys.argv[1:]
    show = [a for a in arguments if a in ("--show", "--choices")]
    paths, own = [], []
    rest = iter(a for a in arguments if a not in show)
    for argument in rest:
        if argument == "--scripts":
            folder = next(rest, None)
            if folder is None or not Path(folder).is_dir():
                sys.exit(f"--scripts needs a folder: {folder}")
            own += ["--instead", folder]
        else:
            paths.append(argument)
    folders = script_folders()
    command = [str(tool), *show, *own]
    if paths:
        # The scripts of the repository's folders are found for a recording given alone.
        for folder in folders:
            command += ["--scripts", str(folder)]
        command += paths
    else:
        with_recordings = [f for f in folders if any(f.glob("*.rec"))]
        if not with_recordings:
            sys.exit("no recording (*.rec) in the script folders")
        for folder in folders:
            if folder not in with_recordings:
                command += ["--scripts", str(folder)]
        command += [str(f) for f in with_recordings]
    sys.exit(subprocess.run(command).returncode)


if __name__ == "__main__":
    main()
