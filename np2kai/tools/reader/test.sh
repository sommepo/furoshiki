#!/usr/bin/env bash
# Builds and runs the PC-98 core's own tests: Japanese characters drawn as games draw them are found where
# they are (reader/tests/text_screen_test.cpp), and the FM sound and the SSG play what is asked of them
# (reader/tests/sound_test.cpp).
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"
"$here/build-core.sh" np2kai_text_test np2kai_sound_test np2kai_disk_test np2kai_bios_test np2kai_sound_switch_test reader_core_pc98
"${READER_CORE_BUILD_DIR:-$root/build-core}/bin/np2kai_text_test" "$root/reader/font/font.bmp"
"${READER_CORE_BUILD_DIR:-$root/build-core}/bin/np2kai_sound_test"
"${READER_CORE_BUILD_DIR:-$root/build-core}/bin/np2kai_disk_test" "${READER_CORE_BUILD_DIR:-$root/build-core}/bin/reader_core_pc98.so"
work="$(mktemp -d "${READER_CORE_BUILD_DIR:-$root/build-core}/bios-test.XXXX")"
trap 'rm -rf "$work"' EXIT
"${READER_CORE_BUILD_DIR:-$root/build-core}/bin/np2kai_bios_test" "$work"
"${READER_CORE_BUILD_DIR:-$root/build-core}/bin/np2kai_sound_switch_test" "$work"
