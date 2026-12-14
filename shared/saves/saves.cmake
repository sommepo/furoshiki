# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# reader_saves: what a console's folders hold for the Saves page (saves_index.h), without Qt.
# Included by the desktop program (home/CMakeLists.txt) and the Android app
# (android/app/src/main/cpp/CMakeLists.txt).

if(TARGET reader_saves)
	return()
endif()

set(READER_SAVES_DIR "${CMAKE_CURRENT_LIST_DIR}")
add_library(reader_saves STATIC "${READER_SAVES_DIR}/saves_index.cpp" "${READER_SAVES_DIR}/saves_index.h")
set_target_properties(reader_saves PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
	POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(reader_saves PUBLIC "${READER_SAVES_DIR}")

# Its tests, with the cores' own state file code (cores/libretro/state_file.h): built where the
# program's tests are (HOME_TESTS), run as `home/tools/run-desktop.sh reader-saves-tests`.
if(HOME_TESTS AND NOT TARGET reader-saves-tests)
	add_executable(reader-saves-tests "${READER_SAVES_DIR}/tests/saves_test.cpp")
	target_link_libraries(reader-saves-tests PRIVATE reader_saves)
	target_include_directories(reader-saves-tests PRIVATE "${READER_SAVES_DIR}/../../cores/libretro")
	set_target_properties(reader-saves-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
endif()
