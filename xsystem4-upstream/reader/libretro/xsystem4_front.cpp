/* Copyright (C) 2026 Furoshiki contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Reader fork: the libretro entry points of the System 4 cores. Each goes to the running game's
 * engine (xsystem4_engine.h): the library's own for the first game, a copy's for each one after.
 */

#include "xsystem4_front.h"

#include <atomic>
#include <cstring>
#include <filesystem>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "libretro_core.h"
#include "xsystem4_engine.h"

namespace {

namespace fs = std::filesystem;

xsystem4_front g_front{};
retro_log_printf_t g_log = nullptr;
std::string g_game, g_data;
/// The engine of the running game, or of the last one: the program may read memory from its own
/// thread. An engine is never unloaded, since its coroutine and threads end where they are.
std::atomic<const xsystem4_engine*> g_engine{nullptr};
bool g_first_used = false;

void LogError(const std::string& text) {
    if (g_log != nullptr) {
        g_log(RETRO_LOG_ERROR, "[xsystem4] %s\n", text.c_str());
    }
}

/// The library file that this code is in.
fs::path LibraryFile() {
#ifdef _WIN32
    HMODULE module = nullptr;
    wchar_t name[4096] = {};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&LibraryFile), &module)) {
        GetModuleFileNameW(module, name, 4095);
    }
    return name;
#else
    Dl_info info{};
    if (dladdr(reinterpret_cast<void*>(&LibraryFile), &info) != 0 && info.dli_fname != nullptr) {
        return info.dli_fname;
    }
    return {};
#endif
}

/// The engine for a game that starts. The copy is deleted once it is loaded. Windows keeps the
/// file of a loaded library, and a later run of the program writes over it.
const xsystem4_engine* NextEngine() {
    if (!g_first_used) {
        g_first_used = true;
        return xsystem4_engine_get();
    }
    static int number = 0;
    std::error_code error;
    const fs::path source = LibraryFile();
    const fs::path folder = fs::u8path(ReaderLibretro::DataFolder()) / source.stem();
    fs::create_directories(folder, error);
    fs::path copy;
    bool copied = false;
    // Another Furoshiki that is open may have the file of the first numbers loaded.
    for (int tries = 0; tries < 20 && !copied; ++tries) {
        copy = folder / ("engine-" + std::to_string(++number) + source.extension().string());
        copied = fs::copy_file(source, copy, fs::copy_options::overwrite_existing, error);
    }
    if (!copied) {
        LogError("The System 4 core could not be prepared for another game: " + error.message());
        return nullptr;
    }
    decltype(&xsystem4_engine_get) get = nullptr;
    std::string reason;
#ifdef _WIN32
    if (HMODULE module = LoadLibraryW(copy.c_str())) {
        get = reinterpret_cast<decltype(get)>(reinterpret_cast<void*>(GetProcAddress(module, "xsystem4_engine_get")));
    } else {
        reason = "error " + std::to_string(GetLastError());
    }
#else
    if (void* module = dlopen(copy.c_str(), RTLD_NOW | RTLD_LOCAL)) {
        get = reinterpret_cast<decltype(get)>(dlsym(module, "xsystem4_engine_get"));
    } else if (const char* why = dlerror()) {
        reason = why;
    }
#endif
    fs::remove(copy, error);
    if (get == nullptr) {
        LogError("The System 4 core could not be loaded for another game: " + reason);
        return nullptr;
    }
    return get();
}

} // namespace

void Xsystem4SetDataFolder(const std::string& folder) {
    g_data = folder;
}

const std::string& Xsystem4Game() {
    return g_game;
}

std::string Xsystem4SaveFolder() {
    const xsystem4_engine* engine = g_engine;
    return engine != nullptr ? engine->save_dir() : std::string();
}

void Xsystem4EachLibrary(void (*each)(void* context, const char* name), void* context) {
    if (const xsystem4_engine* engine = g_engine) {
        engine->each_library(each, context);
    }
}

size_t Xsystem4ReadText(uint64_t address, void* buffer, size_t size) {
    const xsystem4_engine* engine = g_engine;
    return engine != nullptr ? engine->text_read(address, buffer, size) : 0;
}

uint64_t Xsystem4TextSize() {
    return xsystem4_engine_get()->text_size();
}

extern "C" {

RETRO_API void retro_set_environment(retro_environment_t cb) {
    g_front.environment = cb;
    retro_log_callback logging{};
    if (cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging)) {
        g_log = logging.log;
    }
}

RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { g_front.video_refresh = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t) {}
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { g_front.audio_batch = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { g_front.input_poll = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { g_front.input_state = cb; }
RETRO_API void retro_set_controller_port_device(unsigned, unsigned) {}
RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }
RETRO_API void retro_init(void) {}
RETRO_API void retro_deinit(void) {}

RETRO_API void retro_get_system_info(retro_system_info* info) {
    *info = {};
    info->library_name = "xsystem4";
    info->library_version = "Furoshiki";
    info->valid_extensions = "ain";
    info->need_fullpath = true;
    info->block_extract = true;
}

RETRO_API void retro_get_system_av_info(retro_system_av_info* info) {
    const xsystem4_engine* engine = g_engine;
    (engine != nullptr ? engine : xsystem4_engine_get())->av_info(info);
}

RETRO_API bool retro_load_game(const retro_game_info* game) {
    if (game == nullptr || game->path == nullptr) {
        return false;
    }
    const xsystem4_engine* engine = NextEngine();
    if (engine == nullptr) {
        return false;
    }
    g_game = game->path;
    g_front.frame = &Xsystem4Frame;
    g_front.frames_due = &ReaderLibretro::FramesDue;
    g_front.data_dir = g_data.c_str();
    g_front.game = g_game.c_str();
    if (!engine->load(&g_front)) {
        return false;
    }
    g_engine = engine;
    return true;
}

RETRO_API bool retro_load_game_special(unsigned, const retro_game_info*, size_t) { return false; }

RETRO_API void retro_unload_game(void) {
    if (const xsystem4_engine* engine = g_engine) {
        engine->unload();
    }
}

RETRO_API void retro_run(void) {
    if (const xsystem4_engine* engine = g_engine) {
        engine->run();
    }
}

RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
RETRO_API void retro_reset(void) {}
RETRO_API size_t retro_serialize_size(void) { return 0; }
RETRO_API bool retro_serialize(void*, size_t) { return false; }
RETRO_API bool retro_unserialize(const void*, size_t) { return false; }
RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned, bool, const char*) {}
RETRO_API void* retro_get_memory_data(unsigned) { return nullptr; }
RETRO_API size_t retro_get_memory_size(unsigned) { return 0; }

} // extern "C"
