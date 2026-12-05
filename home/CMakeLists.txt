# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.21)
project(reader-home VERSION 0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
option(HOME_TESTS "Build the tests" OFF)
# The first step of the one program (docs/one-program.md): the cores' interface
# (../cores/reader_core.h), their loader, and the shared reader engine built here with the
# program's console.h and registers.h. Not in the program yet: its tests, and a test core.
option(HOME_CORES "Build the cores' host and its tests" OFF)
# A published build (sommepo/furoshiki, ../tools/publish/): no game scripts and no character
# tables built in (the user installs scripts from the consoles' published lists), none of the
# maintainer's recorded sounds (sounds/ is private: the made ones play), and no save sync, no
# pairing and no statistics sent anywhere: the program of the private line alone has them
# (READER_NO_SAVE_SYNC, as in the forks; their sources are not in a public tree). Eden's core
# is left out of its package (tools/package-windows.sh).
option(HOME_PUBLIC "A published build: nothing private built in" OFF)
# The game scripts, their character tables and the names dictionaries built in: a dev build's, and
# a build with Eden's core (tools/build-*.sh READER_HOME_EDEN=1), which is never published.
if(HOME_PUBLIC)
	set(HOME_BUNDLE_SCRIPTS_DEFAULT OFF)
else()
	set(HOME_BUNDLE_SCRIPTS_DEFAULT ON)
endif()
option(HOME_BUNDLE_SCRIPTS "Game scripts and names dictionaries built in" ${HOME_BUNDLE_SCRIPTS_DEFAULT})
# The version the program says of itself (Settings, Furoshiki, Version) and, on Windows, in its
# file's properties: a release's number, passed by what builds it (-DFUROSHIKI_VERSION=0.2.7).
set(FUROSHIKI_VERSION "dev" CACHE STRING "The version shown in Settings and in the Windows file's properties")

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Multimedia Network)

add_library(home_core STATIC src/library.cpp src/library.h src/play_settings.cpp src/play_settings.h
	# Reading statistics shared between devices through a synced folder.
	src/shared_stats.cpp src/shared_stats.h
	# The log a user sends with a bug report (Settings, Share log).
	src/log_report.cpp src/log_report.h
	src/popup_style.cpp src/popup_style.h
	src/popup_controls.cpp src/popup_controls.h
	# The popup made by hand in its customiser, without CSS (docs/furoshiki-3.md, 15).
	src/popup_design.cpp src/popup_design.h
	src/old_settings.cpp src/old_settings.h
	src/app_folders.cpp src/app_folders.h
	src/sounds.cpp src/sounds.h
	src/look.cpp src/look.h
	src/app_icon.cpp src/app_icon.h
	src/steam_bridge.cpp src/steam_bridge.h
	# What the controller in the hand calls its buttons, by its kind (Select or View, A or ×).
	src/pad_names.cpp src/pad_names.h
	# A controller's Bluetooth address and name on Windows (pads that claim another's id told apart).
	src/pad_bluetooth.cpp src/pad_bluetooth.h
	src/addons.cpp src/addons.h
	# Lines from a source that is no core (docs/furoshiki-3.md, "Sources"): what makes them lines,
	# the WebSocket they come over, the titles read that way.
	src/line_feed.cpp src/line_feed.h
	src/line_titles.cpp src/line_titles.h
	# A title's figures on Jiten from its record: the shelf's difficulty badge and word count.
	src/jiten.cpp src/jiten.h
	# The dictionaries' setup as a file that goes between devices (the Dictionaries page's SETUP…).
	src/dictionary_setup.cpp src/dictionary_setup.h
	src/ws_client.cpp src/ws_client.h
	# A window of this computer read by OCR: the windows there are and their pictures, and the
	# OCR helper's client (Furochibi's service, at an address that is the device's setting).
	src/window_list.cpp src/window_list.h
	src/x11_windows.cpp src/x11_windows.h
	src/ocr_client.cpp src/ocr_client.h
	# A core's own picture read by OCR: when a picture is worth sending, and where its text is on the screens.
	src/ocr_gate.cpp src/ocr_gate.h
	# A game on several discs as one title (its discs found beside the one listed).
	src/discs.cpp src/discs.h
	# Hooks started by the program (docs/hooks.md): the engines' output read into threads and
	# lines, 0xDC00's Agent scripts listed and bundled, the programs running, the engines' files
	# fetched, an engine run against a process.
	src/hook_engine.cpp src/hook_engine.h
	src/hook_scripts.cpp src/hook_scripts.h
	src/hook_processes.cpp src/hook_processes.h
	src/hook_fetch.cpp src/hook_fetch.h
	src/pc_launch.cpp src/pc_launch.h
	src/hook_runner.cpp src/hook_runner.h
	# Games of the cores read by hook (docs/core-hooks.md): LunaHook's and Agent's knowledge of a
	# game on an emulator turned into a hook description the reader's engine runs.
	src/core_hooks.cpp src/core_hooks.h
	# A title's box art where none is built in: Steam's, VNDB's (docs/furoshiki-3.md, 14).
	src/art_fetch.cpp src/art_fetch.h
	# That helper installed on this computer, started when a window is read and stopped with the program.
	src/ocr_helper.cpp src/ocr_helper.h
	# The user's own services, by one pairing link (docs/pairing.md, "The other services").
	src/services.cpp src/services.h)
# A newer build of the program from the user's own Files page: the dev line's (the maintainer,
# 2026-11-21: "remove the windows/linux updater for now"), so a published build has none.
if(NOT HOME_PUBLIC)
	target_sources(home_core PRIVATE src/updater.cpp src/updater.h)
endif()
target_include_directories(home_core PUBLIC src)
target_link_libraries(home_core PUBLIC Qt6::Core Qt6::Gui Qt6::Multimedia Qt6::Network)
# The windows of an X display (Linux, src/x11_windows.*): where a game that Wine or Proton runs
# is on the screen. Without libxcb the program is built as before and follows no such window.
if(UNIX AND NOT APPLE AND NOT ANDROID)
	find_path(HOME_XCB_INCLUDE xcb/xcb.h)
	find_library(HOME_XCB_LIBRARY xcb)
	if(HOME_XCB_INCLUDE AND HOME_XCB_LIBRARY)
		target_include_directories(home_core PRIVATE "${HOME_XCB_INCLUDE}")
		target_link_libraries(home_core PRIVATE "${HOME_XCB_LIBRARY}")
		target_compile_definitions(home_core PRIVATE HOME_X11)
	else()
		message(STATUS "Furoshiki: libxcb not found, so a game's window on an X display is not followed")
	endif()
endif()
if(WIN32)
	target_link_libraries(home_core PRIVATE setupapi cfgmgr32) # pad_bluetooth.cpp
endif()
target_compile_definitions(home_core PUBLIC FUROSHIKI_VERSION="${FUROSHIKI_VERSION}")
# The icon's mark and colours (icon/icon.json; tools/icon.py makes the rest from it).
qt_add_resources(home_core "icon" PREFIX "/icon" BASE "${CMAKE_CURRENT_SOURCE_DIR}/icon" FILES icon/icon.json)
# Furoshiki's stand-in for Agent's host, put in front of Agent's own runtime in a script's bundle.
# How a console's page groups its core's settings (cores/setting_groups.json), the Android app's alike.
qt_add_resources(home_core "setting_groups" PREFIX "/cores" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../cores" FILES ../cores/setting_groups.json)
qt_add_resources(home_core "hooks" PREFIX "/hooks" BASE "${CMAKE_CURRENT_SOURCE_DIR}/hooks" FILES hooks/agent_host.js)
# The dev line's own PC game modules (../pc/<game>/hook.js, ../pc/AGENTS.md), built in as
# :/hooks/games/<game>/hook.js. A published build has none, and pc/ is not in the public tree.
if(NOT HOME_PUBLIC AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../pc")
	file(GLOB home_game_modules RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/../pc" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../pc/*/hook.js")
	if(home_game_modules)
		list(TRANSFORM home_game_modules PREPEND "../pc/" OUTPUT_VARIABLE home_game_module_files)
		qt_add_resources(home_core "games" PREFIX "/hooks/games" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../pc" FILES ${home_game_module_files})
	endif()
endif()
if(NOT HOME_PUBLIC)
	target_sources(home_core PRIVATE src/pairing.cpp src/pairing.h)
endif()

# The way in is main() itself: Qt's own entry point for Windows, which a reader app's first
# Windows package hung in, is left out. -mwindows makes it a program without a console.
add_executable(reader-home src/main.cpp src/home_window.cpp src/home_window.h
	src/dictionary_panel.cpp src/dictionary_panel.h src/conversion_box.cpp src/conversion_box.h src/scripts_panel.cpp src/scripts_panel.h
	src/look_paint.cpp src/look_paint.h
	src/steam_pad.cpp src/steam_pad.h)
target_link_libraries(reader-home PRIVATE home_core Qt6::Widgets)
# The window's themes (themes/*.json, AGENTS.md "The look and its themes") and the fonts they
# name (SIL Open Font License; fonts/OFL-*.txt): every file there, so that a theme is added
# by adding its file and its fonts.
file(GLOB HOME_FONTS CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" fonts/*.ttf fonts/*.otf)
file(GLOB HOME_THEMES CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" themes/*.json)
qt_add_resources(reader-home "fonts" PREFIX "/fonts" BASE "${CMAKE_CURRENT_SOURCE_DIR}/fonts" FILES ${HOME_FONTS})
# The menu's recorded sounds (src/sounds.cpp says which); kept out of a public tree and of a
# published build (or a public tree, which has no sounds/), where the sounds made from sine
# waves play instead.
if(NOT HOME_PUBLIC AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sounds/move.wav")
	qt_add_resources(reader-home "sounds" PREFIX "/sounds" BASE "${CMAKE_CURRENT_SOURCE_DIR}/sounds"
		FILES sounds/move.wav sounds/select.wav sounds/back.wav)
endif()
qt_add_resources(reader-home "themes" PREFIX "/themes" BASE "${CMAKE_CURRENT_SOURCE_DIR}/themes" FILES ${HOME_THEMES})
# The public box art collections' tables (../shared/art/catalogues.json, tools/art-index.py): art_fetch.cpp.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art/catalogues.json")
	qt_add_resources(reader-home "art_catalogues" PREFIX "/art" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art"
		FILES "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art/catalogues.json")
endif()
# The titles' records (../titles/*.json, docs/titles.md): the shelf says a title by its English name.
file(GLOB HOME_TITLE_RECORDS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../titles/*.json"
	"${CMAKE_CURRENT_SOURCE_DIR}/../titles/names/*.json")
if(HOME_TITLE_RECORDS)
	qt_add_resources(reader-home "title_records" PREFIX "/titles" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../titles" FILES ${HOME_TITLE_RECORDS})
endif()
# The titles' box spines, where `tools/titles.py spines` has fetched them (../titles/build/spines,
# not in Git: a dev build's own, as the names' portraits are).
file(GLOB HOME_SPINES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../titles/build/spines/*.jpg")
if(HOME_SPINES AND NOT HOME_PUBLIC)
	qt_add_resources(reader-home "spines" PREFIX "/spines" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../titles/build/spines" FILES ${HOME_SPINES})
endif()
# Their front covers, where `tools/titles.py covers` has fetched them (../titles/build/covers, not in
# Git either): the stage's and the open spine's picture where a game's app gives none.
file(GLOB HOME_COVERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../titles/build/covers/*.jpg")
if(HOME_COVERS AND NOT HOME_PUBLIC)
	qt_add_resources(reader-home "covers" PREFIX "/covers" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../titles/build/covers" FILES ${HOME_COVERS})
endif()
# The study tracker, asked what was read of each title (docs/furoshiki-3.md): the dev line's, as
# it is the maintainer's own service; it needs Qt's network module, which the cores' build has.
if(HOME_CORES AND NOT HOME_PUBLIC)
	find_package(Qt6 REQUIRED COMPONENTS Network)
	target_link_libraries(reader-home PRIVATE Qt6::Network)
	target_compile_definitions(reader-home PRIVATE HOME_TRACKER)
endif()
# Furoshiki 3's page (src/shelf_page.inc): its themes, seven values and three faces each.
file(GLOB HOME_SHELF_THEMES CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" shelf/*.json)
qt_add_resources(reader-home "shelf" PREFIX "/shelf" BASE "${CMAKE_CURRENT_SOURCE_DIR}/shelf" FILES ${HOME_SHELF_THEMES})
# The controller map's pads, inputs and actions: the Android app's too (controller_map.h).
qt_add_resources(reader-home "controllers" PREFIX "/controllers" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/controllers" FILES ../shared/controllers/controllers.json)
# SDL's mappings of controllers it has none of its own for (SDL_GameControllerDB, zlib licence;
# PPSSPP's copy): beside the program, where it is read at start (MainWindow), as in the packages.
configure_file(../ppsspp/assets/gamecontrollerdb.txt "${CMAKE_CURRENT_BINARY_DIR}/gamecontrollerdb.txt" COPYONLY)
if(HOME_PUBLIC)
	# Explain (a line by Claude Code or Furochibi's service) is the dev line's too: READER_NO_EXPLAIN.
	target_compile_definitions(home_core PUBLIC HOME_PUBLIC READER_NO_SAVE_SYNC READER_NO_EXPLAIN)
endif()
if(WIN32)
	enable_language(RC)
	# The icon and the version of the file's properties, in one resource file made here
	# (icon/furoshiki.rc.in): the four numbers Windows wants are the version's own, 0 where it has
	# none ("dev").
	set(HOME_VERSION_NUMBERS "0,0,0,0")
	if(FUROSHIKI_VERSION MATCHES "^([0-9]+)\\.([0-9]+)(\\.([0-9]+))?(\\.([0-9]+))?")
		set(HOME_VERSION_NUMBERS "${CMAKE_MATCH_1},${CMAKE_MATCH_2}")
		foreach(part "${CMAKE_MATCH_4}" "${CMAKE_MATCH_6}")
			if(part STREQUAL "")
				string(APPEND HOME_VERSION_NUMBERS ",0")
			else()
				string(APPEND HOME_VERSION_NUMBERS ",${part}")
			endif()
		endforeach()
	endif()
	set(HOME_ICON_FILE "${CMAKE_CURRENT_SOURCE_DIR}/icon/furoshiki.ico")
	configure_file(icon/furoshiki.rc.in "${CMAKE_CURRENT_BINARY_DIR}/furoshiki.rc" @ONLY)
	target_sources(reader-home PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/furoshiki.rc")
	target_link_options(reader-home PRIVATE -mwindows)
	# The Steam Controller is read from the device itself.
	target_link_libraries(reader-home PRIVATE hid setupapi)
endif()

if(WIN32)
	# Furoshiki's host for LunaHook (docs/hooks.md): beside the program, in hooks/. It loads
	# LunaTranslator's DLL, which is fetched at first use and never built or shipped here.
	add_executable(furoshiki-luna-host hook-helper/luna_host.cpp)
	target_link_options(furoshiki-luna-host PRIVATE -municode -static)
	set_target_properties(furoshiki-luna-host PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/hooks")
endif()
if(HOME_TESTS)
	# A stand-in for a game, which the hook runner's test hooks (tools/test-hooks.sh).
	enable_language(C)
	add_executable(hook-target tests/hooks/hook_target.c)
	set_target_properties(hook-target PROPERTIES ENABLE_EXPORTS ON C_VISIBILITY_PRESET default)
	# Converts fetched hook tables and scripts and counts what converts (docs/core-hooks.md).
	add_executable(core-hooks tests/core_hooks_tool.cpp)
	target_link_libraries(core-hooks PRIVATE home_core)
	add_executable(reader-home-tests tests/tests.cpp)
	target_link_libraries(reader-home-tests PRIVATE home_core)
	# The CRT picture's layers, with the shared table they are made from.
	target_sources(reader-home-tests PRIVATE src/crt_layers.cpp ../shared/reader/core/crt.cpp)
	target_include_directories(reader-home-tests PRIVATE ../shared)
	# The themes and fonts are checked where they are kept.
	target_compile_definitions(reader-home-tests PRIVATE HOME_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
	qt_add_resources(reader-home-tests "test_art_catalogues" PREFIX "/art" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art"
		FILES "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art/catalogues.json")
endif()

if(HOME_CORES)
	# The shared reader engine, from the repository's shared/ (shared/reader.cmake), which every
	# fork builds too. engine/ comes first on the include path: its reader/core/console.h and
	# registers.h are the program's, said at run time by the core. Lua, reader/core/types.h and
	# the desktop logic's CMake file are the Flycast Reader fork's (../flycast/reader), as the
	# program's reader was first built from that fork.
	get_filename_component(READER_SHARED "${CMAKE_CURRENT_SOURCE_DIR}/../shared" ABSOLUTE)
	include("${READER_SHARED}/reader.cmake")
	set(HOME_READER "${READER_SHARED}/reader")
	set(HOME_FLYCAST_READER "${CMAKE_CURRENT_SOURCE_DIR}/../flycast/reader")
	set(HOME_CORES_API "${CMAKE_CURRENT_SOURCE_DIR}/../cores")
	set(HOME_LUA_SOURCES)
	foreach(name lapi lauxlib lbaselib lcode lcorolib lctype ldebug ldo ldump lfunc lgc llex
			lmathlib lmem lobject lopcodes lparser lstate lstring lstrlib ltable ltablib ltm
			lundump lutf8lib lvm lzio)
		list(APPEND HOME_LUA_SOURCES ${HOME_FLYCAST_READER}/lua/${name}.c)
	endforeach()
	# Lua is built as C++, as in the forks: its errors unwind as exceptions.
	set_source_files_properties(${HOME_LUA_SOURCES} PROPERTIES LANGUAGE CXX)
	add_library(home_lua STATIC ${HOME_LUA_SOURCES})
	target_include_directories(home_lua SYSTEM PUBLIC ${HOME_FLYCAST_READER}/lua)
	target_compile_options(home_lua PRIVATE -w)
	add_library(home_engine STATIC
		${HOME_READER}/core/audio_tap.cpp
		${HOME_READER}/core/crt.cpp
		${HOME_READER}/core/engine.cpp
		${HOME_READER}/core/input_filter.cpp
		${HOME_READER}/core/lua_api.cpp
		${HOME_READER}/core/next_choice.cpp
		${HOME_READER}/core/text_codec.cpp
		engine/reader/core/console.h
		engine/reader/core/registers.h)
	target_include_directories(home_engine PUBLIC
		${CMAKE_CURRENT_SOURCE_DIR}/engine ${HOME_CORES_API} ${HOME_READER}/.. ${HOME_FLYCAST_READER}/..)
	target_link_libraries(home_engine PUBLIC home_lua)
	set_target_properties(home_engine home_lua PROPERTIES POSITION_INDEPENDENT_CODE ON)

	add_library(home_cores STATIC src/core_library.cpp src/core_library.h src/core_session.cpp src/core_session.h)
	target_include_directories(home_cores PUBLIC src)
	target_link_libraries(home_cores PUBLIC home_engine Qt6::Core)

	# A core of a made-up console, as a real one is built: a module of its own, everything in
	# it hidden but reader_core_get.
	add_library(reader_core_test MODULE ../cores/test/test_core.cpp)
	target_include_directories(reader_core_test PRIVATE ${HOME_CORES_API})
	set_target_properties(reader_core_test PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden
		VISIBILITY_INLINES_HIDDEN ON)
	find_package(Threads REQUIRED)
	target_link_libraries(reader_core_test PRIVATE Threads::Threads)

	# The reader's desktop logic and windows, the shared ones (shared/reader/desktop and qt),
	# with the program's own host (src/reader_host.cpp, src/reader_emu.cpp) and its own
	# engine/reader/qt/host.h, install.h and reader_look.* first on the include path: the
	# reader over the game a core plays in the program's window (src/main_window.cpp).
	# On Windows there is no zlib for the dictionaries' zip files (QuaZip) to be found: one is
	# built here, which reader/desktop takes as an emulator's own (zlibstatic).
	if(WIN32)
		include(FetchContent)
		FetchContent_Declare(home_zlib
			URL https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
			URL_HASH SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
			EXCLUDE_FROM_ALL)
		FetchContent_MakeAvailable(home_zlib)
	endif()
	add_subdirectory(${HOME_FLYCAST_READER}/desktop ${CMAKE_CURRENT_BINARY_DIR}/reader_desktop)
	# The hooks' scripts come as a zip, unpacked by the program (src/hook_fetch.cpp) with the
	# reader's QuaZip: Windows' tar could not take their names that are not ASCII.
	target_link_libraries(home_core PRIVATE QuaZip::QuaZip)
	target_compile_definitions(home_core PRIVATE HOME_QUAZIP=1)
	if(TARGET zlibstatic)
		# QuaZip's headers include zlib's, whose zconf.h Windows' own build makes (as for save sync).
		get_target_property(HOME_CORE_ZLIB_SOURCE zlibstatic SOURCE_DIR)
		get_target_property(HOME_CORE_ZLIB_BINARY zlibstatic BINARY_DIR)
		target_include_directories(home_core PRIVATE "${HOME_CORE_ZLIB_SOURCE}" "${HOME_CORE_ZLIB_BINARY}")
	endif()
	target_include_directories(reader_desktop BEFORE PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/engine
		${HOME_READER}/.. ${HOME_FLYCAST_READER}/..)
	find_package(Qt6 REQUIRED COMPONENTS Network)
	# SDL 2: the controllers (main_window.cpp), and the Steam Controller's gamepad, which the
	# reader's bridge makes through SDL's virtual joystick (reader_steam.cpp).
	find_package(SDL2 REQUIRED)
	set(HOME_READER_QT)
	foreach(name audio_prompt lookup_flow lookup_popup popup_web reader_control reader_controller
			reader_crt_frame reader_crt_page reader_cursor reader_dialogs reader_games reader_link
			reader_media reader_overlay reader_pad reader_session reader_steam)
		list(APPEND HOME_READER_QT ${HOME_READER}/qt/${name}.cpp ${HOME_READER}/qt/${name}.h)
	endforeach()
	# Save sync (shared/reader/save_sync): a console host for each console whose core tells its
	# save moments, behind the program's SaveSync::Host (engine/reader/save_sync/host.h,
	# src/save_sync_host.cpp); httplib, nlohmann's JSON and the SHA-256 are the Flycast fork's
	# (flycast/reader/ext). A client of the maintainer's service: never in a published build.
	if(NOT HOME_PUBLIC)
	set(HOME_SAVE_SYNC)
	foreach(name archive console_host engine naming_3ds naming_dreamcast naming_ps1 naming_ps2
			naming_psp naming_switch naming_vita remote store)
		list(APPEND HOME_SAVE_SYNC ${HOME_READER}/save_sync/${name}.cpp ${HOME_READER}/save_sync/${name}.h)
	endforeach()
	add_library(home_save_sync STATIC ${HOME_SAVE_SYNC} ${HOME_FLYCAST_READER}/ext/sha256/sha256.cpp
		engine/reader/save_sync/host.h src/save_sync_host.cpp)
	target_include_directories(home_save_sync BEFORE PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/engine)
	target_include_directories(home_save_sync PUBLIC ${HOME_READER}/.. ${HOME_FLYCAST_READER}/..)
	target_include_directories(home_save_sync SYSTEM PRIVATE ${HOME_FLYCAST_READER}/ext/reader-httplib
		${HOME_FLYCAST_READER}/ext/reader-json)
	if(TARGET zlibstatic)
		get_target_property(HOME_ZLIB_SOURCE zlibstatic SOURCE_DIR)
		get_target_property(HOME_ZLIB_BINARY zlibstatic BINARY_DIR)
		target_include_directories(home_save_sync PRIVATE "${HOME_ZLIB_SOURCE}" "${HOME_ZLIB_BINARY}")
		target_link_libraries(home_save_sync PRIVATE zlibstatic)
	else()
		find_package(ZLIB REQUIRED)
		target_link_libraries(home_save_sync PRIVATE ZLIB::ZLIB)
	endif()
	if(WIN32)
		target_link_libraries(home_save_sync PRIVATE ws2_32)
	endif()
	target_compile_options(home_save_sync PRIVATE -fexceptions)
	endif()

	add_library(home_reader STATIC ${HOME_READER_QT}
		engine/reader/core/emulator.h engine/reader/qt/host.h engine/reader/qt/install.h
		engine/reader/qt/reader_look.cpp engine/reader/qt/reader_look.h
		src/reader_emu.cpp src/reader_host.cpp)
	target_include_directories(home_reader PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/engine ${HOME_READER}/..
		${HOME_FLYCAST_READER}/..)
	target_link_libraries(home_reader PUBLIC home_cores home_core reader_desktop Qt6::Widgets
		Qt6::Network SDL2::SDL2)
	if(NOT HOME_PUBLIC)
		target_sources(home_reader PRIVATE ${HOME_READER}/qt/save_sync_dialog.cpp ${HOME_READER}/qt/save_sync_dialog.h)
		target_link_libraries(home_reader PUBLIC home_save_sync)
	endif()
	# Home::SteamPad already reads Valve's Steam Controller on Windows; disabling the reader
	# bridge's HID scanner prevents both from opening the same controller and doubling inputs.
	target_compile_definitions(home_reader PRIVATE READER_SDL_MAJOR=2 READER_NO_STEAM_BRIDGE=1)
	if(WIN32)
		target_link_libraries(home_reader PRIVATE hid setupapi)
	endif()
	# The dictionary popup's page (../shared/popup, tools/popup.py) in a web engine: on Windows
	# the system's WebView2 (its SDK's header, and WebView2Loader.dll beside the program, which
	# finds the installed engine); on Linux Qt WebEngine, where the Qt this is built with has it
	# (the official Qt's; the toolchain's usual Qt has none). Without one the popup draws itself.
	if(WIN32)
		include(FetchContent)
		FetchContent_Declare(home_webview2
			URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2903.40
			URL_HASH SHA256=ef128016dd1e51c59178c827ed5b8aa3322c57afa8675d930f8109505542ad74
			DOWNLOAD_NAME webview2.zip
			EXCLUDE_FROM_ALL)
		FetchContent_MakeAvailable(home_webview2)
		target_sources(home_reader PRIVATE ${HOME_READER}/qt/popup_web_view2.cpp)
		# The SDK's header names EventToken.h as Windows' SDK spells it; MinGW's is eventtoken.h,
		# and a cross-build's file names are case-sensitive.
		file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/webview2-shim/EventToken.h "#include <eventtoken.h>\n")
		target_include_directories(home_reader SYSTEM PRIVATE ${home_webview2_SOURCE_DIR}/build/native/include
			${CMAKE_CURRENT_BINARY_DIR}/webview2-shim)
		target_compile_definitions(home_reader PRIVATE READER_WEB_VIEW2)
		target_link_libraries(home_reader PRIVATE ole32)
		add_custom_command(TARGET reader-home POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
			${home_webview2_SOURCE_DIR}/build/native/x64/WebView2Loader.dll $<TARGET_FILE_DIR:reader-home>)
	else()
		find_package(Qt6 QUIET COMPONENTS WebEngineWidgets)
		if(TARGET Qt6::WebEngineWidgets)
			target_sources(home_reader PRIVATE ${HOME_READER}/qt/popup_web_engine.cpp)
			target_compile_definitions(home_reader PRIVATE READER_WEB_ENGINE)
			target_link_libraries(home_reader PRIVATE Qt6::WebEngineWidgets)
			message(STATUS "Furoshiki: the popup page in Qt WebEngine")
		else()
			message(STATUS "Furoshiki: no Qt WebEngine in this Qt; the popup draws itself")
		endif()
	endif()
	# The game scripts of the consoles the program has a core for, under the names the reader
	# looks for them by (ReaderBridge, ":/reader/profiles/<ID>.lua"); a glyph table made from
	# a game's font (<ID>.charset) where the fork's private-data.sh put one beside them. None
	# in a published build: there the user installs them from the consoles' published lists.
	set(HOME_BUNDLED_PROFILES)
	if(HOME_BUNDLE_SCRIPTS)
		set(HOME_BUNDLED_PROFILES station/reader/profiles flycast/reader/profiles ppsspp/assets/reader/profiles
			azahar/src/android/app/src/main/assets/reader/profiles pcsx2/reader/profiles
			eden/src/android/app/src/main/assets/reader/profiles vita3k/reader/profiles)
	endif()
	foreach(fork_profiles IN LISTS HOME_BUNDLED_PROFILES)
		string(REGEX REPLACE "/.*" "" fork "${fork_profiles}")
		set(HOME_PROFILE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../${fork_profiles}")
		file(GLOB HOME_PROFILE_FILES CONFIGURE_DEPENDS "${HOME_PROFILE_DIR}/*")
		list(FILTER HOME_PROFILE_FILES EXCLUDE REGEX "/(README[^/]*|index\\.json|names-[^/]*\\.zip)$")
		if(HOME_PROFILE_FILES)
			qt_add_resources(home_reader "profiles_${fork}" PREFIX "/reader/profiles" BASE "${HOME_PROFILE_DIR}"
				FILES ${HOME_PROFILE_FILES})
		endif()
	endforeach()

	# The games' names dictionaries (tools/titles.py: docs/titles.md), made from titles/ as the
	# build is configured (again when a title's files change), under the folder ReaderSession
	# installs them from as a game starts (":/reader/names/names-<title>.zip"). None in a
	# published build: there each comes with its game's script from the published list.
	if(HOME_BUNDLE_SCRIPTS)
		find_package(Python3 COMPONENTS Interpreter QUIET)
		set(HOME_TITLES "${CMAKE_CURRENT_SOURCE_DIR}/../titles")
		file(GLOB HOME_TITLE_FILES CONFIGURE_DEPENDS "${HOME_TITLES}/*.json" "${HOME_TITLES}/names/*.json"
			"${HOME_TITLES}/notes/*.json")
		set(HOME_NAMES_DIR "${CMAKE_CURRENT_BINARY_DIR}/names")
		if(Python3_Interpreter_FOUND AND HOME_TITLE_FILES)
			file(REMOVE_RECURSE "${HOME_NAMES_DIR}")
			execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../tools/titles.py"
				build --quiet --out "${HOME_NAMES_DIR}" RESULT_VARIABLE HOME_NAMES_MADE)
			set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${HOME_TITLE_FILES}
				"${CMAKE_CURRENT_SOURCE_DIR}/../tools/titles.py")
			file(GLOB HOME_NAMES_FILES "${HOME_NAMES_DIR}/names-*.zip")
			if(HOME_NAMES_MADE EQUAL 0 AND HOME_NAMES_FILES)
				qt_add_resources(home_reader "names" PREFIX "/reader/names" BASE "${HOME_NAMES_DIR}"
					FILES ${HOME_NAMES_FILES})
				list(LENGTH HOME_NAMES_FILES HOME_NAMES_COUNT)
				message(STATUS "Furoshiki: names dictionaries bundled: ${HOME_NAMES_COUNT}")
			else()
				message(WARNING "Furoshiki: tools/titles.py build made no names dictionaries")
			endif()
		endif()
	endif()

	target_sources(reader-home PRIVATE src/main_window.cpp src/main_window.h src/anki_box.cpp src/anki_box.h src/dictionary_shelf.cpp src/dictionary_shelf.h src/script_shelf.cpp src/script_shelf.h src/crt_layers.cpp src/crt_layers.h
		src/settings_window.cpp src/settings_window.h src/settings_pages.cpp src/settings_crt.cpp
		src/reader_rows.cpp src/reader_rows.h
		src/line_source.cpp src/line_source.h src/text_strip.cpp src/text_strip.h src/companion_window.cpp src/companion_window.h
		src/ocr_source.cpp src/ocr_source.h src/core_ocr.cpp src/core_ocr.h src/ocr_overlay.cpp src/ocr_overlay.h src/global_key.cpp src/global_key.h src/choice_picker.cpp src/choice_picker.h src/game_overlays.cpp src/game_overlays.h src/controller_map.cpp src/controller_map.h src/controller_screen.cpp src/controller_screen.h
		src/pad_setup.cpp src/pad_setup.h
		src/pad_shortcuts.cpp src/pad_shortcuts.h
		src/hook_source.cpp src/hook_source.h
		src/pc_keys.cpp src/pc_keys.h
		# The computer's sound for those titles' cards, without OBS (Windows' WASAPI loopback).
		src/loopback_audio.cpp src/loopback_audio.h)
	target_link_libraries(reader-home PRIVATE home_reader)
	target_compile_definitions(reader-home PRIVATE HOME_CORES)
	# Send feedback, one of the maintainer's own links, and the playthrough guides, which come with
	# save sync's pairing: never in a published build.
	if(NOT HOME_PUBLIC)
		target_sources(reader-home PRIVATE src/feedback_dialog.cpp src/feedback_dialog.h src/guide_window.cpp src/guide_window.h)
		set_source_files_properties(src/feedback_dialog.cpp PROPERTIES COMPILE_DEFINITIONS HOME_BUILD="${PROJECT_VERSION}")
	endif()

	add_executable(reader-home-cores-tests tests/cores_test.cpp
		# The controller map's bindings and the setup's shortcuts, with the map's data.
		src/controller_map.cpp src/controller_map.h src/pad_shortcuts.cpp src/pad_shortcuts.h)
	qt_add_resources(reader-home-cores-tests "controllers" PREFIX "/controllers" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/controllers" FILES ../shared/controllers/controllers.json)
	# reader_desktop: the walk from word to word of reading with a controller (screen_text.h).
	target_link_libraries(reader-home-cores-tests PRIVATE home_cores reader_desktop)
	target_compile_definitions(reader-home-cores-tests PRIVATE HOME_TEST_CORE="$<TARGET_FILE:reader_core_test>")
	# Every core's own settings are to have a group on the pages.
	target_compile_definitions(reader-home-cores-tests PRIVATE HOME_SETTING_GROUPS="${CMAKE_CURRENT_SOURCE_DIR}/../cores/setting_groups.json")
	add_dependencies(reader-home-cores-tests reader_core_test)
endif()
