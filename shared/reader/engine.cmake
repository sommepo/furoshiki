# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# reader_engine: the reader engine (reader/core), which runs a game's script. This is the one
# list of its files for the desktop program and the Android app. A build includes it after
# reader.cmake, with:
#   READER_SHARED        the repository's shared/ folder
#   READER_ENGINE_HOST   the folder that holds the console's own headers: reader/core/console.h,
#                        registers.h and types.h (home/engine for both apps)

if(TARGET reader_engine)
	return()
endif()

include("${READER_SHARED}/third_party/lua.cmake")

set(READER_ENGINE_SOURCES)
foreach(name audio_tap crt engine input_filter lua_api next_choice recording recording_run skip_read text_codec)
	list(APPEND READER_ENGINE_SOURCES "${READER_SHARED}/reader/core/${name}.cpp")
endforeach()
add_library(reader_engine STATIC ${READER_ENGINE_SOURCES})
set_target_properties(reader_engine PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON AUTOMOC OFF
	POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
# The host's folder comes first: its console.h is found before any other.
target_include_directories(reader_engine PUBLIC "${READER_ENGINE_HOST}" "${READER_SHARED}" "${READER_SHARED}/../cores")
target_link_libraries(reader_engine PUBLIC reader_lua)
target_compile_options(reader_engine PRIVATE -fexceptions -frtti)
