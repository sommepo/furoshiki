#!/usr/bin/env bash
# Build and run the shared reader layer's tests with Furoshiki's own build: no emulator's app
# has to be built for them.
#   tools/test.sh [desktop] [core] [logic] [savesync] [-- Catch2 arguments...]
# Without a name, all of them:
#   desktop   reader_desktop_tests: dictionaries, lookup, the popup's model, cards, Anki,
#             statistics, each console's rules (shared/reader/desktop/tests, tests/reader)
#   core      reader_core_tests: the engine's own parts (shared/reader/core/tests)
#   logic     reader_logic_tests: the rules shared with the Android app (shared/logic.cmake)
#   savesync  reader_save_sync_tests (shared/reader/save_sync/tests), in a tree that has save
#             sync. The tests that need a service get one: the standalone service
#             (eden/tools/reader/savesync/server.py, or READER_SAVESYNC_SERVER), started here
#             twice on loopback ports the system picks, each with a folder of its own that is
#             removed afterwards. A service someone uses is never touched. Without that file
#             those tests are skipped.
# HOME_PUBLIC=1 (or READER_HOME_PUBLIC=1): the published build's, in build-desktop-public.
# Each program runs under a memory limit (READER_TEST_MEMORY_MAX, 4G). The build's temporary
# files go to TMPDIR, by default build-tmp beside the build folders. The tests' own go to a new
# folder in READER_TEST_TMP (by default /tmp), removed afterwards: a test's local socket needs a
# short path. What each program printed is kept in <build folder>/test-logs. The last lines say
# how many test cases each ran.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$here/env.sh"
root="$(cd "$here/.." && pwd)"
repo="$(cd "$root/.." && pwd)"

suites=()
while [ $# -gt 0 ]; do
  case "$1" in
    desktop|core|logic|savesync) suites+=("$1"); shift ;;
    --) shift; break ;;
    -h|--help) sed -n '2,22s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) echo "test.sh: unknown test program '$1' (desktop, core, logic, savesync; Catch2 arguments after --)" >&2; exit 64 ;;
  esac
done
have_savesync=0
[ -f "$repo/shared/reader/save_sync_tests.cmake" ] && have_savesync=1
if [ ${#suites[@]} -eq 0 ]; then
  suites=(desktop core logic)
  [ "$have_savesync" = 1 ] && suites+=(savesync)
fi

# The plain build folders only: build-desktop, or build-desktop-public.
unset READER_HOME_WEB READER_HOME_EDEN
public="${READER_HOME_PUBLIC:-${HOME_PUBLIC:-0}}"
build="$root/build-desktop$([ "$public" = 1 ] && echo -public || true)"
if [ -z "${TMPDIR:-}" ]; then
  export TMPDIR="$root/build-tmp"
fi
mkdir -p "$TMPDIR"

targets=()
for suite in "${suites[@]}"; do
  case "$suite" in
    desktop) targets+=(reader_desktop_tests) ;;
    core) targets+=(reader_core_tests) ;;
    logic) targets+=(reader_logic_tests) ;;
    savesync)
      if [ "$have_savesync" != 1 ]; then
        echo "test.sh: this tree has no save sync, so no save sync tests" >&2
        exit 64
      fi
      targets+=(reader_save_sync_tests) ;;
  esac
done
"$here/build-desktop.sh" "${targets[@]}"

export QT_QPA_PLATFORM=offscreen
export QT_PLUGIN_PATH="$READER_QT_LINUX/plugins"
export LD_LIBRARY_PATH="$READER_QT_LINUX/lib:$READER_QT_SYSLIBS${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
limit=("$here/limit.sh" -m "${READER_TEST_MEMORY_MAX:-4G}")
logs="$build/test-logs"
mkdir -p "$logs"

run_tmp=""
data=""
pids=()
cleanup() {
  for pid in "${pids[@]}"; do kill "$pid" 2>/dev/null || true; done
  [ -n "$run_tmp" ] && rm -rf "$run_tmp"
  return 0
}
trap cleanup EXIT
run_tmp="$(mktemp -d "${READER_TEST_TMP:-/tmp}/furoshiki-test.XXXXXX")"

# start NAME: a save sync service with the folder $data/NAME; its port in started_port.
start() {
  mkdir "$data/$1"
  python3 "$server" --data "$data/$1" serve --bind 127.0.0.1 --port 0 >"$data/$1.log" 2>&1 &
  pids+=($!)
  local port=""
  for _ in $(seq 100); do
    port="$(sed -n 's/^save sync on 127\.0\.0\.1:\([0-9]*\),.*/\1/p' "$data/$1.log")"
    [ -n "$port" ] && break
    sleep 0.1
  done
  if [ -z "$port" ]; then
    echo "test.sh: the test service did not start:" >&2
    cat "$data/$1.log" >&2
    exit 1
  fi
  started_port="$port"
}

services() {
  server="${READER_SAVESYNC_SERVER:-$repo/eden/tools/reader/savesync/server.py}"
  if [ ! -f "$server" ]; then
    echo "test.sh: no service at $server: the tests that need one are skipped" >&2
    return 0
  fi
  data="$run_tmp/savesync"
  mkdir "$data"
  start one
  export SAVESYNC_TEST_ADDRESS="127.0.0.1:$started_port"
  SAVESYNC_TEST_CODE="$(python3 "$server" --data "$data/one" code)"
  export SAVESYNC_TEST_CODE
  export SAVESYNC_TEST_SERVICE_DATA="$data/one"
  start two
  export SAVESYNC_TEST_OTHER_ADDRESS="127.0.0.1:$started_port"
  SAVESYNC_TEST_OTHER_CODE="$(python3 "$server" --data "$data/two" code)"
  export SAVESYNC_TEST_OTHER_CODE
}

failed=()
for i in "${!suites[@]}"; do
  suite="${suites[$i]}"
  target="${targets[$i]}"
  [ "$suite" = savesync ] && services
  echo "== $target"
  status=0
  TMPDIR="$run_tmp" "${limit[@]}" "$build/$target" "$@" 2>&1 | tee "$logs/$target.log" || status=$?
  [ "$status" = 0 ] || failed+=("$target")
done

echo
echo "== Test cases"
for target in "${targets[@]}"; do
  # Catch2's last lines: "All tests passed (N assertions in M test cases)", or
  # "test cases: M | P passed | F failed | S skipped".
  line="$(grep -E '^(All tests passed|test cases:)' "$logs/$target.log" | tail -n 1 || true)"
  echo "$target: ${line:-no summary (see $logs/$target.log)}"
done
if [ ${#failed[@]} -gt 0 ]; then
  echo "test.sh: failed: ${failed[*]}" >&2
  exit 1
fi
