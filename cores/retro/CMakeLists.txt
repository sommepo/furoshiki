# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# Cores for consoles whose libretro emulator is already on the computer (retro_core.cpp), and for
# games another program plays in its own window (../external/external_core.cpp). Linux only.
#   cmake -S cores/retro -B build && cmake --build build      the modules go in build/bin

cmake_minimum_required(VERSION 3.20)
project(furoshiki_system_cores CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()

set(CORES "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(READER_SHARED "${CORES}/../shared")
set(LIBRETRO_INCLUDE "${CORES}/../melonds/src/libretro/libretro-common/include" CACHE PATH "Where libretro.h is")
find_package(Threads REQUIRED)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/exports.map" "{ global: reader_core_get; local: *; };\n")

function(system_core name)
	set_target_properties(reader_core_${name} PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden
		VISIBILITY_INLINES_HIDDEN ON LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
	target_compile_options(reader_core_${name} PRIVATE -Wall -Wextra)
	target_link_options(reader_core_${name} PRIVATE
		"-Wl,--version-script=${CMAKE_CURRENT_BINARY_DIR}/exports.map" -Wl,--no-undefined -Wl,-Bsymbolic)
	target_link_libraries(reader_core_${name} PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
endfunction()

option(READER_RETRO "The cores that load a libretro emulator" ON)
if(READER_RETRO)
	find_package(X11 REQUIRED)
	find_library(READER_EGL_LIBRARY EGL REQUIRED)
	# In the order of Consoles in retro_core.cpp.
	set(index 0)
	foreach(console gba md nes pce)
		add_library(reader_core_${console} MODULE retro_core.cpp ${CORES}/libretro/libretro_core.cpp
			${READER_SHARED}/reader/core/crt.cpp)
		target_compile_definitions(reader_core_${console} PRIVATE READER_RETRO_CONSOLE=${index})
		target_include_directories(reader_core_${console} PRIVATE ${CORES} ${CORES}/libretro ${READER_SHARED}
			${LIBRETRO_INCLUDE} ${X11_INCLUDE_DIR})
		target_link_libraries(reader_core_${console} PRIVATE ${READER_EGL_LIBRARY} ${X11_LIBRARIES})
		system_core(${console})
		math(EXPR index "${index} + 1")
	endforeach()
endif()

# In the order of Consoles in external_core.cpp.
set(index 0)
foreach(console wii gc ps3 xbox app)
	add_library(reader_core_${console} MODULE ${CORES}/external/external_core.cpp)
	target_compile_definitions(reader_core_${console} PRIVATE READER_EXTERNAL_CONSOLE=${index})
	target_include_directories(reader_core_${console} PRIVATE ${CORES})
	system_core(${console})
	math(EXPR index "${index} + 1")
endforeach()
