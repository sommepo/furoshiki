# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# reader_lua: Lua 5.4 for the game scripts (lua/README.reader.md). It is compiled as C++, so that
# its errors unwind as exceptions.

if(TARGET reader_lua)
	return()
endif()

set(READER_LUA_DIR "${CMAKE_CURRENT_LIST_DIR}/lua")
set(READER_LUA_SOURCES)
foreach(name lapi lauxlib lbaselib lcode lcorolib lctype ldebug ldo ldump lfunc lgc llex
		lmathlib lmem lobject lopcodes lparser lstate lstring lstrlib ltable ltablib ltm
		lundump lutf8lib lvm lzio)
	list(APPEND READER_LUA_SOURCES "${READER_LUA_DIR}/${name}.c")
endforeach()
set_source_files_properties(${READER_LUA_SOURCES} PROPERTIES LANGUAGE CXX)
add_library(reader_lua STATIC ${READER_LUA_SOURCES})
set_target_properties(reader_lua PROPERTIES AUTOMOC OFF POSITION_INDEPENDENT_CODE ON
	CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(reader_lua SYSTEM PUBLIC "${READER_LUA_DIR}")
target_compile_options(reader_lua PRIVATE -fexceptions -w)
