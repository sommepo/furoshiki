# SPDX-FileCopyrightText: Furoshiki contributors
# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.21)
project(reader-home VERSION 0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
option(HOME_TESTS "Build the tests" OFF)
# Build the core interface (../cores/reader_core.h), core loader, shared reader engine,
# desktop reader UI, and core host tests.
option(HOME_CORES "Build the cores' host and its tests" OFF)
# Published build (sommepo/furoshiki, ../tools/publish/): omits bundled game scripts and
# character tables (installed from published script lists instead), private recorded menu
# sounds (falls back to synthesized tones), save sync, pairing, and telemetry
# (READER_NO_SAVE_SYNC). Eden's core is excluded from public packages (tools/package-windows.sh).
option(HOME_PUBLIC "A published build: nothing private built in" OFF)
# Bundle game scripts, character tables, and names dictionaries into the binary (enabled by
# default in dev builds and local Eden builds, disabled in public builds).
if(HOME_PUBLIC)
	set(HOME_BUNDLE_SCRIPTS_DEFAULT OFF)
else()
	set(HOME_BUNDLE_SCRIPTS_DEFAULT ON)
endif()
option(HOME_BUNDLE_SCRIPTS "Game scripts and names dictionaries built in" ${HOME_BUNDLE_SCRIPTS_DEFAULT})
# Version string displayed in Settings and embedded in Windows file properties (pass
# -DFUROSHIKI_VERSION=<semver> for release builds).
set(FUROSHIKI_VERSION "dev" CACHE STRING "The version shown in Settings and in the Windows file's properties")

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Multimedia Network)

add_library(home_core STATIC src/library.cpp src/library.h
	# An edition of the program (edition.json beside it), reading mode, gamelist.xml
	src/edition.cpp src/edition.h src/play_settings.cpp src/play_settings.h
	# Reading statistics shared between devices through a synced folder.
	src/shared_stats.cpp src/shared_stats.h
	# Diagnostic log export for bug reports (Settings -> Share log).
	src/log_report.cpp src/log_report.h
	src/popup_style.cpp src/popup_style.h
	src/popup_controls.cpp src/popup_controls.h
	# Visual popup customiser configuration without raw CSS.
	src/popup_design.cpp src/popup_design.h src/popup_custom.cpp src/popup_custom.h
	src/old_settings.cpp src/old_settings.h
	src/app_folders.cpp src/app_folders.h
	src/sounds.cpp src/sounds.h
	src/look.cpp src/look.h
	src/app_icon.cpp src/app_icon.h
	# Controller button labels by hardware family (for example, Select vs. View, A vs. ×).
	src/pad_names.cpp src/pad_names.h
	# Bluetooth address and device name lookup on Windows to distinguish controllers sharing a USB ID.
	src/pad_bluetooth.cpp src/pad_bluetooth.h
	src/addons.cpp src/addons.h
	# Non-core text sources: line framing, WebSocket feed, and title tracking.
	src/line_feed.cpp src/line_feed.h
	src/line_titles.cpp src/line_titles.h
	# Jiten metadata lookup for shelf difficulty badges and word counts.
	src/jiten.cpp src/jiten.h
	# Portable dictionary configuration import/export (Dictionaries page SETUP action).
	src/dictionary_setup.cpp src/dictionary_setup.h
	src/ws_client.cpp src/ws_client.h
	# The search on the settings pages.
	src/setting_search.cpp src/setting_search.h
	# Desktop window OCR: window enumeration, capture, and client for the configured Furochibi OCR service.
	src/window_list.cpp src/window_list.h
	src/x11_windows.cpp src/x11_windows.h
	src/ocr_client.cpp src/ocr_client.h src/ocr_local.cpp src/ocr_local.h src/ocr_engines.cpp src/ocr_engines.h
	# Core frame OCR gating: frame-change detection and per-screen text region selection.
	src/ocr_gate.cpp src/ocr_gate.h
	# Managed text hooks: output parsing into threads/lines, bundled 0xDC00 Agent
	# scripts, process discovery, engine downloads, game launching, and hook process management.
	src/hook_engine.cpp src/hook_engine.h
	src/hook_scripts.cpp src/hook_scripts.h
	src/hook_processes.cpp src/hook_processes.h
	src/hook_fetch.cpp src/hook_fetch.h src/unpack.cpp src/unpack.h
	src/pc_launch.cpp src/pc_launch.h
	src/hook_runner.cpp src/hook_runner.h
	# Emulator core hooks (docs/core-hooks.md): converts LunaHook and Agent definitions into
	# hook descriptors for the reader engine.
	src/core_hooks.cpp src/core_hooks.h
	# Remote box art fetching from Steam and VNDB when no local art exists.
	src/art_fetch.cpp src/art_fetch.h src/preview_shots.cpp src/preview_shots.h
	# Where OCR runs: an engine built in, or an OCR service on another machine.
	src/ocr_service.cpp src/ocr_service.h
	# A newer published release, looked for once a day.
	src/release_notice.cpp src/release_notice.h
	# Paired self-hosted services configured from a single pairing link.
	src/services.cpp src/services.h)
# Desktop self-updater backed by the private Files server; included only in dev builds,
# omitted from published builds.
if(NOT HOME_PUBLIC)
	target_sources(home_core PRIVATE src/updater.cpp src/updater.h)
endif()
target_include_directories(home_core PUBLIC src ../shared)
target_link_libraries(home_core PUBLIC Qt6::Core Qt6::Gui Qt6::Multimedia Qt6::Network)
# The rules shared with the Android app, without Qt (shared/logic.cmake).
include("${CMAKE_CURRENT_SOURCE_DIR}/../shared/logic.cmake")
target_link_libraries(home_core PUBLIC reader_logic)
# OCR on this computer (shared/ocr): meikiocr over ONNX Runtime loaded at run time, the cleaner and
# the change detector; the engines a user can download are listed in shared/ocr/engines.json.
include("${CMAKE_CURRENT_SOURCE_DIR}/../shared/ocr/ocr.cmake")
target_link_libraries(home_core PUBLIC reader_ocr)
qt_add_resources(home_core "ocr_engines" PREFIX "/ocr" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/ocr" FILES ../shared/ocr/engines.json)
# X11 window tracking on Linux (src/x11_windows.*) for Wine/Proton game windows; optional
# when libxcb is unavailable.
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
# App icon geometry and colours (icon/icon.json; tools/icon.py generates derived assets).
# The other words a setting is found by, shared with the Android app.
qt_add_resources(home_core "search_words" PREFIX "/settings" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/settings" FILES ../shared/settings/search_words.json)
qt_add_resources(home_core "icon" PREFIX "/icon" BASE "${CMAKE_CURRENT_SOURCE_DIR}/icon" FILES icon/icon.json)
# Core setting groups shared with the Android app (cores/setting_groups.json) and the
# Agent host shim (hooks/agent_host.js) prepended to bundled hook scripts.
qt_add_resources(home_core "setting_groups" PREFIX "/cores" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../cores" FILES ../cores/setting_groups.json)
qt_add_resources(home_core "hooks" PREFIX "/hooks" BASE "${CMAKE_CURRENT_SOURCE_DIR}/hooks" FILES hooks/agent_host.js)
if(NOT HOME_PUBLIC)
	target_sources(home_core PRIVATE src/pairing.cpp src/pairing.h)
endif()

# Use standard main() directly rather than Qt's Windows entry point (which previously hung on
# startup); -mwindows suppresses the console window on Windows.
add_executable(reader-home src/window_sizing.cpp src/window_sizing.h src/main.cpp src/home_window.cpp src/home_window.h
	src/box_art_box.cpp src/box_art_box.h src/dictionary_panel.cpp src/dictionary_panel.h src/scripts_panel.cpp src/scripts_panel.h
	src/cores_panel.cpp src/cores_panel.h src/core_shelf.h src/saves_panel.cpp src/saves_panel.h src/ocr_panel.cpp src/ocr_panel.h
	src/ask_card.cpp src/ask_card.h src/look_paint.cpp src/look_paint.h src/paint_util.h src/page_theme.h
	src/steam_pad.cpp src/steam_pad.h)
target_link_libraries(reader-home PRIVATE home_core Qt6::Widgets)
# Settings › Saves reads the consoles' folders through the shared index (saves_panel.cpp).
include("${CMAKE_CURRENT_SOURCE_DIR}/../shared/saves/saves.cmake")
target_link_libraries(reader-home PRIVATE reader_saves)
# Embed all UI themes (themes/*.json) and bundled fonts (SIL Open Font License; fonts/OFL-*.txt)
# automatically so new themes require no CMake changes.
file(GLOB HOME_FONTS CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" fonts/*.ttf fonts/*.otf)
file(GLOB HOME_THEMES CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" themes/*.json)
qt_add_resources(reader-home "fonts" PREFIX "/fonts" BASE "${CMAKE_CURRENT_SOURCE_DIR}/fonts" FILES ${HOME_FONTS})
# Embed the recorded menu sounds (sounds/, see src/sounds.cpp) when present, in every build;
# without them the sounds are synthesized tones.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sounds/move.wav")
	qt_add_resources(reader-home "sounds" PREFIX "/sounds" BASE "${CMAKE_CURRENT_SOURCE_DIR}/sounds"
		FILES sounds/move.wav sounds/select.wav sounds/back.wav)
endif()
qt_add_resources(reader-home "themes" PREFIX "/themes" BASE "${CMAKE_CURRENT_SOURCE_DIR}/themes" FILES ${HOME_THEMES})
# Public box art catalogue index (../shared/art/catalogues.json, generated by tools/art-index.py) for art_fetch.cpp.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art/catalogues.json")
	qt_add_resources(reader-home "art_catalogues" PREFIX "/art" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art"
		FILES "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art/catalogues.json")
endif()
# The CRT filter preview's platforms and first pictures (../shared/art/preview.json) for preview_shots.cpp.
qt_add_resources(home_core "art_preview" PREFIX "/art" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art" FILES ../shared/art/preview.json)
# Title metadata records (../titles/*.json, docs/titles.md) used to display English titles on the shelf.
file(GLOB HOME_TITLE_RECORDS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../titles/*.json"
	"${CMAKE_CURRENT_SOURCE_DIR}/../titles/names/*.json"
	"${CMAKE_CURRENT_SOURCE_DIR}/../titles/summaries-ja/*.json")
if(NOT HOME_PUBLIC)
	file(GLOB HOME_DEV_SUMMARIES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../titles/summaries/*.json")
	list(APPEND HOME_TITLE_RECORDS ${HOME_DEV_SUMMARIES})
endif()
if(HOME_TITLE_RECORDS)
	qt_add_resources(reader-home "title_records" PREFIX "/titles" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../titles" FILES ${HOME_TITLE_RECORDS})
endif()
# Box spine artwork fetched by tools/titles.py spines (../titles/build/spines, untracked; dev builds only).
file(GLOB HOME_SPINES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../titles/build/spines/*.jpg")
if(HOME_SPINES AND NOT HOME_PUBLIC)
	qt_add_resources(reader-home "spines" PREFIX "/spines" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../titles/build/spines" FILES ${HOME_SPINES})
endif()
# Front cover artwork fetched by tools/titles.py covers (../titles/build/covers, untracked; dev builds only),
# used as fallback cover art.
file(GLOB HOME_COVERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../titles/build/covers/*.jpg")
if(HOME_COVERS AND NOT HOME_PUBLIC)
	qt_add_resources(reader-home "covers" PREFIX "/covers" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../titles/build/covers" FILES ${HOME_COVERS})
endif()
# Reading progress tracker client; dev-only because it talks to a
# private self-hosted service. Requires Qt6::Network and core support.
if(HOME_CORES AND NOT HOME_PUBLIC)
	find_package(Qt6 REQUIRED COMPONENTS Network)
	target_link_libraries(reader-home PRIVATE Qt6::Network)
	target_compile_definitions(reader-home PRIVATE HOME_TRACKER)
endif()
# Shelf page themes (src/shelf_page.inc, shelf/*.json).
file(GLOB HOME_SHELF_THEMES CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" shelf/*.json)
qt_add_resources(reader-home "shelf" PREFIX "/shelf" BASE "${CMAKE_CURRENT_SOURCE_DIR}/shelf" FILES ${HOME_SHELF_THEMES})
# Controller button mappings shared with the Android app (controller_map.h).
qt_add_resources(reader-home "controllers" PREFIX "/controllers" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/controllers" FILES ../shared/controllers/controllers.json)
# Bundle SDL_GameControllerDB (zlib licence, copied from PPSSPP) beside the executable for MainWindow to load at startup.
configure_file(../ppsspp/assets/gamecontrollerdb.txt "${CMAKE_CURRENT_BINARY_DIR}/gamecontrollerdb.txt" COPYONLY)
if(HOME_PUBLIC)
	# Line explanation, save sync, and the text server are dev-only.
	target_compile_definitions(home_core PUBLIC HOME_PUBLIC READER_NO_SAVE_SYNC READER_NO_TEXT_SERVER READER_NO_EXPLAIN)
endif()
if(WIN32)
	enable_language(RC)
	# Generate the Windows resource file (icon/furoshiki.rc.in) containing the app icon and
	# four-part numeric version (defaulting to 0,0,0,0 for non-numeric versions like "dev").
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
	# Direct HID access for the Steam Controller.
	target_link_libraries(reader-home PRIVATE hid setupapi)
endif()

if(WIN32)
	# Host process for LunaHook, placed in hooks/ beside the main executable.
	# Loads LunaTranslator's DLL at runtime (downloaded on first use, never built or shipped here).
	add_executable(furoshiki-luna-host hook-helper/luna_host.cpp)
	target_link_options(furoshiki-luna-host PRIVATE -municode -static)
	set_target_properties(furoshiki-luna-host PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/hooks")
endif()
if(HOME_TESTS)
	# Minimal target executable used by the hook runner tests (tools/test-hooks.sh).
	enable_language(C)
	add_executable(hook-target tests/hooks/hook_target.c)
	set_target_properties(hook-target PROPERTIES ENABLE_EXPORTS ON C_VISIBILITY_PRESET default)
	# CLI utility to convert and validate fetched hook tables and scripts (docs/core-hooks.md).
	add_executable(core-hooks tests/core_hooks_tool.cpp)
	target_link_libraries(core-hooks PRIVATE home_core)
	add_executable(reader-home-tests tests/tests.cpp)
	add_executable(reader-window-tests tests/window_sizing_test.cpp src/window_sizing.cpp)
	target_link_libraries(reader-window-tests PRIVATE home_core Qt6::Widgets)
	target_link_libraries(reader-home-tests PRIVATE home_core)
	# CRT shader layer pipeline and shared preset table.
	target_sources(reader-home-tests PRIVATE src/crt_layers.cpp ../shared/reader/core/crt.cpp ../shared/reader/qt/reader_link.cpp)
	target_include_directories(reader-home-tests PRIVATE ../shared)
	# Locate source themes and fonts directly during tests.
	target_compile_definitions(reader-home-tests PRIVATE HOME_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
	qt_add_resources(reader-home-tests "test_art_catalogues" PREFIX "/art" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art"
		FILES "${CMAKE_CURRENT_SOURCE_DIR}/../shared/art/catalogues.json")
endif()

if(HOME_CORES)
	# Shared reader engine from ../shared (shared/reader.cmake). engine/ is placed first on
	# the include path to provide the dynamic core console.h and registers.h headers. Lua,
	# reader/core/types.h, and the desktop reader CMake file are reused from ../flycast/reader.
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
	# Compile Lua as C++ so Lua errors unwind cleanly via C++ exceptions.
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
		${HOME_READER}/core/recording.cpp
		${HOME_READER}/core/text_codec.cpp
		engine/reader/core/console.h
		engine/reader/core/registers.h)
	target_include_directories(home_engine PUBLIC
		${CMAKE_CURRENT_SOURCE_DIR}/engine ${HOME_CORES_API} ${HOME_READER}/.. ${HOME_FLYCAST_READER}/..)
	target_link_libraries(home_engine PUBLIC home_lua)
	set_target_properties(home_engine home_lua PROPERTIES POSITION_INDEPENDENT_CODE ON)

	add_library(home_cores STATIC src/core_library.cpp src/core_library.h src/core_session.cpp src/core_session.h
		# core.json: a core's description, and the cores found without loading them (docs/cores.md).
		src/core_json.cpp src/core_json.h src/core_manifest.cpp src/core_manifest.h
		# Cores installed, updated, rolled back and removed (docs/cores.md, "Safe installs").
		src/core_store.cpp src/core_store.h)
	target_include_directories(home_cores PUBLIC src)
	target_link_libraries(home_cores PUBLIC home_engine home_core reader_saves Qt6::Core)

	# Synthetic test core module exporting only reader_core_get, matching production core visibility.
	add_library(reader_core_test MODULE ../cores/test/test_core.cpp)
	target_include_directories(reader_core_test PRIVATE ${HOME_CORES_API})
	set_target_properties(reader_core_test PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden
		VISIBILITY_INLINES_HIDDEN ON)
	find_package(Threads REQUIRED)
	target_link_libraries(reader_core_test PRIVATE Threads::Threads)

	# Shared desktop reader logic and Qt UI (shared/reader/desktop and qt) paired with
	# Furoshiki's host adapters (src/reader_host.cpp, src/reader_emu.cpp) and header overrides
	# in engine/reader/qt/. On Windows, fetch and build zlibstatic for QuaZip dictionary archives.
	if(WIN32)
		include(FetchContent)
		FetchContent_Declare(home_zlib
			URL https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
			URL_HASH SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
			EXCLUDE_FROM_ALL)
		FetchContent_MakeAvailable(home_zlib)
	endif()
	add_subdirectory(${HOME_FLYCAST_READER}/desktop ${CMAKE_CURRENT_BINARY_DIR}/reader_desktop)
	# A game file's console and ID without a core (shared/identify), after reader_desktop, which
	# brings Windows' zlibstatic.
	include("${READER_SHARED}/identify/identify.cmake")
	# A Qt whose Core needs the shared zstd (the official Qt that has WebEngine): the program takes
	# zstd from that library too. The static zstd above is left out of what the program exports,
	# so Qt's own calls into zstd could not be linked to it.
	if(UNIX AND NOT APPLE AND TARGET Qt6::Core)
		get_target_property(HOME_QT_CORE_FILE Qt6::Core LOCATION)
		if(HOME_QT_CORE_FILE AND EXISTS "${HOME_QT_CORE_FILE}")
			file(STRINGS "${HOME_QT_CORE_FILE}" HOME_QT_CORE_ZSTD REGEX "^libzstd\\.so\\.1$" LIMIT_COUNT 1)
			if(HOME_QT_CORE_ZSTD)
				find_library(HOME_ZSTD_SHARED NAMES libzstd.so.1 HINTS "$ENV{HOME}/.local/share/station-reader/deps/lib")
				if(HOME_ZSTD_SHARED)
					target_link_libraries(home_cores PUBLIC "${HOME_ZSTD_SHARED}")
					message(STATUS "Furoshiki: zstd from ${HOME_ZSTD_SHARED}, as Qt's own")
				endif()
			endif()
		endif()
	endif()
	target_link_libraries(home_cores PUBLIC reader_identify)
	# The core manager (shared/cores): the installed cores, core.json, a game's core, the
	# identified-games cache and the script interface version, without Qt.
	include("${READER_SHARED}/cores/cores.cmake")
	target_link_libraries(home_cores PUBLIC reader_cores)
	add_executable(reader-cores-tests ${READER_SHARED}/cores/tests/core_manager_test.cpp)
	target_link_libraries(reader-cores-tests PRIVATE reader_cores)
	set_target_properties(reader-cores-tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
	# Downloads are unpacked with QuaZip (src/unpack.cpp), since Windows tar fails on non-ASCII
	# filenames.
	target_link_libraries(home_core PRIVATE QuaZip::QuaZip)
	target_compile_definitions(home_core PRIVATE HOME_QUAZIP=1)
	# A core's zip is looked into before it is unpacked (src/core_store.cpp).
	target_link_libraries(home_cores PRIVATE QuaZip::QuaZip)
	if(TARGET zlibstatic)
		# QuaZip headers include zlib headers, including the generated zconf.h from zlibstatic.
		get_target_property(HOME_CORE_ZLIB_SOURCE zlibstatic SOURCE_DIR)
		get_target_property(HOME_CORE_ZLIB_BINARY zlibstatic BINARY_DIR)
		target_include_directories(home_core PRIVATE "${HOME_CORE_ZLIB_SOURCE}" "${HOME_CORE_ZLIB_BINARY}")
		target_include_directories(home_cores PRIVATE "${HOME_CORE_ZLIB_SOURCE}" "${HOME_CORE_ZLIB_BINARY}")
	endif()
	target_include_directories(reader_desktop BEFORE PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/engine
		${HOME_READER}/.. ${HOME_FLYCAST_READER}/..)
	find_package(Qt6 REQUIRED COMPONENTS Network)
	# SDL2 for gamepad input (main_window.cpp) and the Steam Controller virtual joystick bridge (reader_steam.cpp).
	find_package(SDL2 REQUIRED)
	set(HOME_READER_QT)
	foreach(name audio_prompt lookup_flow lookup_popup popup_web reader_control reader_controller
			reader_crt_frame reader_crt_page reader_cursor reader_dialogs reader_games reader_link
			reader_media reader_overlay reader_pad reader_session reader_steam)
		list(APPEND HOME_READER_QT ${HOME_READER}/qt/${name}.cpp ${HOME_READER}/qt/${name}.h)
	endforeach()
	# Save sync (shared/reader/save_sync) behind SaveSync::Host (engine/reader/save_sync/host.h,
	# src/save_sync_host.cpp), reusing httplib, nlohmann/json, and SHA-256 from flycast/reader/ext.
	# Dev-only client for the private save sync service; omitted from published builds.
	if(NOT HOME_PUBLIC)
	set(HOME_SAVE_SYNC)
	foreach(name archive console_host engine naming_3ds naming_dreamcast naming_ps1 naming_ps2
			naming_psp naming_switch naming_vita remote store)
		list(APPEND HOME_SAVE_SYNC ${HOME_READER}/save_sync/${name}.cpp ${HOME_READER}/save_sync/${name}.h)
	endforeach()
	add_library(home_save_sync STATIC ${HOME_SAVE_SYNC} ${HOME_FLYCAST_READER}/ext/sha256/sha256.cpp
		engine/reader/save_sync/host.h src/save_sync_host.cpp src/save_sync_pc.cpp src/save_sync_pc.h)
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
	# Web-rendered dictionary popup (../shared/popup, tools/popup.py): uses system WebView2
	# on Windows (SDK headers plus WebView2Loader.dll beside the binary) and Qt WebEngine on
	# Linux when available. Falls back to custom Qt painting if neither backend is present.
	if(WIN32)
		include(FetchContent)
		FetchContent_Declare(home_webview2
			URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.2903.40
			URL_HASH SHA256=ef128016dd1e51c59178c827ed5b8aa3322c57afa8675d930f8109505542ad74
			DOWNLOAD_NAME webview2.zip
			EXCLUDE_FROM_ALL)
		FetchContent_MakeAvailable(home_webview2)
		target_sources(home_reader PRIVATE ${HOME_READER}/qt/popup_web_view2.cpp)
		# WebView2 headers include "EventToken.h", whereas MinGW provides lowercase "eventtoken.h";
		# shim it for case-sensitive cross-compilation filesystems.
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
	# Embed per-console game scripts (":/reader/profiles/<ID>.lua") and any companion font
	# glyph tables (<ID>.charset) generated by private-data.sh. Disabled in published builds,
	# where scripts are installed from published script lists instead.
	set(HOME_BUNDLED_PROFILES)
	if(HOME_BUNDLE_SCRIPTS)
		set(HOME_BUNDLED_PROFILES station/reader/profiles flycast/reader/profiles ppsspp/assets/reader/profiles
			azahar/src/android/app/src/main/assets/reader/profiles pcsx2/reader/profiles
			eden/src/android/app/src/main/assets/reader/profiles vita3k/reader/profiles
			xsystem4-upstream/reader/profiles xsystem4/reader/profiles xsystem4-dohna/reader/profiles
			openbgi/reader/profiles lucifen/reader/profiles
			kirikiri/reader/profiles nscripter/reader/profiles catsystem2/reader/profiles)
	endif()
	# The tables are ignored by Git, so a worktree has the scripts without them: there, the main
	# checkout's are taken for the scripts that have none beside them.
	set(HOME_MAIN_CHECKOUT)
	set(HOME_GIT_FILE "${CMAKE_CURRENT_SOURCE_DIR}/../.git")
	if(EXISTS "${HOME_GIT_FILE}" AND NOT IS_DIRECTORY "${HOME_GIT_FILE}")
		file(READ "${HOME_GIT_FILE}" HOME_GIT_DIR)
		string(REGEX REPLACE "^gitdir: (.*)/\\.git/worktrees/.*$" "\\1" HOME_GIT_DIR "${HOME_GIT_DIR}")
		if(IS_DIRECTORY "${HOME_GIT_DIR}")
			set(HOME_MAIN_CHECKOUT "${HOME_GIT_DIR}")
		endif()
	endif()
	foreach(fork_profiles IN LISTS HOME_BUNDLED_PROFILES)
		string(REGEX REPLACE "/.*" "" fork "${fork_profiles}")
		string(MAKE_C_IDENTIFIER "${fork}" fork)
		set(HOME_PROFILE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../${fork_profiles}")
		file(GLOB HOME_PROFILE_FILES CONFIGURE_DEPENDS "${HOME_PROFILE_DIR}/*")
		list(FILTER HOME_PROFILE_FILES EXCLUDE REGEX "/(README[^/]*|index\\.json|names-[^/]*\\.zip|[^/]*\\.rec)$")
		if(HOME_PROFILE_FILES)
			qt_add_resources(home_reader "profiles_${fork}" PREFIX "/reader/profiles" BASE "${HOME_PROFILE_DIR}"
				FILES ${HOME_PROFILE_FILES})
		endif()
		if(HOME_MAIN_CHECKOUT)
			set(HOME_MAIN_TABLES)
			file(GLOB HOME_TABLE_FILES CONFIGURE_DEPENDS "${HOME_MAIN_CHECKOUT}/${fork_profiles}/*.charset")
			foreach(table IN LISTS HOME_TABLE_FILES)
				get_filename_component(game "${table}" NAME_WE)
				if(EXISTS "${HOME_PROFILE_DIR}/${game}.lua" AND NOT EXISTS "${HOME_PROFILE_DIR}/${game}.charset")
					list(APPEND HOME_MAIN_TABLES "${table}")
				endif()
			endforeach()
			if(HOME_MAIN_TABLES)
				qt_add_resources(home_reader "tables_${fork}" PREFIX "/reader/profiles"
					BASE "${HOME_MAIN_CHECKOUT}/${fork_profiles}" FILES ${HOME_MAIN_TABLES})
			endif()
		endif()
	endforeach()

	# Build and embed character names dictionaries (tools/titles.py, docs/titles.md) into
	# ":/reader/names/names-<title>.zip" for ReaderSession to install on game launch. Disabled
	# in published builds, where names dictionaries are downloaded alongside game scripts.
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

	target_sources(reader-home PRIVATE src/main_window.cpp src/main_window.h src/anki_box.cpp src/anki_box.h src/dictionary_shelf.cpp src/dictionary_shelf.h src/script_shelf.cpp src/script_shelf.h src/core_shelf.cpp src/crt_layers.cpp src/crt_layers.h
		src/settings_cards.cpp src/settings_cards.h
		src/side_page.cpp src/side_page.h src/popup_editor.cpp src/popup_editor.h
		src/crt_page.cpp src/crt_page.h src/crt_painter.cpp src/crt_painter.h src/crt_menus.cpp src/crt_menus.h
		src/hdr_display.cpp src/hdr_display.h
		src/reader_rows.cpp src/reader_rows.h
		src/line_source.cpp src/line_source.h src/text_strip.cpp src/text_strip.h src/companion_window.cpp src/companion_window.h
		src/ocr_source.cpp src/ocr_source.h src/core_ocr.cpp src/core_ocr.h src/ocr_overlay.cpp src/ocr_overlay.h src/global_key.cpp src/global_key.h src/choice_picker.cpp src/choice_picker.h src/game_overlays.cpp src/game_overlays.h src/often_words.cpp src/often_words.h src/controller_map.cpp src/controller_map.h src/controller_screen.cpp src/controller_screen.h
		src/pad_setup.cpp src/pad_setup.h
		src/pad_shortcuts.cpp src/pad_shortcuts.h
		src/hook_source.cpp src/hook_source.h
		src/pc_keys.cpp src/pc_keys.h
		# System audio capture for Anki cards without OBS (Windows WASAPI loopback).
		src/loopback_audio.cpp src/loopback_audio.h)
	target_link_libraries(reader-home PRIVATE home_reader)
	target_compile_definitions(reader-home PRIVATE HOME_CORES)
	# Feedback submission dialog and paired playthrough guide viewer; dev-only and omitted
	# from published builds.
	if(NOT HOME_PUBLIC)
		target_sources(reader-home PRIVATE src/settings_window.cpp src/settings_window.h src/settings_pages.cpp # save sync's window
			src/feedback_dialog.cpp src/feedback_dialog.h src/guide_window.cpp src/guide_window.h)
	endif()

	add_executable(reader-home-cores-tests tests/cores_test.cpp
		# Controller map bindings and setup shortcuts.
		src/controller_map.cpp src/controller_map.h src/pad_shortcuts.cpp src/pad_shortcuts.h
		# Settings › Cores' shelf, tested against a list served on this computer.
		src/core_shelf.cpp src/core_shelf.h)
	qt_add_resources(reader-home-cores-tests "controllers" PREFIX "/controllers" BASE "${CMAKE_CURRENT_SOURCE_DIR}/../shared/controllers" FILES ../shared/controllers/controllers.json)
	# reader_desktop provides controller word-stepping logic (screen_text.h).
	target_link_libraries(reader-home-cores-tests PRIVATE home_cores reader_desktop QuaZip::QuaZip)
	if(TARGET zlibstatic)
		# The test makes zips with QuaZip, whose headers include zlibstatic's zconf.h.
		target_include_directories(reader-home-cores-tests PRIVATE "${HOME_CORE_ZLIB_SOURCE}" "${HOME_CORE_ZLIB_BINARY}")
	endif()
	target_compile_definitions(reader-home-cores-tests PRIVATE HOME_TEST_CORE="$<TARGET_FILE:reader_core_test>")
	# Verify that every core setting belongs to a defined UI setting group.
	target_compile_definitions(reader-home-cores-tests PRIVATE HOME_SETTING_GROUPS="${CMAKE_CURRENT_SOURCE_DIR}/../cores/setting_groups.json")
	add_dependencies(reader-home-cores-tests reader_core_test)
	# The settings panels that change or delete a reader's data, on files of the test's own.
	add_executable(reader-home-panels-tests tests/panels_test.cpp src/ask_card.cpp src/ask_card.h
		src/dictionary_panel.cpp src/dictionary_panel.h src/dictionary_shelf.cpp src/dictionary_shelf.h
		src/saves_panel.cpp src/saves_panel.h)
	target_link_libraries(reader-home-panels-tests PRIVATE home_reader QuaZip::QuaZip)
	if(TARGET zlibstatic)
		target_include_directories(reader-home-panels-tests PRIVATE "${HOME_CORE_ZLIB_SOURCE}" "${HOME_CORE_ZLIB_BINARY}")
	endif()
	# The shared ID reader against each core's identify on real games (not run by the tests).
	add_executable(identify-compare tests/identify_compare.cpp)
	target_link_libraries(identify-compare PRIVATE home_cores)
	# Replays recordings through their scripts with no game (reader/core/recording.h).
	add_executable(reader-replay tests/replay_tool.cpp)
	target_link_libraries(reader-replay PRIVATE home_engine)
	# A core's core.json, for its zip (tools/core-zip.py).
	add_executable(core-json tests/core_json_tool.cpp)
	target_link_libraries(core-json PRIVATE home_cores)

	# The shared reader layer's own tests (tools/test.sh builds and runs them): the desktop
	# logic's and the engine's (reader_desktop_tests, reader_core_tests) and save sync's
	# (reader_save_sync_tests). They are built with the program's own engine and console.h, so
	# a console's rules are tried as the program has them, one console after another
	# (tests/reader/consoles_test.cpp). A test whose sources or scripts a tree does not have
	# (the published tree has no save sync, no Switch and fewer PS2 scripts) is left out there.
	if(HOME_TESTS)
		get_filename_component(HOME_REPOSITORY "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
		set(READER_TESTS_ENGINE home_engine)
		set(READER_TESTS_OWN tests/reader/consoles_test.cpp tests/reader/test_console.cpp)
		# Touch play, with each PS2 visual novel's script against made-up memory. Kanon's and
		# FINAL FANTASY X's scripts are the dev line's.
		set(HOME_PS2_SCRIPTS "${HOME_REPOSITORY}/pcsx2/reader/profiles")
		if(EXISTS "${HOME_PS2_SCRIPTS}/SLPS-20121.lua" AND EXISTS "${HOME_PS2_SCRIPTS}/SLPS-25088.lua")
			list(APPEND READER_TESTS_OWN ../pcsx2/reader/desktop/tests/touch_play_test.cpp)
		endif()
		include("${READER_SHARED}/reader/desktop_tests.cmake")
		target_compile_definitions(reader_desktop_tests PRIVATE
			READER_TEST_REPOSITORY="${HOME_REPOSITORY}"
			READER_BUNDLED_PROFILE_DIR="${HOME_PS2_SCRIPTS}")
		if(EXISTS "${HOME_REPOSITORY}/eden/src/reader/core/console.h")
			target_compile_definitions(reader_desktop_tests PRIVATE READER_TEST_SWITCH)
		endif()
		if(EXISTS "${READER_SHARED}/reader/save_sync_tests.cmake")
			set(READER_TESTS_EXT ${HOME_FLYCAST_READER}/..)
			set(READER_TESTS_STATION ${HOME_REPOSITORY}/station)
			include("${READER_SHARED}/reader/save_sync_tests.cmake")
		endif()
	endif()
endif()
