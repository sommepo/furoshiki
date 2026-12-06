#!/usr/bin/env bash
# Run Furoshiki in a clean temporary home directory on the headless display (desktop.sh) to
# verify the first-run experience: no pre-existing settings, dictionaries, Anki configuration,
# save sync, or game scripts other than what the program installs itself (see docs/maintainer.md).
#   tools/fresh-user.sh [--bios] [--keep] [arguments for desktop.sh...] &
# --bios copies PS1 and PS2 BIOS files into the temporary home from FRESH_USER_BIOS_FROM
# (default: private/agent-test); PSP and Dreamcast require no BIOS files.
# --keep preserves the temporary home directory after exit (its path is printed); otherwise it
# is removed when Furoshiki quits. The control socket is at <home>/sock, as with desktop.sh.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/.." && pwd)"
bios=0
keep=0
while [ $# -gt 0 ]; do
  case "$1" in
    --bios) bios=1; shift ;;
    --keep) keep=1; shift ;;
    *) break ;;
  esac
done
mkdir -p "$root/private/fresh-user"
home="$(mktemp -d "$root/private/fresh-user/run-XXXXXX")"
echo "fresh-user: home $home" >&2
if [ "$bios" = 1 ]; then
  for console in ps1 ps2; do
    from="${FRESH_USER_BIOS_FROM:-$root/private/agent-test}/data/reader-home/program/consoles/$console/system"
    to="$home/data/reader-home/program/consoles/$console/system"
    if [ -d "$from" ]; then
      mkdir -p "$to"
      find "$from" -maxdepth 1 -type f -iname '*.bin' -exec cp {} "$to/" \;
    fi
  done
fi
cleanup() {
  if [ "$keep" = 1 ]; then
    echo "fresh-user: kept $home" >&2
  else
    # desktop.sh leaves its headless Weston display running for reuse in the same home; since
    # this temporary home is being removed, stop Weston (and its Xwayland/helper children) too.
    for pid in $(pgrep -u "$(id -u)" -f "weston.*--log=$home/" || true); do
      pkill -P "$pid" || true
      kill "$pid" || true
    done
    rm -rf -- "$home"
  fi
}
trap cleanup EXIT
READER_DESKTOP_HOME="$home" READER_DESKTOP_CONTROL="${READER_DESKTOP_CONTROL:-$home/sock}" "$here/desktop.sh" "$@"
