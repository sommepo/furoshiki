# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# reader_logic: the rules both apps follow, as plain C++20 without Qt or Android (docs in each
# header). The desktop program links it (home/CMakeLists.txt), Android builds it into
# libreader_logic.so with a bridge to Kotlin (android/native/), and so do the Android tests that
# run on a computer. This is the one list of its files: a new module is added here only.

if(TARGET reader_logic)
	return()
endif()

set(READER_LOGIC_DIR "${CMAKE_CURRENT_LIST_DIR}")
if(NOT READER_JSON_DIR)
	# nlohmann/json.hpp
	set(READER_JSON_DIR "${READER_LOGIC_DIR}/third_party/json")
endif()

set(READER_SHA256_DIR "${READER_LOGIC_DIR}/third_party/sha256")

add_library(reader_logic STATIC EXCLUDE_FROM_ALL
	"${READER_SHA256_DIR}/sha256.cpp" "${READER_SHA256_DIR}/sha256.h"
	"${READER_LOGIC_DIR}/anki/card_fields.cpp" "${READER_LOGIC_DIR}/anki/card_fields.h"
	"${READER_LOGIC_DIR}/anki/card_template.cpp" "${READER_LOGIC_DIR}/anki/card_template.h"
	"${READER_LOGIC_DIR}/anki/card_text.cpp" "${READER_LOGIC_DIR}/anki/card_text.h"
	"${READER_LOGIC_DIR}/anki/decks.cpp" "${READER_LOGIC_DIR}/anki/decks.h"
	"${READER_LOGIC_DIR}/anki/field_style.cpp" "${READER_LOGIC_DIR}/anki/field_style.h"
	"${READER_LOGIC_DIR}/anki/refusals.cpp" "${READER_LOGIC_DIR}/anki/refusals.h"
	"${READER_LOGIC_DIR}/controllers/game_marks.cpp" "${READER_LOGIC_DIR}/controllers/game_marks.h"
	"${READER_LOGIC_DIR}/controllers/pad_model.cpp" "${READER_LOGIC_DIR}/controllers/pad_model.h"
	"${READER_LOGIC_DIR}/backlog/backlog_export.cpp" "${READER_LOGIC_DIR}/backlog/backlog_export.h"
	"${READER_LOGIC_DIR}/backlog/choice_map.cpp" "${READER_LOGIC_DIR}/backlog/choice_map.h"
	"${READER_LOGIC_DIR}/backlog/picture_scroll.cpp" "${READER_LOGIC_DIR}/backlog/picture_scroll.h"
	"${READER_LOGIC_DIR}/backlog/new_words.cpp" "${READER_LOGIC_DIR}/backlog/new_words.h"
	"${READER_LOGIC_DIR}/backlog/session_audio.cpp" "${READER_LOGIC_DIR}/backlog/session_audio.h"
	"${READER_LOGIC_DIR}/sound/speech_levels.cpp" "${READER_LOGIC_DIR}/sound/speech_levels.h"
	"${READER_LOGIC_DIR}/sound/speech_detector.cpp" "${READER_LOGIC_DIR}/sound/speech_detector.h"
	"${READER_LOGIC_DIR}/guides/vn_guide.cpp" "${READER_LOGIC_DIR}/guides/vn_guide.h"
	"${READER_LOGIC_DIR}/jiten/jiten_account.cpp" "${READER_LOGIC_DIR}/jiten/jiten_account.h"
	"${READER_LOGIC_DIR}/cores/core_folder.cpp" "${READER_LOGIC_DIR}/cores/core_folder.h"
	"${READER_LOGIC_DIR}/cores/core_index.cpp" "${READER_LOGIC_DIR}/cores/core_index.h"
	"${READER_LOGIC_DIR}/cores/core_info.cpp" "${READER_LOGIC_DIR}/cores/core_info.h"
	"${READER_LOGIC_DIR}/cores/ed25519.cpp" "${READER_LOGIC_DIR}/cores/ed25519.h"
	"${READER_LOGIC_DIR}/files/files.cpp" "${READER_LOGIC_DIR}/files/files.h"
	"${READER_LOGIC_DIR}/library/console_rules.cpp" "${READER_LOGIC_DIR}/library/console_rules.h"
	"${READER_LOGIC_DIR}/library/discs.cpp" "${READER_LOGIC_DIR}/library/discs.h"
	"${READER_LOGIC_DIR}/library/missing_games.cpp" "${READER_LOGIC_DIR}/library/missing_games.h"
	"${READER_LOGIC_DIR}/library/scan_rules.cpp" "${READER_LOGIC_DIR}/library/scan_rules.h"
	"${READER_LOGIC_DIR}/listen/phrases.cpp" "${READER_LOGIC_DIR}/listen/phrases.h"
	"${READER_LOGIC_DIR}/logs/log_rules.cpp" "${READER_LOGIC_DIR}/logs/log_rules.h"
	"${READER_LOGIC_DIR}/ocr/area_pad.cpp" "${READER_LOGIC_DIR}/ocr/area_pad.h"
	"${READER_LOGIC_DIR}/ocr/ocr_engine.cpp" "${READER_LOGIC_DIR}/ocr/ocr_engine.h"
	"${READER_LOGIC_DIR}/ocr/ocr_text.cpp" "${READER_LOGIC_DIR}/ocr/ocr_text.h"
	"${READER_LOGIC_DIR}/ocr/ocr_watch.cpp" "${READER_LOGIC_DIR}/ocr/ocr_watch.h"
	"${READER_LOGIC_DIR}/popup_rules/popup_custom.cpp" "${READER_LOGIC_DIR}/popup_rules/popup_custom.h"
	"${READER_LOGIC_DIR}/reader/desktop/steam_bridge.cpp" "${READER_LOGIC_DIR}/reader/desktop/steam_bridge.h"
	"${READER_LOGIC_DIR}/reader/lookup/deinflector.cpp" "${READER_LOGIC_DIR}/reader/lookup/deinflector.h"
	"${READER_LOGIC_DIR}/reader/lookup/dictionary_titles.cpp" "${READER_LOGIC_DIR}/reader/lookup/dictionary_titles.h"
	"${READER_LOGIC_DIR}/reader/lookup/earlier_lines.cpp" "${READER_LOGIC_DIR}/reader/lookup/earlier_lines.h"
	"${READER_LOGIC_DIR}/reader/lookup/frequency.cpp" "${READER_LOGIC_DIR}/reader/lookup/frequency.h"
	"${READER_LOGIC_DIR}/reader/lookup/function_words.cpp" "${READER_LOGIC_DIR}/reader/lookup/function_words.h"
	"${READER_LOGIC_DIR}/reader/lookup/tokenizer.cpp" "${READER_LOGIC_DIR}/reader/lookup/tokenizer.h"
	"${READER_LOGIC_DIR}/reader/lookup/word_forms.cpp" "${READER_LOGIC_DIR}/reader/lookup/word_forms.h"
	"${READER_LOGIC_DIR}/reader/lookup/word_split.cpp" "${READER_LOGIC_DIR}/reader/lookup/word_split.h"
	"${READER_LOGIC_DIR}/reader/lookup/words_data.cpp"
	"${READER_LOGIC_DIR}/saves/psp_stick.cpp" "${READER_LOGIC_DIR}/saves/psp_stick.h"
	"${READER_LOGIC_DIR}/scripts/script_store.cpp" "${READER_LOGIC_DIR}/scripts/script_store.h"
	"${READER_LOGIC_DIR}/stats/reading_history.cpp" "${READER_LOGIC_DIR}/stats/reading_history.h"
	"${READER_LOGIC_DIR}/stats/reading_time.cpp" "${READER_LOGIC_DIR}/stats/reading_time.h"
	"${READER_LOGIC_DIR}/text/font_subset.cpp" "${READER_LOGIC_DIR}/text/font_subset.h"
	"${READER_LOGIC_DIR}/text/letter_cut.cpp" "${READER_LOGIC_DIR}/text/letter_cut.h"
	"${READER_LOGIC_DIR}/text/open_line.cpp" "${READER_LOGIC_DIR}/text/open_line.h"
	"${READER_LOGIC_DIR}/text/told_readings.cpp" "${READER_LOGIC_DIR}/text/told_readings.h"
	"${READER_LOGIC_DIR}/text/cast.cpp" "${READER_LOGIC_DIR}/text/cast.h"
	"${READER_LOGIC_DIR}/text/pitch.cpp" "${READER_LOGIC_DIR}/text/pitch.h"
	"${READER_LOGIC_DIR}/text/unicode.cpp" "${READER_LOGIC_DIR}/text/unicode.h")
set_target_properties(reader_logic PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON AUTOMOC OFF
	POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(reader_logic PUBLIC "${READER_LOGIC_DIR}")
target_include_directories(reader_logic SYSTEM PRIVATE "${READER_JSON_DIR}" "${READER_SHA256_DIR}")
if(NOT MSVC)
	# The tokenizer's words, taken in by the assembler (words_data.cpp). A program that does not divide
	# lines does not get them: the linker leaves out what nothing refers to.
	set_source_files_properties("${READER_LOGIC_DIR}/reader/lookup/words_data.cpp" PROPERTIES
		COMPILE_DEFINITIONS "READER_WORDS_FILE=\"${READER_LOGIC_DIR}/reader/lookup/words.bin\""
		OBJECT_DEPENDS "${READER_LOGIC_DIR}/reader/lookup/words.bin")
	# As fast in an Android debug build as in a release: some of these run at every frame.
	target_compile_options(reader_logic PRIVATE -fexceptions $<$<CONFIG:Debug>:-O2>)
endif()
