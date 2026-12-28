#!/usr/bin/env bash
# Stop the Furoshiki started with tools/desktop.sh for one home (READER_DESKTOP_HOME,
# private/desktop unless set), and that home's stand-in screen.
#   tools/desktop-stop.sh                 the program and the screen
#   tools/desktop-stop.sh --keep-screen   the program only (the next desktop.sh starts sooner)
# Processes are found by the file they run and by the home in their environment, so a run for another
# home is left alone. The program is asked to end, as closing its window does, and killed after 10
# seconds.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
home="${READER_DESKTOP_HOME:-$(cd "$here/.." && pwd)/private/desktop}"
keep_screen=0
[ "${1:-}" = "--keep-screen" ] && keep_screen=1
in_home() { tr '\0' '\n' < "$1/environ" 2>/dev/null | grep -qxF "$2"; }
programs=()
screens=()
for proc in /proc/[0-9]*; do
  case "$(readlink "$proc/exe" 2>/dev/null || true)" in
    */app/reader-home.*) in_home "$proc" "READER_DESKTOP_CONTROL=$home/sock" && programs+=("${proc#/proc/}") ;;
    */weston) in_home "$proc" "XDG_RUNTIME_DIR=$home/run" && screens+=("${proc#/proc/}") ;;
  esac
done
if [ ${#programs[@]} -gt 0 ]; then
  kill -TERM "${programs[@]}" 2>/dev/null || true
  for _ in $(seq 50); do
    kill -0 "${programs[@]}" 2>/dev/null || break
    sleep 0.2
  done
  kill -KILL "${programs[@]}" 2>/dev/null || true
fi
# Weston takes its Xwayland and helpers down with it.
if [ "$keep_screen" = 0 ] && [ ${#screens[@]} -gt 0 ]; then
  kill -TERM "${screens[@]}" 2>/dev/null || true
fi
rm -f "$home/sock"
