# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# reader_identify: a game file's console and ID without any core (game_id.h), with libchdr for
# CHD images. Included by the desktop program (home/CMakeLists.txt) and the Android app
# (android/app/src/main/cpp/CMakeLists.txt) after their own zlib is known: libchdr takes the
# zlibstatic target where one exists, else the system's zlib where CMake finds one, else its own.
#
# libchdr, zstd and lzma are linked in statically. Their functions are kept out of what the
# program or library exports (--exclude-libs), as the cores loaded beside it carry their own
# copies of the same libraries.

if(TARGET reader_identify)
	return()
endif()

set(READER_IDENTIFY_DIR "${CMAKE_CURRENT_LIST_DIR}")

if(NOT TARGET zlibstatic)
	find_package(ZLIB QUIET)
	if(ZLIB_FOUND)
		set(WITH_SYSTEM_ZLIB ON CACHE BOOL "" FORCE)
	endif()
endif()
set(BUILD_SHARED_LIBS_BEFORE_IDENTIFY ${BUILD_SHARED_LIBS})
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_C_VISIBILITY_PRESET_BEFORE_IDENTIFY ${CMAKE_C_VISIBILITY_PRESET})
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_POSITION_INDEPENDENT_CODE_BEFORE_IDENTIFY ${CMAKE_POSITION_INDEPENDENT_CODE})
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_subdirectory("${READER_IDENTIFY_DIR}/libchdr" "${CMAKE_BINARY_DIR}/reader_identify_libchdr" EXCLUDE_FROM_ALL)
set(BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS_BEFORE_IDENTIFY})
set(CMAKE_C_VISIBILITY_PRESET ${CMAKE_C_VISIBILITY_PRESET_BEFORE_IDENTIFY})
set(CMAKE_POSITION_INDEPENDENT_CODE ${CMAKE_POSITION_INDEPENDENT_CODE_BEFORE_IDENTIFY})

add_library(reader_identify STATIC "${READER_IDENTIFY_DIR}/game_id.cpp" "${READER_IDENTIFY_DIR}/game_id.h")
set_target_properties(reader_identify PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
	POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(reader_identify PUBLIC "${READER_IDENTIFY_DIR}")
target_link_libraries(reader_identify PRIVATE chdr-static)
if(TARGET zlibstatic AND NOT WITH_SYSTEM_ZLIB)
	get_target_property(READER_IDENTIFY_ZLIB_SOURCE zlibstatic SOURCE_DIR)
	get_target_property(READER_IDENTIFY_ZLIB_BINARY zlibstatic BINARY_DIR)
	target_include_directories(reader_identify PRIVATE "${READER_IDENTIFY_ZLIB_SOURCE}" "${READER_IDENTIFY_ZLIB_BINARY}")
	target_link_libraries(reader_identify PRIVATE zlibstatic)
else()
	target_link_libraries(reader_identify PRIVATE ZLIB::ZLIB)
endif()
if(NOT WIN32 AND NOT APPLE)
	target_link_options(reader_identify INTERFACE
		"LINKER:--exclude-libs,libchdr-static.a:libzstd.a:liblzma.a:libzlibstatic.a:libreader_identify.a")
endif()
