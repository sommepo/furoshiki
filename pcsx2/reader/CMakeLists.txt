# SPDX-FileCopyrightText: PCSX2 Reader fork contributors
# SPDX-License-Identifier: GPL-3.0+

# Furoshiki's own code in PCSX2: the emulator without its Qt frontend as a core of Furoshiki
# (core_library/CMakeLists.txt). The reader's engine, its windows and save sync are the program's.
# The emulator's build includes this folder once, after its own. Built by tools/reader/build-core.sh,
# with ENABLE_QT_UI off.
option(READER_CORE "Build the emulator as a core of Furoshiki (reader_core_pcsx2)" OFF)
if(NOT READER_CORE)
	message(FATAL_ERROR "This folder builds Furoshiki's PS2 core: tools/reader/build-core.sh")
endif()

# core_library/pcsx2_core.cpp answers core/emulator.h. The CRT picture's table is the core's own
# (the program hands its sliders over).
target_sources(PCSX2 PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/core/emulator.h
	${READER_SHARED}/reader/core/crt.cpp
	${READER_SHARED}/reader/core/crt.h
	${CMAKE_CURRENT_SOURCE_DIR}/core/card_choice.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/core/card_choice.h
	${CMAKE_CURRENT_SOURCE_DIR}/core/memory_card.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/core/memory_card.h
	${CMAKE_CURRENT_SOURCE_DIR}/render/crt_present.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/render/crt_present.h)
target_include_directories(PCSX2 PRIVATE ${CMAKE_SOURCE_DIR})
# The page fault handler passes a fault outside the emulator's memory on to the handler
# before it (common/Linux/LnxHostSys.cpp): in the program another core may have one.
target_compile_definitions(common PRIVATE READER_CORE)
# ...and no input source the core switches off is started (pcsx2/Input/InputManager.cpp).
set_source_files_properties(${CMAKE_SOURCE_DIR}/pcsx2/Input/InputManager.cpp TARGET_DIRECTORY PCSX2
	PROPERTIES COMPILE_DEFINITIONS READER_CORE)
add_subdirectory(core_library)
