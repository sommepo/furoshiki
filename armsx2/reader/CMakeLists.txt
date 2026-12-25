# SPDX-FileCopyrightText: ARMSX2 Reader fork contributors
# SPDX-License-Identifier: GPL-3.0+

# ARMSX2 as a core of Furoshiki, for the one Android app (android/ at the top of the repository):
# the emulator without its Java front, the engine and save sync being the program's.
# core_library/armsx2_core.cpp does what core/emulator.h declares. Built by
# tools/reader/build-core-android.sh.
#
# The reader layer every reader fork shares is in the repository's shared/ folder
# (shared/reader.cmake); a published tree of this fork alone carries it as shared/ inside.
get_filename_component(READER_SHARED "${ARMSX2_ROOT}/../shared" ABSOLUTE)
if(NOT EXISTS "${READER_SHARED}/reader.cmake")
	set(READER_SHARED "${ARMSX2_ROOT}/shared")
endif()
include("${READER_SHARED}/reader.cmake")
set(READER_PCSX2 ${READER_SHARED}/../pcsx2/reader/core)
target_sources(PCSX2 PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/core/emulator.h
	${READER_SHARED}/reader/core/crt.cpp
	${READER_SHARED}/reader/core/crt.h
	${READER_PCSX2}/card_choice.cpp
	${READER_PCSX2}/card_choice.h
	${READER_PCSX2}/memory_card.cpp
	${READER_PCSX2}/memory_card.h
	${CMAKE_CURRENT_SOURCE_DIR}/render/crt_present.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/render/crt_present.h)
# ARMSX2's own files include "reader/core/crt.h" (shared) and "reader/core/emulator.h" (this fork's).
target_include_directories(PCSX2 PRIVATE ${ARMSX2_ROOT} ${READER_SHARED} ${READER_SHARED}/.. ${READER_SHARED}/../pcsx2)
# No input source the core switches off is started (pcsx2/Input/InputManager.cpp): SDL's
# would want the Java classes of an app of its own.
set_source_files_properties(${ARMSX2_ROOT}/pcsx2/Input/InputManager.cpp TARGET_DIRECTORY PCSX2
	PROPERTIES COMPILE_DEFINITIONS READER_CORE)
add_subdirectory(core_library)
