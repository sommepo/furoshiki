#!/usr/bin/env bash
# Stop the desktop app started with tools/reader/desktop.sh or screen.sh for one home
# (READER_DESKTOP_HOME, private/desktop unless set), and that home's stand-in screen.
#   tools/reader/desktop-stop.sh                 the app and the screen
#   tools/reader/desktop-stop.sh --keep-screen   the app only (the next screen.sh starts sooner)
# Processes are found by the file they run, not by a pattern (a pattern with the program's path
# in it matches the shell as well), and only those of this home: the app whose control socket is
# in it, the Weston whose runtime folder is. The app may come from any build folder
# (READER_DESKTOP_BUILD: a worktree can run the main checkout's build). Another run, started for
# another home (an agent beside you, a second test), is left alone.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"
home="${READER_DESKTOP_HOME:-$root/private/desktop}"
keep_screen=0
[ "${1:-}" = "--keep-screen" ] && keep_screen=1
in_home() { tr '\0' '\n' < "$1/environ" 2>/dev/null | grep -qx "$2"; }
copies=()
screens=()
for proc in /proc/[0-9]*; do
  exe="$(readlink "$proc/exe" 2>/dev/null || true)"
  case "$exe" in
    */bin/pcsx2-reader.*)
      if in_home "$proc" "READER_DESKTOP_CONTROL=$home/sock"; then
        kill -KILL "${proc#/proc/}" 2>/dev/null || true
        copies+=("${exe% (deleted)}")
      fi ;;
    */weston)
      if [ "$keep_screen" = 0 ] && in_home "$proc" "XDG_RUNTIME_DIR=$home/run"; then
        screens+=("${proc#/proc/}")
      fi ;;
  esac
done
sleep 0.5
# Weston takes its Xwayland and helpers down with it.
[ ${#screens[@]} -gt 0 ] && kill -TERM "${screens[@]}" 2>/dev/null || true
rm -f "${copies[@]}" "$home/sock"
