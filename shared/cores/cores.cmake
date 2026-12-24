# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# reader_cores: the core manager (core_manager.h), without Qt: the installed cores, choosing a
# game's core, the identified-games cache and the script interface version. core.json, the list of
# cores to download and the user's cores folder are in reader_logic (../logic.cmake).
# Included by the desktop program (home/CMakeLists.txt) after shared/identify/identify.cmake,
# whose reader_identify it uses. READER_JSON_DIR names the folder holding nlohmann/json.hpp;
# by default the Flycast fork's copy, which the desktop and Android builds already use.

if(TARGET reader_cores)
	return()
endif()

set(READER_CORES_DIR "${CMAKE_CURRENT_LIST_DIR}")
if(NOT READER_JSON_DIR)
	set(READER_JSON_DIR "${READER_CORES_DIR}/../../flycast/reader/ext/reader-json")
endif()
include("${READER_CORES_DIR}/../logic.cmake")
if(NOT TARGET reader_identify)
	include("${READER_CORES_DIR}/../identify/identify.cmake")
endif()

add_library(reader_cores STATIC
	"${READER_CORES_DIR}/core_manager.cpp" "${READER_CORES_DIR}/core_manager.h")
set_target_properties(reader_cores PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
	POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(reader_cores PUBLIC "${READER_CORES_DIR}")
target_include_directories(reader_cores SYSTEM PRIVATE "${READER_JSON_DIR}")
target_link_libraries(reader_cores PUBLIC reader_identify reader_logic)
