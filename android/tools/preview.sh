#!/usr/bin/env bash
# The page (app/src/main/assets/front) in a desktop browser, on this computer only, with a made-up
# library: one display is index.html#kon,0 and a handheld's two are two-screens.html#kon,0,two.
# The covers, themes and fonts are those of the last build of the app.
#   tools/preview.sh [port]
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
port="${1:-8961}"
made="$here/../app/build/generated/front/front"
[ -d "$made" ] || { echo "Build the app once first (tools/build.sh)."; exit 1; }
if ss -ltnH "sport = :$port" | grep -q .; then echo "Port $port is taken."; exit 1; fi
folder="$(mktemp -d)"
trap 'rm -rf "$folder"' EXIT
cp -r "$made/." "$folder/"
cp -r "$here/../app/src/main/assets/front/." "$folder/"
cp "$here/two-screens.html" "$folder/"
echo "http://127.0.0.1:$port/two-screens.html#kon,0,two"
python3 -m http.server "$port" --bind 127.0.0.1 --directory "$folder"
