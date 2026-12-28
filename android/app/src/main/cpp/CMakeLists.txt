# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# libfuroshiki.so, the Android app's native side: the reader engine, built as the desktop program
# builds it (home/CMakeLists.txt: home/engine first on the include path, so that
# the console is said at run time by the running core), the core session (home/src), and the
# bridge to the Kotlin layer. The emulators are not in it: each is a core this library dlopens
# (cores/reader_core.h), in a process that is ended with the game.

cmake_minimum_required(VERSION 3.22)
project(furoshiki C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(REPOSITORY "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)
set(READER_SHARED "${REPOSITORY}/shared")
include("${READER_SHARED}/reader.cmake")
set(READER "${READER_SHARED}/reader")
set(HOME "${REPOSITORY}/home")
set(READER_ENGINE_HOST "${HOME}/engine")
include("${READER}/engine.cmake")

add_library(furoshiki SHARED
	furoshiki_jni.cpp
	${READER_SHARED}/android/native/dictionary_jni.cpp
	${READER}/android/reader_jni_common.cpp
	${HOME}/src/core_session.cpp
	${HOME}/src/core_json.cpp
	${HOME}/src/reader_emu.cpp)
target_link_libraries(furoshiki PRIVATE reader_engine)

# Save sync: shared engine and per-console host (home/src/save_sync_host.cpp).
# Private dev-line feature; disabled in public builds with -DREADER_SAVE_SYNC=OFF.
option(READER_SAVE_SYNC "Save sync" ON)
if(READER_SAVE_SYNC)
	include("${READER}/save_sync/save_sync.cmake")
	target_sources(furoshiki PRIVATE ${HOME}/src/save_sync_host.cpp ${HOME}/src/save_sync_pc.cpp)
	target_link_libraries(furoshiki PRIVATE reader_save_sync)
else()
	target_compile_definitions(furoshiki PRIVATE READER_NO_SAVE_SYNC)
endif()
reader_jni_package(io.github.sommepo.furoshiki)
target_include_directories(furoshiki PRIVATE
	${HOME}/engine ${HOME}/src ${REPOSITORY}/cores ${READER_SHARED})
target_compile_options(furoshiki PRIVATE -fvisibility=hidden -fexceptions -frtti)
target_link_libraries(furoshiki PRIVATE aaudio android log dl)

# The dictionary engine (shared/dict), for the Kotlin layer's
# dict/DictionaryNative.kt (shared/android/native/dictionary_jni.cpp).
set_property(SOURCE "${READER_SHARED}/android/native/dictionary_jni.cpp" APPEND PROPERTY
	COMPILE_DEFINITIONS READER_LOGIC_PACKAGE=io_github_sommepo_furoshiki)
include("${READER_SHARED}/dict/dict.cmake")
target_link_libraries(furoshiki PRIVATE reader_dict)

target_link_libraries(furoshiki PRIVATE z)
# A game file's console and ID without a core (shared/identify), for ScanService.
include("${READER_SHARED}/identify/identify.cmake")
target_link_libraries(furoshiki PRIVATE reader_identify)
# What the consoles' folders hold for the Saves screen (shared/saves).
include("${READER_SHARED}/saves/saves.cmake")
target_link_libraries(furoshiki PRIVATE reader_saves)
# The rules shared with the desktop program: in a library of their own for the Kotlin layer
# (libreader_logic.so), and here what this bridge calls itself.
set(READER_LOGIC_PACKAGE io.github.sommepo.furoshiki)
add_subdirectory("${READER_SHARED}/android/native" reader_logic)
target_link_libraries(furoshiki PRIVATE reader_logic)
target_link_options(furoshiki PRIVATE "-Wl,--no-undefined" "-Wl,-z,max-page-size=16384")
