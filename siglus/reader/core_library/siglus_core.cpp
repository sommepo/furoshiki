// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The Siglus engine as a core of Furoshiki (cores/reader_core.h at the top of the repository):
// its libretro front (reader/libretro/siglus_libretro.cpp) with the libretro host every
// libretro-made core shares (cores/libretro/libretro_core.*) as its frontend. This file is the
// core's part: the description of the "console", how a game's folder is told apart, its saves, and
// the engine's text block as memory.

#include <cstdio>
#include <exception>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

#include "libretro.h"
#include "libretro_core.h"
#include "save_watch.h"
#include "identify/siglus.h"
#include "siglus.h"
#include "siglus_core.h"

namespace {

using ReaderLibretro::Host;

// ---- Siglus as the reader knows it ----

/// The keys the libretro front gives the joypad.
const reader_core_button Buttons[] = {
    {"Confirm", RETRO_DEVICE_ID_JOYPAD_A}, {"Menu", RETRO_DEVICE_ID_JOYPAD_B},
    {"X", RETRO_DEVICE_ID_JOYPAD_X},       {"Hide text", RETRO_DEVICE_ID_JOYPAD_Y},
    {"Backlog", RETRO_DEVICE_ID_JOYPAD_L},       {"Backlog forward", RETRO_DEVICE_ID_JOYPAD_R},
    {"Skip", RETRO_DEVICE_ID_JOYPAD_R2},
    {"Start", RETRO_DEVICE_ID_JOYPAD_START}, {"Select", RETRO_DEVICE_ID_JOYPAD_SELECT},
    {"Up", RETRO_DEVICE_ID_JOYPAD_UP},     {"Down", RETRO_DEVICE_ID_JOYPAD_DOWN},
    {"Left", RETRO_DEVICE_ID_JOYPAD_LEFT}, {"Right", RETRO_DEVICE_ID_JOYPAD_RIGHT},
};

const char* const FileTypes[] = {"exe"};

const char* const AspectChoices[] = {"auto", "stretch"};
const char* const AspectLabels[] = {"Automatic", "Stretch"};
#define READER_CHOICES(list) list, static_cast<uint32_t>(std::size(list))
const reader_core_setting Settings[] = {
    {READER_CORE_SETTING_ASPECT, nullptr, READER_CORE_SETTING_CHOICE, "auto", 0, 0, 0, READER_CHOICES(AspectChoices)},
    {READER_CORE_SETTING_VOLUME, nullptr, READER_CORE_SETTING_NUMBER, "100", 0, 100, 5, nullptr, 0},
    {READER_CORE_SETTING_CRT, nullptr, READER_CORE_SETTING_TEXT, "", 0, READER_CORE_CRT_SCREENS, 0, nullptr, 0},
};
const char* const* const SettingLabels[] = {AspectLabels, nullptr, nullptr};
static_assert(std::size(SettingLabels) == std::size(Settings));
#undef READER_CHOICES

reader_core_info MakeInfo() {
    reader_core_info info{};
    info.struct_size = sizeof(info);
    info.api_version = READER_CORE_API_VERSION;
    info.key = "siglus";
    info.name = "Siglus";
    info.version = "0.1.0 (siglus_rs db56ecd)";
    info.system = "Siglus";
    info.short_name = "Siglus";
    info.app_key = "siglus";
    info.app_name = "Siglus";
    info.media_prefix = "siglus_";
    info.game_id_pattern = "[A-Z0-9_]+";
    info.game_id_upper = 1;
    info.game_page = "";
    info.script_index_url = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/siglus/index.json";
    info.button_yes = RETRO_DEVICE_ID_JOYPAD_A;
    info.button_up = RETRO_DEVICE_ID_JOYPAD_UP;
    info.button_down = RETRO_DEVICE_ID_JOYPAD_DOWN;
    info.button_left = RETRO_DEVICE_ID_JOYPAD_LEFT;
    info.button_right = RETRO_DEVICE_ID_JOYPAD_RIGHT;
    info.button_press_ms = 80;
    info.pick_step_ms = 220;
    // The text's places come from the engine, in its picture's size.
    info.screen_width = 1920.0f;
    info.screen_height = 1080.0f;
    // No processor: the reader reads the engine's text block, not addresses.
    info.cpu.family = "siglus";
    info.cpu.value_count = 0;
    info.cpu.hook_alignment = 1;
    info.cpu.highest_address = 0;
    info.file_types = FileTypes;
    info.file_type_count = static_cast<uint32_t>(std::size(FileTypes));
    info.buttons = Buttons;
    info.button_count = static_cast<uint32_t>(std::size(Buttons));
    info.settings = Settings;
    info.setting_count = static_cast<uint32_t>(std::size(Settings));
    info.setting_choice_labels = SettingLabels;
    info.features = READER_CORE_HAS_POINTER;
    info.port_count = 1;
    info.pointer_screens = 0b1;
    return info;
}

// ---- The reader's way in: the engine's text block (reader/engine/src/block.rs) ----

constexpr uint64_t TextBase = 0x10000000u;

size_t ReadMemory(uint64_t address, void* buffer, size_t size) {
    return siglus_text_read(address, static_cast<uint8_t*>(buffer), size);
}

uint32_t MemoryRegions(reader_core_region* regions, uint32_t capacity) {
    if (regions != nullptr && capacity > 0) {
        regions[0] = reader_core_region{};
        regions[0].base = TextBase;
        regions[0].size = siglus_text_size();
        regions[0].flags = READER_CORE_REGION_READ;
    }
    return 1;
}

// ---- A game's folder ----

std::filesystem::path PathFromUtf8(const std::string& utf8) {
#ifdef _WIN32
    if (utf8.empty()) {
        return {};
    }
    const int wide_len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (wide_len <= 0) {
        return std::filesystem::path(utf8);
    }
    std::wstring wide(static_cast<size_t>(wide_len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), wide.data(), wide_len);
    return std::filesystem::path(wide);
#else
    return std::filesystem::path(utf8);
#endif
}

std::string Utf8FromPath(const std::filesystem::path& path) {
#ifdef _WIN32
    const std::wstring wide = path.wstring();
    if (wide.empty()) {
        return {};
    }
    const int utf8_len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (utf8_len <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(utf8_len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), utf8_len, nullptr, nullptr);
    return out;
#else
    return path.string();
#endif
}

bool GameOf(const std::string& path, std::string& id, std::string& title) {
    const Identify::Siglus::Game game = Identify::Siglus::GameOf(PathFromUtf8(path));
    id = game.id;
    title = game.title;
    return !id.empty();
}

int32_t Identify(const char* path, char* id, size_t id_size, char* title, size_t title_size) {
    if (path == nullptr || id == nullptr || id_size == 0) {
        return -1;
    }
    std::string game_id, name;
    if (!GameOf(path, game_id, name)) {
        return -1;
    }
    std::snprintf(id, id_size, "%s", game_id.c_str());
    if (title != nullptr && title_size > 0) {
        std::snprintf(title, title_size, "%s", name.c_str());
    }
    return 0;
}

// ---- Saves ----

/// The running game's ID and its save folder (UTF-8). The game's thread sets them; the program
/// asks for them from its own thread (SaveLocations).
std::mutex g_game_mutex;
std::string g_game_id;
std::string g_save_folder;

void SetGame(const std::string& id) {
    const std::string folder = id.empty() ? std::string{} : SiglusSaveFolder(SiglusProgram());
    const std::lock_guard<std::mutex> lock{g_game_mutex};
    g_game_id = id;
    g_save_folder = folder;
}

/// The engine writes its save files itself, with no one place to hear it from, so its folder is
/// watched.
ReaderLibretro::SaveWatch g_save_watch{true};

void WatchSaves() {
    if (!READER_LIBRETRO_HOST_HAS(saves_written)) {
        return;
    }
    try {
        std::string id, folder;
        {
            const std::lock_guard<std::mutex> lock{g_game_mutex};
            id = g_game_id;
            folder = g_save_folder;
        }
        if (id.empty() || folder.empty()) {
            return;
        }
        if (g_save_watch.ChangedUtf8(folder.c_str())) {
            Host()->saves_written(Host()->user, id.c_str(), folder.c_str(), READER_CORE_WRITE_GAME);
        }
    } catch (...) {
    }
}

int32_t SaveLocations(const char* game_id, reader_core_location_fn each, void* context) {
    if (game_id == nullptr || *game_id == '\0' || each == nullptr) {
        return -1;
    }
    std::string folder;
    {
        const std::lock_guard<std::mutex> lock{g_game_mutex};
        if (g_game_id.empty() || g_game_id != game_id) {
            return -1;
        }
        folder = g_save_folder;
    }
    if (folder.empty()) {
        return -1;
    }
    const reader_core_save_location where{sizeof(reader_core_save_location), READER_CORE_SAVE_FOLDER, game_id,
                                          folder.c_str()};
    each(context, &where);
    return 1;
}

// ---- The game's life ----

void GameLoaded() {
    const reader_core_host* host = Host();
    if (host == nullptr) {
        return;
    }
    if (host->game_loading != nullptr) {
        host->game_loading(host->user);
    }
    std::string id, title;
    GameOf(SiglusProgram(), id, title);
    // The engine as the game's module: an engine script that names SIGLUS reads every Siglus
    // game that has no script of its own. Told before the game, which is when the script is chosen.
    if (READER_LIBRETRO_HOST_HAS(module_loaded)) {
        host->module_loaded(host->user, "SIGLUS", 0, 0, "");
    }
    if (host->game_loaded != nullptr) {
        host->game_loaded(host->user, id.c_str(), title.c_str());
    }
}

void GameUnloading() {
    SetGame({});
}

ReaderLibretro::Glue MakeGlue() {
    ReaderLibretro::Glue glue;
    glue.info = MakeInfo();
    glue.read_memory = &ReadMemory;
    glue.memory_regions = &MemoryRegions;
    glue.identify = &Identify;
    glue.game_loaded = &GameLoaded;
    glue.game_unloading = &GameUnloading;
    glue.save_locations = &SaveLocations;
    glue.makes_up_late_frames = true;
    glue.pointer_is_mouse = true;
    return glue;
}

ReaderLibretro::Glue g_glue;

} // namespace

// ---- What the libretro front asks (siglus_core.h) ----

std::string SiglusGameFolder(const std::string& program) {
    return Utf8FromPath(PathFromUtf8(program).parent_path());
}

std::string SiglusSaveFolder(const std::string& program) {
    std::string id, title;
    if (!GameOf(program, id, title)) {
        return {};
    }
    return Utf8FromPath(PathFromUtf8(ReaderLibretro::SavesFolder()) / "Siglus" / id);
}

unsigned SiglusTicks() {
    return ReaderLibretro::FramesDue();
}

/// The game's save folder is handed to save sync, which puts the newest save there before the
/// engine reads it. The program waits for the service meanwhile. A failure leaves the game to
/// start without it.
void SiglusStarting() {
    try {
        const reader_core_host* host = Host();
        std::string id, title;
        GameOf(SiglusProgram(), id, title);
        SetGame(id);
        g_save_watch.Reset();
        const std::string folder = SiglusSaveFolder(SiglusProgram());
        if (host == nullptr || !READER_LIBRETRO_HOST_HAS(saves_opening) || id.empty() || folder.empty()) {
            return;
        }
        std::error_code error;
        std::filesystem::create_directories(PathFromUtf8(folder), error);
        const reader_core_save_location where{sizeof(reader_core_save_location), READER_CORE_SAVE_FOLDER,
                                              id.c_str(), folder.c_str()};
        const reader_core_saves saves{sizeof(reader_core_saves), id.c_str(), title.c_str(), 0, &where, 1};
        host->saves_opening(host->user, &saves);
    } catch (const std::exception& error) {
        ReaderLibretro::Log(READER_CORE_LOG_ERROR, std::string("the game's save folder: ") + error.what());
    }
}

void SiglusFrame(uint32_t width, uint32_t height) {
    const reader_core_host* host = Host();
    if (host != nullptr && host->frame != nullptr) {
        host->frame(host->user, width, height);
    }
    WatchSaves();
}

void SiglusLogError(const std::string& message) {
    ReaderLibretro::Log(READER_CORE_LOG_ERROR, "Siglus: " + message);
}

extern "C" READER_CORE_EXPORT const reader_core_api* READER_CORE_CALL reader_core_get(uint32_t api_version) {
    if (api_version != READER_CORE_API_VERSION) {
        return nullptr;
    }
    if (g_glue.info.struct_size == 0) {
        g_glue = MakeGlue();
    }
    return ReaderLibretro::MakeApi(g_glue);
}
