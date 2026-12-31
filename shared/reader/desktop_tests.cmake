# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# The tests of the shared desktop logic (shared/reader/desktop/tests) and of the engine's own
# parts (shared/reader/core/tests), as programs: reader_desktop_tests, reader_core_tests and
# reader_logic_tests (the rules both apps share). This is the one list of those tests. A build
# includes it after it has made reader_desktop and its engine library, with:
#   READER_SHARED          the repository's shared/ folder
#   READER_TESTS_ENGINE    the target that holds the engine (shared/reader/core)
#   READER_TESTS_OWN       the including build's own sources for reader_desktop_tests, if any
# None of them is part of "all": a build asks for them by name (home/tools/test.sh).

include(FetchContent)
FetchContent_Declare(reader_catch2
	URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.7.1.tar.gz
	EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(reader_catch2)
find_package(Threads REQUIRED)

set(READER_DESKTOP_TEST_SOURCES)
foreach(name anki anki_index card_builder card_fields catalog crt_test deinflector dict_engine dictionary
		discord_presence earlier_search explain glossary hook_description_test json_file media next_choice_test popup_model
		progress_test release_compare scan_text screen_text script_index skip_read_test stats steam_bridge text
		voice_book word_audio)
	list(APPEND READER_DESKTOP_TEST_SOURCES ${READER_SHARED}/reader/desktop/tests/${name}.cpp)
endforeach()

add_executable(reader_desktop_tests EXCLUDE_FROM_ALL
	${READER_DESKTOP_TEST_SOURCES}
	${READER_SHARED}/reader/desktop/tests/test_util.h
	# The text server's test is the dev line's, with the text server (shared/reader.cmake).
	${READER_TEXT_SERVER_TESTS}
	${READER_TESTS_OWN})
set_target_properties(reader_desktop_tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
# The dictionary tests run on the dictionary engine, which is what the program keeps its
# dictionaries in.
target_compile_definitions(reader_desktop_tests PRIVATE READER_DICT_ENGINE)
target_link_libraries(reader_desktop_tests PRIVATE reader_desktop ${READER_TESTS_ENGINE}
	QuaZip::QuaZip Catch2::Catch2WithMain Threads::Threads)
if(TARGET zlibstatic)
	# The tests that read zips include zlib's headers, zlibstatic's generated zconf.h among them.
	get_target_property(READER_TESTS_ZLIB_SOURCE zlibstatic SOURCE_DIR)
	get_target_property(READER_TESTS_ZLIB_BINARY zlibstatic BINARY_DIR)
	target_include_directories(reader_desktop_tests PRIVATE
		"${READER_TESTS_ZLIB_SOURCE}" "${READER_TESTS_ZLIB_BINARY}")
endif()

# The engine's own parts that need no game: its text decoding, and what a script may load.
add_executable(reader_core_tests EXCLUDE_FROM_ALL
	${READER_SHARED}/reader/core/tests/text_codec.cpp
	${READER_SHARED}/reader/core/tests/lua_load.cpp)
set_target_properties(reader_core_tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_link_libraries(reader_core_tests PRIVATE ${READER_TESTS_ENGINE} Catch2::Catch2WithMain
	Threads::Threads)

# The rules both apps share (shared/logic.cmake), without Qt.
include("${READER_SHARED}/logic.cmake")
add_executable(reader_logic_tests EXCLUDE_FROM_ALL
	${READER_SHARED}/controllers/tests/game_marks.cpp
	${READER_SHARED}/controllers/tests/pad_model.cpp
	${READER_SHARED}/anki/tests/anki_rules.cpp
	${READER_SHARED}/anki/tests/card_template.cpp
	${READER_SHARED}/library/tests/library.cpp
	${READER_SHARED}/listen/tests/listen.cpp
	${READER_SHARED}/logs/tests/log_rules.cpp
	${READER_SHARED}/ocr/tests/ocr_rules.cpp
	${READER_SHARED}/reader/desktop/tests/steam_pad_cases.cpp
	${READER_SHARED}/reader/desktop/tests/lookup_cases.cpp
	${READER_SHARED}/reader/lookup/tests/earlier_lines.cpp
	${READER_SHARED}/saves/tests/psp_stick.cpp
	${READER_SHARED}/scripts/tests/script_store.cpp
	${READER_SHARED}/stats/tests/reading_history.cpp
	${READER_SHARED}/stats/tests/reading_time.cpp
	${READER_SHARED}/cores/tests/core_store.cpp
	${READER_SHARED}/backlog/tests/backlog_export.cpp
	${READER_SHARED}/backlog/tests/choice_map.cpp
	${READER_SHARED}/backlog/tests/picture_scroll.cpp
	${READER_SHARED}/backlog/tests/new_words.cpp
	${READER_SHARED}/backlog/tests/session_audio.cpp
	${READER_SHARED}/sound/tests/speech_detector.cpp
	${READER_SHARED}/sound/tests/sound_buffer.cpp
	${READER_SHARED}/guides/tests/vn_guide.cpp
	${READER_SHARED}/jiten/tests/jiten_account.cpp
	${READER_SHARED}/text/tests/open_line.cpp
	${READER_SHARED}/text/tests/cast.cpp
	${READER_SHARED}/text/tests/pitch.cpp)
set_target_properties(reader_logic_tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON AUTOMOC OFF)
target_include_directories(reader_logic_tests SYSTEM PRIVATE "${READER_JSON_DIR}")
target_compile_definitions(reader_logic_tests PRIVATE READER_CONTROLLERS_DIR="${READER_SHARED}/controllers"
	READER_SHARED_DIR="${READER_SHARED}" READER_FONTS_DIR="${READER_SHARED}/../home/fonts")
target_link_libraries(reader_logic_tests PRIVATE reader_logic Catch2::Catch2WithMain Threads::Threads)

if(NOT MSVC)
	target_compile_options(reader_logic_tests PRIVATE -fexceptions)
	target_compile_options(reader_desktop_tests PRIVATE -fexceptions
		-Wno-shadow -Wno-conversion -Wno-unused-variable -Wno-unused-parameter
		-Wno-missing-field-initializers)
	target_compile_options(reader_core_tests PRIVATE -fexceptions)
endif()
