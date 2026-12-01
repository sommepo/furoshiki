#!/usr/bin/env bash
# Make Furoshiki's package for the Steam Deck (SteamOS 3, x86-64, Game Mode under gamescope):
# the Linux package (package-linux.sh, which this runs first) with what the Deck adds:
#   Furoshiki/furoshiki-deck   the start script that Steam is given (full screen, a text
#                              size to choose, Steam's gamepad, X11 under gamescope)
#   Furoshiki/install.sh       puts Furoshiki in the desktop's menu (no root, nothing in the
#                              read-only system), so that Steam's "Add a Non-Steam Game" lists it
#   Furoshiki/furoshiki.png    its icon, for the menu and Steam
#   Furoshiki/README-steamdeck.txt  the steps (docs/steam-deck.md has the long form)
#   tools/package-steamdeck.sh
# Output: <build>/package-steamdeck/Furoshiki/, Furoshiki-steamdeck.tar.gz and its .sha256.
# The build is the WebEngine build. Made on the dev line it is the dev line's, with every core,
# Eden's too, for the maintainer's own Deck. READER_HOME_PUBLIC=1 makes the published one from a
# public build (build-desktop-public-web, never Eden's core, the Linux package's licences and
# notices), checked by release-check.py; furoshiki-release.sh makes it so from the public tree.
# Set READER_HOME_WEB=0 for the build without WebEngine, and the package-linux.sh variables as
# there (READER_HOME_PACKAGE_CORES, READER_HOME_LINUX_BUILD...). FUROSHIKI_DECK_FROM_LINUX=1
# takes the Linux package package-linux.sh has just made instead of making it again.
# SteamOS 3.7 has glibc 2.41, so the Linux package's limit (2.40, the Batocera box's) is
# kept: one build serves both.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/.." && pwd)"
export READER_HOME_WEB="${READER_HOME_WEB:-1}"
public="${READER_HOME_PUBLIC:-${HOME_PUBLIC:-0}}"
# READER_HOME_EDEN=1: the shared build with Eden (build-desktop-eden-web, eden-release.sh's),
# packaged as a published one that keeps Eden's core, as package-linux.sh does.
eden="${READER_HOME_EDEN:-0}"
[ "$eden" = 1 ] && public=1
build="${READER_HOME_LINUX_BUILD:-$root/build-desktop$([ "$eden" = 1 ] && echo -eden || { [ "$public" = 1 ] && echo -public; } || true)$([ "$READER_HOME_WEB" = 1 ] && echo -web || true)}"
if [ "${FUROSHIKI_DECK_FROM_LINUX:-0}" = 1 ]; then
  :
elif [ "$public" = 1 ]; then
  "$here/package-linux.sh"
else
  # package-linux.sh writes Furoshiki-linux.tar.gz, which the homepage's Files page offers as the
  # Linux package and the Batocera box updates from: the one there before is put back as it was
  # (its time too), so that a Deck package changes nothing for the box.
  # Only what was moved aside is put back, and the new one taken away only then: with no Linux
  # package before, the one made now stays. The trap is set before anything is moved, and a folder
  # left by a run that was killed is put back first.
  keep="$build/package/.linux-before-steamdeck"
  put_back() {
    [ -d "$keep" ] || return 0
    if [ -e "$keep/Furoshiki-linux.tar.gz" ]; then
      rm -f "$build/package/Furoshiki-linux.tar.gz" "$build/package/Furoshiki-linux.tar.gz.sha256"
    fi
    for kept in "$keep"/*; do
      [ -e "$kept" ] && mv -f "$kept" "$build/package/"
    done
    rmdir "$keep" 2>/dev/null || true
    return 0
  }
  put_back
  trap put_back EXIT
  if [ -f "$build/package/Furoshiki-linux.tar.gz" ]; then
    mkdir -p "$keep"
    mv "$build/package/Furoshiki-linux.tar.gz"* "$keep/"
  fi
  "$here/package-linux.sh"
fi
linux="$build/package/Furoshiki"
[ -x "$linux/reader-home.bin" ] || { echo "package-steamdeck: no $linux" >&2; exit 1; }
outdir="$build/package-steamdeck"
out="$outdir/Furoshiki"
rm -rf "$outdir"
mkdir -p "$outdir"
cp -a "$linux" "$out"
install -m 644 "$root/icon/furoshiki-512.png" "$out/furoshiki.png"
# Steam's library pictures (install.sh copies them into Steam's grid folder).
python3 "$here/steam-art.py" "$out/steam-art" >/dev/null

cat > "$out/furoshiki-deck" <<'SCRIPT'
#!/bin/sh
# Furoshiki on the Steam Deck: the script Steam starts (a non-Steam game), in Game Mode and on
# the desktop. Arguments are the program's (--play FILE, --window).
here="$(dirname "$(readlink -f "$0")")"
# Full screen until chosen otherwise (the Settings page's Full screen row, or F11).
export READER_HOME_FULL_SCREEN="${READER_HOME_FULL_SCREEN:-1}"
# The Deck's 7-inch screen at 1280x800: Furoshiki's page fills it as it is. A scale makes the
# popup, the menus over a game and the settings window larger too (FUROSHIKI_DECK_SCALE=1.25 in
# Steam's launch options): at 1.25 the settings window no longer fits the screen (seen on the
# stand-in screen, 2026-11-30), so none by default.
export QT_SCALE_FACTOR="${QT_SCALE_FACTOR:-${FUROSHIKI_DECK_SCALE:-1}}"
export QT_ENABLE_HIGHDPI_SCALING=0
# gamescope offers X11 (Xwayland) to the program, the desktop (KDE) Wayland and X11: X11 in both.
export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
# The reader's layer, the popup and the audio prompt are windows of their own over the game.
# gamescope shows one window of a program at a time: one of these, once it had the focus, took
# the game's place and the screen went black but for the reader's line (the maintainer's Deck,
# 2026-11-30). Kept out of the window manager they are drawn over the game, as on the Batocera box.
export READER_OVERLAY_UNMANAGED="${READER_OVERLAY_UNMANAGED:-1}"
# The popup's page is drawn on the Deck's GPU (elsewhere on Linux without it: popup_web_engine.cpp,
# for machines whose GL WebEngine cannot use). Without it, the popup's motion was clunkier than on
# Windows and Android (the maintainer, 2026-11-30); with it, a tab's change at 60 frames a second
# (radeonsi on the Deck, measured there). Chromium is also told not to slow a window it takes for
# covered: under gamescope the popup, a window no window manager places, may be taken so.
export QTWEBENGINE_CHROMIUM_FLAGS="${QTWEBENGINE_CHROMIUM_FLAGS:---ignore-gpu-blocklist --enable-gpu-rasterization --disable-backgrounding-occluded-windows --disable-renderer-backgrounding --disable-background-timer-throttling}"
# Steam holds the Deck's controller and offers games its own gamepad (an Xbox one): SDL is to
# take that one. The grips are read by the program itself from the controller (reader_pad).
export SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD=1
# Where the log goes when started by Steam (which shows no output).
log_dir="${XDG_DATA_HOME:-$HOME/.local/share}/Furoshiki/program"
mkdir -p "$log_dir"
# Anki (the Flathub app, with AnkiConnect) takes cards only while it runs. In Game Mode nothing
# else can start it, so it is started here, in the background, unless it runs already or
# FUROSHIKI_DECK_ANKI=0; it is closed again when Furoshiki ends (Anki syncs as it closes, where
# its sync is set up). It runs as a unit of its own, so Steam does not count it as Furoshiki.
anki_started=
if [ "${FUROSHIKI_DECK_ANKI:-1}" != 0 ] && [ -n "${GAMESCOPE_WAYLAND_DISPLAY:-}" ] &&
   command -v flatpak >/dev/null 2>&1 && flatpak info net.ankiweb.Anki >/dev/null 2>&1 &&
   ! flatpak ps --columns=application 2>/dev/null | grep -qx net.ankiweb.Anki; then
  systemctl --user reset-failed furoshiki-anki.service >/dev/null 2>&1 || true
  if systemd-run --user --quiet --unit=furoshiki-anki -E DISPLAY="${DISPLAY:-:0}" \
       flatpak run net.ankiweb.Anki >/dev/null 2>&1; then
    anki_started=1
  fi
fi
if [ -z "$anki_started" ]; then
  exec "$here/reader-home" "$@" 2>> "$log_dir/furoshiki-deck.log"
fi
# Flatpak runs Anki in a scope of its own, so stopping the unit leaves it running: it is asked
# to close through AnkiConnect (as its own Quit does, with its sync), and stopped after a minute
# if it has not. Once only, whichever way this script ends.
anki_closed=
close_anki() {
  [ -n "$anki_closed" ] && return 0
  anki_closed=1
  curl -s -m 5 http://127.0.0.1:8765 -d '{"action":"guiExitAnki","version":6}' >/dev/null 2>&1 || true
  for _ in $(seq 60); do
    flatpak ps --columns=application 2>/dev/null | grep -qx net.ankiweb.Anki || break
    sleep 1
  done
  flatpak kill net.ankiweb.Anki >/dev/null 2>&1 || true
  systemctl --user stop furoshiki-anki.service >/dev/null 2>&1 || true
}
trap close_anki EXIT
# Steam's "Exit game" signals the game's processes, this script among them: the signal is passed
# on to Furoshiki (as TERM: a program started in the background ignores INT), and Anki is closed
# once Furoshiki has ended.
child=
trap '[ -n "$child" ] && kill -TERM "$child" 2>/dev/null; true' TERM INT HUP
"$here/reader-home" "$@" 2>> "$log_dir/furoshiki-deck.log" &
child=$!
status=0
while :; do
  status=0
  wait "$child" || status=$?
  # A signal ends the wait early: wait again until Furoshiki itself has ended.
  kill -0 "$child" 2>/dev/null || break
done
trap - TERM INT HUP
close_anki
exit "$status"
SCRIPT
chmod 755 "$out/furoshiki-deck"

cat > "$out/install.sh" <<'SCRIPT'
#!/bin/sh
# Puts Furoshiki in the desktop's menu (~/.local/share/applications), so that Steam's
# "Add a Non-Steam Game" lists it. Needs no root and changes nothing of SteamOS. Run it again
# after moving this folder. --remove takes the menu entry away again.
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
icons="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/512x512/apps"
if [ "${1:-}" = --remove ]; then
  rm -f "$apps/furoshiki.desktop" "$icons/furoshiki.png"
  echo "Furoshiki's menu entry is removed. Its folder and your data (~/.local/share/Furoshiki) are kept."
  exit 0
fi
mkdir -p "$apps" "$icons"
cp "$here/furoshiki.png" "$icons/furoshiki.png"
# The desktop entry spec's escaping: in a quoted Exec argument ", `, $ and \ take a backslash,
# then every backslash is doubled (the escape of all string values, Path's too), and % is %%.
exec_path="$(printf '%s\n' "$here/furoshiki-deck" | sed -e 's/[\\"`$]/\\&/g' -e 's/\\/\\\\/g' -e 's/%/%%/g')"
path_value="$(printf '%s\n' "$here" | sed -e 's/\\/\\\\/g')"
cat > "$apps/furoshiki.desktop" <<DESKTOP
[Desktop Entry]
Type=Application
Name=Furoshiki
Comment=Read Japanese games
Exec="$exec_path" %f
Path=$path_value
Icon=furoshiki
Terminal=false
Categories=Game;Education;
DESKTOP
chmod 644 "$apps/furoshiki.desktop"
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$apps" >/dev/null 2>&1 || true
echo "Furoshiki is in the menu (Games)."

# Steam's library: added as a non-Steam game by SteamOS's own tool (what Dolphin's "Add to
# Steam" uses), unless it is there already, then given its artwork (the white mark on indigo:
# steam-art/, by tools/steam-art.py) in Steam's grid folder under the shortcut's id.
steam_dir="$HOME/.local/share/Steam"
shortcut_id() {
  python3 - "$here/furoshiki-deck" <<'PY' 2>/dev/null
import glob, struct, sys
for path in glob.glob(__import__("os").path.expanduser("~/.local/share/Steam/userdata/*/config/shortcuts.vdf")):
    data = open(path, "rb").read()
    at = data.find(sys.argv[1].encode())
    if at < 0:
        continue
    start = data.rfind(b"\x02appid\x00", 0, at)
    if start >= 0:
        print(struct.unpack("<I", data[start + 7:start + 11])[0], path.split("/config/")[0])
        break
PY
}
found="$(shortcut_id || true)"
if [ -z "$found" ] && command -v steamos-add-to-steam >/dev/null 2>&1 && pgrep -x steam >/dev/null 2>&1; then
  steamos-add-to-steam "$apps/furoshiki.desktop" >/dev/null 2>&1 || true
  for _ in 1 2 3 4 5 6 7 8 9 10; do
    sleep 1
    found="$(shortcut_id || true)"
    [ -n "$found" ] && break
  done
fi
if [ -n "$found" ]; then
  id="${found%% *}"
  grid="${found#* }/config/grid"
  mkdir -p "$grid"
  for picture in "p.png" ".png" "_hero.png" "_logo.png" "_icon.png"; do
    cp "$here/steam-art/furoshiki$picture" "$grid/$id$picture"
  done
  echo "Furoshiki is in Steam's library, with its artwork (Steam shows new artwork after a restart)."
else
  echo "Now in Steam: Games > Add a Non-Steam Game to My Library, tick Furoshiki, then run this again for its artwork."
fi
SCRIPT
chmod 755 "$out/install.sh"

install -m 644 "$root/publish/README-steamdeck.txt" "$out/README-steamdeck.txt"
{
  cat "$linux/VERSION"
  echo "Steam Deck package: furoshiki-deck, install.sh"
} > "$out/VERSION"
(cd "$outdir" && tar --owner=0 --group=0 -czf Furoshiki-steamdeck.tar.gz Furoshiki &&
  sha256sum Furoshiki-steamdeck.tar.gz > Furoshiki-steamdeck.tar.gz.sha256)
cat "$out/VERSION"
du -sh "$out" "$outdir/Furoshiki-steamdeck.tar.gz"
if [ "$public" = 1 ]; then
  python3 "$here/release-check.py" $([ "$eden" = 1 ] && echo --eden) "$outdir/Furoshiki-steamdeck.tar.gz"
fi
