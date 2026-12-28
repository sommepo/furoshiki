# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# libreader_logic.so: the shared rules (../../logic.cmake) for the Kotlin layer's NativeLogic.
# Furoshiki's native build takes this folder in, an app with no native code of its own names it
# in its build.gradle.kts, and reader.gradle builds it for this computer for the JVM tests.
#   READER_LOGIC_PACKAGE   the app's package (android.namespace), which the bridge's names carry
#   READER_LOGIC_DICT      ON: the dictionary engine (../../dict) and its bridge are in the library
#                          too, for an app without native code of its own. Furoshiki has them in
#                          libfuroshiki.so.

cmake_minimum_required(VERSION 3.22)
option(READER_LOGIC_DICT "The dictionary engine in libreader_logic.so" OFF)
project(reader_logic_android C CXX)

if(NOT READER_LOGIC_PACKAGE)
	message(FATAL_ERROR "READER_LOGIC_PACKAGE is not set: the app's package")
endif()
string(REPLACE "_" "_1" package "${READER_LOGIC_PACKAGE}")
string(REPLACE "." "_" package "${package}")

include("${CMAKE_CURRENT_LIST_DIR}/../../logic.cmake")
# On this computer too, where the tests have the app's file names.
target_compile_definitions(reader_logic PRIVATE READER_ANDROID)
add_library(reader_logic_jni SHARED logic_jni.cpp jni_text.h)
set_target_properties(reader_logic_jni PROPERTIES OUTPUT_NAME reader_logic CXX_STANDARD 20
	CXX_STANDARD_REQUIRED ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_compile_definitions(reader_logic_jni PRIVATE READER_LOGIC_PACKAGE=${package})
target_link_libraries(reader_logic_jni PRIVATE reader_logic)
if(READER_LOGIC_DICT)
	get_filename_component(READER_SHARED "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
	set(CMAKE_POSITION_INDEPENDENT_CODE ON)
	include("${READER_SHARED}/dict/dict.cmake")
	target_sources(reader_logic_jni PRIVATE dictionary_jni.cpp)
	target_link_libraries(reader_logic_jni PRIVATE reader_dict)
endif()
if(ANDROID)
	target_link_options(reader_logic_jni PRIVATE "-Wl,--no-undefined" "-Wl,-z,max-page-size=16384")
else()
	# jni.h of the JDK that runs the tests (JAVA_HOME).
	set(READER_JNI_INCLUDE "$ENV{JAVA_HOME}/include" CACHE PATH "The folder with jni.h")
	target_include_directories(reader_logic_jni SYSTEM PRIVATE "${READER_JNI_INCLUDE}"
		"${READER_JNI_INCLUDE}/linux" "${READER_JNI_INCLUDE}/darwin" "${READER_JNI_INCLUDE}/win32")
	# Each class loader of the tests has a copy of the library (NativeLogic.kt). The C++ library's
	# symbols are hidden, or the copies would share its locale tables and std::regex would crash.
	target_link_options(reader_logic_jni PRIVATE -static-libstdc++ -static-libgcc "-Wl,--exclude-libs,ALL")
endif()
