#!/usr/bin/env bash
# Builds the probe and plays a game without a window: reader/probe.sh GAME OUT FRAMES [ACTIONS...]
# (reader/engine/src/bin/lucifen-probe.rs). The game's saves go to OUT/saves; pictures are PPM files in
# OUT, which reader/sheet.py joins into a PNG.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
. "${LUCIFEN_ENV:-$HOME/.local/share/lucifen-reader/env.sh}"
export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$root/build-core/target}"
limit=(systemd-run --user --scope -q -p MemoryMax=5G -p MemorySwapMax=0 nice)
(cd "$root" && "${limit[@]}" cargo build --release -q -j "${READER_JOBS:-6}" -p reader-lucifen)
game="$1" out="$2"; shift 2
mkdir -p "$out"
"${limit[@]}" "$CARGO_TARGET_DIR/release/lucifen-probe" "$game" "$out/saves" "$out" "$@"
