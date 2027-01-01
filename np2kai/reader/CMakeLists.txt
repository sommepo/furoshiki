# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# Neko Project II kai as a core of Furoshiki (cores/reader_core.h at the top of the repository): the
# PC-98. Its own project, apart from NP2kai's: NP2kai's libretro build (np21, the sources that
# sdl/Makefile.common and sdl/Makefile.libretro list) with the reader's files.
#
#   np2kai_libretro      NP2kai and its libretro frontend, a static library
#   reader_core_pc98     the core: that, the shared libretro host (cores/libretro) and
#                        core_library/pc98_core.cpp
#   np2kai_front         the libretro frontend alone as a library, for trials without a window
#
# Built by tools/reader/build-core.sh, build-core-android.sh and build-core-windows.sh.

cmake_minimum_required(VERSION 3.20)
project(np2kai_reader C CXX ASM)

set(READER_FORK "${CMAKE_CURRENT_SOURCE_DIR}/..")
get_filename_component(READER_FORK "${READER_FORK}" ABSOLUTE)
set(READER_SHARED "${READER_FORK}/../shared")
set(READER_CORES_DIR "${READER_FORK}/../cores")
include("${READER_SHARED}/reader.cmake")

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()

set(NP2 "${READER_FORK}")
set(LRC "${NP2}/sdl/libretro/libretro-common")
set(IA32 "${NP2}/i386c/ia32")

set(NP2_SOURCES)
foreach(name calendar keystat nevent pccore statsave timing debugsnapshot debugsub386 np2_thread np2_tickcount)
	list(APPEND NP2_SOURCES ${NP2}/${name}.c)
endforeach()
foreach(folder bios cbus codecnv common diskimage diskimage/fd embed embed/menu embed/menubase fdd font io io/pci lio
		mem sdl sound/getsnd sound/mame sound/vermouth trap vram wab i386c i386c/ia32 i386c/ia32/instructions
		i386c/ia32/instructions/fpu/softfloat3 i386c/ia32/instructions/mmx
		i386c/ia32/instructions/sse i386c/ia32/instructions/sse2 i386c/ia32/instructions/sse3
		i386c/ia32/instructions/ssse3 i386c/ia32/instructions/sse4 i386c/ia32/instructions/sse4a)
	file(GLOB found ${NP2}/${folder}/*.c)
	list(APPEND NP2_SOURCES ${found})
endforeach()
foreach(name ccd cue iso mds nrg)
	list(APPEND NP2_SOURCES ${NP2}/diskimage/cd/cdd_${name}.c)
endforeach()
foreach(name cmjasts cmndraw cmver dipswbmp hostdrv hostdrvs keydisp memdbg32 np2info softkbd unasm)
	list(APPEND NP2_SOURCES ${NP2}/generic/${name}.c)
endforeach()
foreach(name adpcmc adpcmg beepc beepg cs4231c cs4231g ct1741c ct1741g fmboard opl3 oplgenc oplgeng opngenc opngeng
		opna opntimer pcm86c pcm86g pcmmix psggenc psggeng rhythmc s98 sndcsec sound soundrom tms3631c tms3631g)
	list(APPEND NP2_SOURCES ${NP2}/sound/${name}.c)
endforeach()
foreach(name fpdummy fpemul_dosbox fpemul_dosbox2)
	list(APPEND NP2_SOURCES ${IA32}/instructions/fpu/${name}.c)
endforeach()
# SUPPORT_FMGEN is NP2kai's name for its second FM generator. Here that is ymfm (sound/opna_ymfm.cpp): fmgen's
# terms and SoftFloat 2c's do not allow them in a GPL program, and neither is in this folder.
file(GLOB found ${NP2}/sound/mamebsd/*.cpp)
list(APPEND NP2_SOURCES ${found} ${NP2}/sound/opna_ymfm.cpp ${IA32}/instructions/fpu/fpemul_softfloat3.cpp ${NP2}/sdl/libretro/libretro.c
	${NP2}/sdl/libretro/rsemaphore.c)
foreach(name compat/compat_strcasestr compat/compat_fnmatch compat/compat_getopt compat/compat_posix_string
		compat/compat_snprintf compat/compat_strl compat/compat_vscprintf compat/fopen_utf8 encodings/encoding_crc32
		encodings/encoding_utf features/features_cpu file/config_file file/config_file_userdata file/file_path
		file/file_path_io file/retro_dirent formats/libchdr/libchdr_bitstream formats/libchdr/libchdr_cdrom
		formats/libchdr/libchdr_chd formats/libchdr/libchdr_huffman lists/dir_list lists/file_list lists/string_list
		lists/vector_list rthreads/rthreads streams/chd_stream streams/file_stream streams/file_stream_transforms
		streams/interface_stream streams/memory_stream streams/stdin_stream streams/trans_stream
		streams/trans_stream_pipe string/rstrtod string/stdstring vfs/vfs_implementation)
	list(APPEND NP2_SOURCES ${LRC}/${name}.c)
endforeach()
set(READER_SOURCES
	${NP2}/reader/core/text_screen.cpp
	${NP2}/reader/core/bios_files.cpp
	${NP2}/reader/core/front.cpp
	${NP2}/reader/core/input.cpp
	${NP2}/reader/core/font_data.S
	${READER_SHARED}/library/discs.cpp
	${READER_SHARED}/library/scan_rules.cpp
	${READER_SHARED}/text/unicode.cpp)

add_library(np2kai_libretro STATIC ${NP2_SOURCES} ${READER_SOURCES})
target_include_directories(np2kai_libretro PUBLIC ${NP2} ${LRC}/include ${READER_SHARED})
foreach(folder cbus common diskimage diskimage/cd diskimage/fd embed embed/menu embed/menubase fdd font generic io mem
		sound sound/vermouth sound/mame trap vram wab sdl i386c i386c/ia32 i386c/ia32/instructions
		i386c/ia32/instructions/fpu i386c/ia32/instructions/mmx
		i386c/ia32/instructions/sse sdl/libretro)
	target_include_directories(np2kai_libretro PRIVATE ${NP2}/${folder})
endforeach()
foreach(folder array audio compat encodings features file formats libchdr lists math queues rthreads streams string
		utils vfs)
	target_include_directories(np2kai_libretro PRIVATE ${LRC}/include/${folder})
endforeach()
target_compile_definitions(np2kai_libretro PRIVATE
	__LIBRETRO__ NP2KAI_GIT_TAG="rev.22" NP2KAI_GIT_HASH="1f9d90c"
	BIOS_IO_EMULATION OSLANG_UTF8 OSLINEBREAK_CRLF SUPPORT_8BPP SUPPORT_16BPP SUPPORT_24BPP SUPPORT_32BPP
	SUPPORT_CL_GD5430 SUPPORT_CRT15KHZ SUPPORT_FAST_MEMORYCHECK SUPPORT_FMGEN SUPPORT_GPIB SUPPORT_HRTIMER
	SUPPORT_KAI_IMAGES SUPPORT_LARGE_HDD SUPPORT_NORMALDISP SUPPORT_PC9861K SUPPORT_PX SUPPORT_RESUME
	SUPPORT_RS232C_FIFO SUPPORT_S98 SUPPORT_SCSI SUPPORT_SMPU98 SUPPORT_SOFTKBD=0 SUPPORT_SOUND_SB16
	SUPPORT_STATSAVE=10 SUPPORT_UTF8 SUPPORT_V30EXT SUPPORT_V30ORIGINAL SUPPORT_VIDEOFILTER SUPPORT_VPCVHD
	SUPPORT_WAB USE_MAME USE_MAME_BSD VAEG_FIX VERMOUTH_LIB SUPPORT_DEBUGSS SUPPORT_NP2_THREAD
	SUPPORT_NP2_TICKCOUNT
	CPUCORE_IA32 IA32_PAGING_EACHSIZE IA32_REBOOT_ON_PANIC SUPPORT_CRT31KHZ SUPPORT_PC9801_119 SUPPORT_PC9821
	SUPPORT_IDEIO SUPPORT_LARGE_MEMORY SUPPORT_FPU_DOSBOX2_COMPATIBLE SUPPORT_PEGC SUPPORT_VGA_MODEX
	SUPPORT_GAMEPORT SUPPORT_IDEIO_48BIT SUPPORT_FPU_SOFTFLOAT3 SUPPORT_PCI USE_FPU USE_MMX USE_3DNOW USE_SSE
	USE_SSE2 USE_SSE3 USE_SSSE3 USE_SSE4_1 USE_SSE4_2 USE_SSE4A USE_TSC USE_FASTPAGING USE_VME SUPPORT_MEMDBG32)
set_target_properties(np2kai_libretro PROPERTIES C_STANDARD 99 C_EXTENSIONS ON CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_compile_options(np2kai_libretro PRIVATE $<$<COMPILE_LANGUAGE:C,CXX>:-w -fsigned-char -fno-strict-aliasing
	-fno-strict-overflow -fcommon> $<$<COMPILE_LANGUAGE:C>:-Wno-implicit-function-declaration
	-Wno-incompatible-pointer-types -Wno-int-conversion>)
set_source_files_properties(${NP2}/reader/core/font_data.S PROPERTIES
	COMPILE_DEFINITIONS "READER_FONT_FILE=\"${NP2}/reader/font/font.bmp\""
	OBJECT_DEPENDS "${NP2}/reader/font/font.bmp")
if(WIN32)
	target_compile_definitions(np2kai_libretro PRIVATE HAVE_SNPRINTF HAVE_VSNPRINTF __USE_MINGW_ANSI_STDIO=1)
	target_link_libraries(np2kai_libretro PUBLIC ws2_32 winmm shlwapi)
else()
	find_package(Threads REQUIRED)
	target_link_libraries(np2kai_libretro PUBLIC Threads::Threads m)
endif()

# The frontend and the tests run on Windows too: build-core-windows.sh np2kai_front np2kai_text_test np2kai_sound_test.
if(NOT ANDROID)
	add_library(np2kai_front MODULE EXCLUDE_FROM_ALL ${NP2}/reader/tests/front.cpp)
	target_include_directories(np2kai_front PRIVATE ${NP2} ${LRC}/include)
	target_link_options(np2kai_front PRIVATE -Wl,--whole-archive $<TARGET_FILE:np2kai_libretro> -Wl,--no-whole-archive $<$<NOT:$<BOOL:${WIN32}>>:-Wl,-Bsymbolic>)
	target_link_libraries(np2kai_front PRIVATE np2kai_libretro)
	set_target_properties(np2kai_front PROPERTIES PREFIX "" LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
	add_executable(np2kai_text_test EXCLUDE_FROM_ALL ${NP2}/reader/tests/text_screen_test.cpp)
	target_include_directories(np2kai_text_test PRIVATE $<TARGET_PROPERTY:np2kai_libretro,INCLUDE_DIRECTORIES>)
	target_compile_definitions(np2kai_text_test PRIVATE $<TARGET_PROPERTY:np2kai_libretro,COMPILE_DEFINITIONS>)
	target_compile_options(np2kai_text_test PRIVATE -w -fsigned-char)
	target_link_libraries(np2kai_text_test PRIVATE np2kai_libretro $<$<BOOL:${WIN32}>:-static>)
	set_target_properties(np2kai_text_test PROPERTIES CXX_STANDARD 20 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
	add_executable(np2kai_bios_test EXCLUDE_FROM_ALL ${NP2}/reader/tests/bios_files_test.cpp ${NP2}/reader/core/bios_files.cpp)
	target_include_directories(np2kai_bios_test PRIVATE ${NP2})
	target_link_libraries(np2kai_bios_test PRIVATE $<$<BOOL:${WIN32}>:-static>)
	set_target_properties(np2kai_bios_test PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
	add_executable(np2kai_sound_test EXCLUDE_FROM_ALL ${NP2}/reader/tests/sound_test.cpp)
	target_include_directories(np2kai_sound_test PRIVATE $<TARGET_PROPERTY:np2kai_libretro,INCLUDE_DIRECTORIES>)
	target_compile_definitions(np2kai_sound_test PRIVATE $<TARGET_PROPERTY:np2kai_libretro,COMPILE_DEFINITIONS>)
	target_compile_options(np2kai_sound_test PRIVATE -w -fsigned-char)
	target_link_libraries(np2kai_sound_test PRIVATE np2kai_libretro $<$<BOOL:${WIN32}>:-static>)
	set_target_properties(np2kai_sound_test PROPERTIES CXX_STANDARD 20 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
	add_executable(np2kai_sound_switch_test EXCLUDE_FROM_ALL ${NP2}/reader/tests/sound_switch_test.cpp)
	target_include_directories(np2kai_sound_switch_test PRIVATE $<TARGET_PROPERTY:np2kai_libretro,INCLUDE_DIRECTORIES>)
	target_compile_definitions(np2kai_sound_switch_test PRIVATE $<TARGET_PROPERTY:np2kai_libretro,COMPILE_DEFINITIONS>)
	target_compile_options(np2kai_sound_switch_test PRIVATE -w -fsigned-char)
	target_link_libraries(np2kai_sound_switch_test PRIVATE np2kai_libretro $<$<BOOL:${WIN32}>:-static>)
	set_target_properties(np2kai_sound_switch_test PROPERTIES CXX_STANDARD 20 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
	if(NOT WIN32)
		add_executable(np2kai_disk_test EXCLUDE_FROM_ALL ${NP2}/reader/tests/disk_test.cpp)
		target_include_directories(np2kai_disk_test PRIVATE ${READER_CORES_DIR})
		target_link_libraries(np2kai_disk_test PRIVATE ${CMAKE_DL_LIBS})
		set_target_properties(np2kai_disk_test PROPERTIES CXX_STANDARD 20 RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
	endif()
endif()

add_library(reader_core_pc98 MODULE
	core_library/pc98_core.cpp
	${READER_CORES_DIR}/libretro/libretro_core.cpp
	${READER_SHARED}/reader/core/crt.cpp)
target_include_directories(reader_core_pc98 PRIVATE ${READER_FORK} ${READER_CORES_DIR} ${READER_CORES_DIR}/libretro)
target_link_libraries(reader_core_pc98 PRIVATE np2kai_libretro)
set_target_properties(reader_core_pc98 PROPERTIES PREFIX "" CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
	LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(NOT WIN32)
	file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/exports.map" "{ global: reader_core_get; local: *; };\n")
	target_link_options(reader_core_pc98 PRIVATE "-Wl,--version-script=${CMAKE_CURRENT_BINARY_DIR}/exports.map"
		-Wl,--no-undefined -Wl,-Bsymbolic)
endif()
if(ANDROID)
	# An APK carries only libraries with a "lib" name.
	set_target_properties(reader_core_pc98 PROPERTIES PREFIX "lib")
	target_link_libraries(reader_core_pc98 PRIVATE EGL GLESv3 android log)
	target_link_options(reader_core_pc98 PRIVATE "-Wl,-z,max-page-size=16384")
elseif(NOT WIN32)
	# The picture is drawn into the program's X11 window with EGL.
	find_package(X11 REQUIRED)
	find_library(READER_EGL_LIBRARY EGL REQUIRED)
	target_include_directories(reader_core_pc98 PRIVATE ${X11_INCLUDE_DIR})
	target_link_libraries(reader_core_pc98 PRIVATE ${READER_EGL_LIBRARY} ${X11_LIBRARIES} ${CMAKE_DL_LIBS})
else()
	set_target_properties(reader_core_pc98 PROPERTIES SUFFIX ".dll")
	target_link_libraries(reader_core_pc98 PRIVATE opengl32 gdi32)
endif()
