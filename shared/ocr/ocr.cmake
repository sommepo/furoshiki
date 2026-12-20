# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# reader_ocr: the OCR engines (ocr_engine.h): meikiocr on this computer over ONNX Runtime, loaded at
# run time (meiki_ocr.h); VOCR6, vita-vn-ocr's spotter and recognizer on the same runtime (vocr_ocr.h,
# textspot.h, vocr_reader.h, GPL-3.0-or-later); Chrome's Screen AI (screen_ai.h) and Windows' OneOCR (one_ocr.h), libraries
# loaded at run time; Google Lens (google_lens.h); the cleaner (ocr_text.h) and the change detector
# (ocr_watch.h); drawing a text area with a controller (area_pad.h), without Qt. Included by the desktop program (home/CMakeLists.txt).

if(TARGET reader_ocr)
	return()
endif()

set(READER_OCR_DIR "${CMAKE_CURRENT_LIST_DIR}")
add_library(reader_ocr STATIC
	"${READER_OCR_DIR}/meiki_ocr.cpp" "${READER_OCR_DIR}/meiki_ocr.h" "${READER_OCR_DIR}/ort_runtime.h"
	"${READER_OCR_DIR}/vocr_reader.cpp" "${READER_OCR_DIR}/vocr_reader.h"
	"${READER_OCR_DIR}/textspot.cpp" "${READER_OCR_DIR}/textspot.h"
	"${READER_OCR_DIR}/vocr_ocr.cpp" "${READER_OCR_DIR}/vocr_ocr.h"
	"${READER_OCR_DIR}/ocr_engine.h" "${READER_OCR_DIR}/native_library.h" "${READER_OCR_DIR}/proto_wire.h"
	"${READER_OCR_DIR}/screen_ai.cpp" "${READER_OCR_DIR}/screen_ai.h"
	"${READER_OCR_DIR}/one_ocr.cpp" "${READER_OCR_DIR}/one_ocr.h"
	"${READER_OCR_DIR}/google_lens.cpp" "${READER_OCR_DIR}/google_lens.h"
	"${READER_OCR_DIR}/ocr_text.cpp" "${READER_OCR_DIR}/ocr_text.h"
	"${READER_OCR_DIR}/ocr_watch.cpp" "${READER_OCR_DIR}/ocr_watch.h"
	"${READER_OCR_DIR}/area_pad.cpp" "${READER_OCR_DIR}/area_pad.h")
set_target_properties(reader_ocr PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
	POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(reader_ocr PUBLIC "${READER_OCR_DIR}")
if(NOT WIN32)
	target_link_libraries(reader_ocr PRIVATE ${CMAKE_DL_LIBS})
endif()

# Its tests: the cleaner and the change detector always; meikiocr itself where READER_OCR_ENGINE_DIR
# names a folder with the engine, and VOCR6 where READER_OCR_VOCR_DIR names a folder with its (run as
# `home/tools/run-desktop.sh reader-ocr-tests`).
if(HOME_TESTS AND NOT TARGET reader-ocr-tests AND TARGET Qt6::Gui)
	add_executable(reader-ocr-tests "${READER_OCR_DIR}/tests/ocr_test.cpp")
	target_link_libraries(reader-ocr-tests PRIVATE reader_ocr Qt6::Gui)
	set_target_properties(reader-ocr-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
endif()
