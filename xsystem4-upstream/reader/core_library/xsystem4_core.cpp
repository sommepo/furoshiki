// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// xsystem4 as a core of Furoshiki (cores/reader_core.h at the top of the repository): AliceSoft's
// System 4 games (Rance 01, Rance 02 and the other games the engine supports) through xsystem4's
// libretro build (reader/libretro/libretro_xsystem4.c), with the libretro host every
// libretro-made core shares (cores/libretro/libretro_core.*) as its frontend. This file is the
// fork's part: the description of the "console", where the engine's own files are, and how a
// game's folder is told apart.

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

#include "libretro.h"
#include "libretro_core.h"
#include "save_watch.h"

extern "C" {
void xsystem4_lr_set_data_dir(const char* dir);
const char* xsystem4_lr_game_path(void);
void xsystem4_lr_each_library(void (*each)(void* context, const char* name), void* context);
const char* xsystem4_lr_save_dir(void);
char* sjis2utf(const char* src, size_t len);
size_t lr_text_read(uint64_t address, void* buffer, size_t size);
uint64_t lr_text_size(void);
}

namespace {

// The engine's source is one of three: the main xsystem4 project, the fork of it that plays Rance X
// (XSYSTEM4_RANCEX) or the one that plays Dohna Dohna (XSYSTEM4_DOHNA). Every core is built from
// this file.
enum class Engine { Main, RanceX, Dohna };
#ifdef XSYSTEM4_RANCEX
constexpr Engine ThisEngine = Engine::RanceX;
constexpr const char* CoreName = "xsystem4 (Rance X)";
constexpr const char* CoreVersion = "xsystem4 Rance X (Furoshiki)";
constexpr const char* DataFolder = "/xsystem4_rancex";
#elif defined(XSYSTEM4_DOHNA)
constexpr Engine ThisEngine = Engine::Dohna;
constexpr const char* CoreName = "xsystem4 (Dohna Dohna)";
constexpr const char* CoreVersion = "xsystem4 Dohna Dohna (Furoshiki)";
constexpr const char* DataFolder = "/xsystem4_dohna";
#else
constexpr Engine ThisEngine = Engine::Main;
constexpr const char* CoreName = "xsystem4";
constexpr const char* CoreVersion = "xsystem4 (Furoshiki)";
constexpr const char* DataFolder = "/xsystem4";
#endif
void WatchSaves();
}

/// The engine presented a frame (reader/libretro/libretro_xsystem4.c): a script's on_frame runs
/// now, on the engine's thread, with the text block as the engine left it.
extern "C" void xsystem4_lr_frame(unsigned width, unsigned height) {
    const reader_core_host* host = ReaderLibretro::Host();
    if (host != nullptr && host->frame != nullptr) {
        host->frame(host->user, width, height);
    }
    WatchSaves();
}

/// How many runs' sound the present one should give: more than 1 when the game is late.
extern "C" unsigned xsystem4_lr_frames_due(void) {
    return ReaderLibretro::FramesDue();
}

namespace {

using ReaderLibretro::Host;

// ---- System 4 as the reader knows it ----

/// The keys and mouse buttons the joypad presses (reader/libretro/libretro_xsystem4.c).
const reader_core_button Buttons[] = {
    {"Enter", RETRO_DEVICE_ID_JOYPAD_A},       {"Right click", RETRO_DEVICE_ID_JOYPAD_B},
    {"Space", RETRO_DEVICE_ID_JOYPAD_X},       {"Ctrl", RETRO_DEVICE_ID_JOYPAD_R},
    {"Esc", RETRO_DEVICE_ID_JOYPAD_START},     {"Tab", RETRO_DEVICE_ID_JOYPAD_SELECT},
    {"Wheel up", RETRO_DEVICE_ID_JOYPAD_L},    {"Wheel down", RETRO_DEVICE_ID_JOYPAD_R2},
    {"Up", RETRO_DEVICE_ID_JOYPAD_UP},         {"Down", RETRO_DEVICE_ID_JOYPAD_DOWN},
    {"Left", RETRO_DEVICE_ID_JOYPAD_LEFT},     {"Right", RETRO_DEVICE_ID_JOYPAD_RIGHT},
};

const char* const FileTypes[] = {"ain"};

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
    info.key = "system4";
    info.name = CoreName;
    info.version = CoreVersion;
    info.system = "AliceSoft System 4";
    info.short_name = "System 4";
    info.app_key = "xsystem4";
    info.app_name = "xsystem4";
    info.media_prefix = "xsystem4_";
    info.game_id_pattern = "[A-Z0-9_]+";
    info.game_id_upper = 1;
    info.game_page = "";
    info.button_yes = RETRO_DEVICE_ID_JOYPAD_A;
    info.button_up = RETRO_DEVICE_ID_JOYPAD_UP;
    info.button_down = RETRO_DEVICE_ID_JOYPAD_DOWN;
    info.button_left = RETRO_DEVICE_ID_JOYPAD_LEFT;
    info.button_right = RETRO_DEVICE_ID_JOYPAD_RIGHT;
    info.button_press_ms = 80;
    info.pick_step_ms = 220;
    // A profile's places in the game's own pixels; the view most of the engine's later games
    // have. The text's places come from the engine itself, in its view's size.
    info.screen_width = 1920.0f;
    info.screen_height = 1080.0f;
    // No processor: the reader's hooks are the engine's own calls, not addresses.
    info.cpu.family = "system4";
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
    // The mouse: the pointer moves the game's cursor, a press is its left button and the
    // secondary press its right.
    // Save sync: the game's save folder, as one folder (saves_opening, saves_written).
    info.features = READER_CORE_HAS_POINTER | READER_CORE_HAS_SAVE_SYNC;
    info.port_count = 1;
    info.pointer_screens = 0b1;
    return info;
}

// ---- The reader's way in: the engine's text block (libretro_frontend.h, LR_TEXT_BASE) ----

constexpr uint64_t TextBase = 0x10000000u;

size_t ReadMemory(uint64_t address, void* buffer, size_t size) {
    return lr_text_read(address, buffer, size);
}

uint32_t MemoryRegions(reader_core_region* regions, uint32_t capacity) {
    if (regions != nullptr && capacity > 0) {
        regions[0] = reader_core_region{};
        regions[0].base = TextBase;
        regions[0].size = lr_text_size();
        regions[0].flags = READER_CORE_REGION_READ;
    }
    return 1;
}

// ---- A game's folder ----

/// A value of AliceStart.ini or System40.ini (Shift_JIS, `Key = "value"` or `Key = value`), as UTF-8.
std::string IniValue(const std::filesystem::path& ini, const char* key) {
    std::ifstream in(ini, std::ios::binary);
    std::string line;
    const size_t key_length = std::strlen(key);
    while (std::getline(in, line)) {
        if (line.compare(0, key_length, key) != 0) {
            continue;
        }
        const size_t equals = line.find('=', key_length);
        if (equals == std::string::npos || line.find_first_not_of(" \t", key_length) != equals) {
            continue;
        }
        std::string value = line.substr(equals + 1);
        while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) {
            value.pop_back();
        }
        const size_t start = value.find_first_not_of(" \t");
        value = start == std::string::npos ? std::string() : value.substr(start);
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
            value = value.substr(1, value.size() - 2);
        }
        char* utf = sjis2utf(value.c_str(), value.size());
        std::string result = utf != nullptr ? utf : value;
        std::free(utf);
        return result;
    }
    return {};
}

/// Converts a UTF-8 path string to std::filesystem::path without ANSI codepage corruption on Windows.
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

/// A game's ID (its boot name, upper case: RANCE01) and its title (its game name).
bool GameOf(const std::string& path, std::string& id, std::string& title) {
    std::error_code error;
    const std::filesystem::path file = PathFromUtf8(path);
    if (!std::filesystem::is_regular_file(file, error)) {
        return false;
    }
    std::string extension = Utf8FromPath(file.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension != ".ain") {
        return false;
    }
    const std::filesystem::path ini = file.parent_path() / "AliceStart.ini";
    id = IniValue(ini, "BootName");
    title = IniValue(ini, "GameName");
    if (id.empty()) {
        id = Utf8FromPath(file.stem());
    }
    std::string upper;
    for (const unsigned char c : id) {
        if (std::isalnum(c) || c == '_') {
            upper.push_back(static_cast<char>(std::toupper(c)));
        }
    }
    id = upper;
    if (id.empty()) {
        // An older game whose files are named in Japanese: its registry name in System40.ini
        // ("Software\\AliceSoftGames\\AS35Rance7") ends in a name of letters and digits, after
        // the publisher's "AS" and a number.
        std::string name = IniValue(file.parent_path() / "System40.ini", "RegName");
        const size_t slash = name.find_last_of("\\/");
        if (slash != std::string::npos) {
            name = name.substr(slash + 1);
        }
        size_t prefix = 0;
        if (name.size() > 2 && name[0] == 'A' && name[1] == 'S') {
            prefix = 2;
            while (prefix < name.size() && std::isdigit(static_cast<unsigned char>(name[prefix]))) {
                ++prefix;
            }
        }
        if (prefix > 2 && prefix < name.size()) {
            name = name.substr(prefix);
        }
        for (const unsigned char c : name) {
            if (std::isalnum(c) || c == '_') {
                id.push_back(static_cast<char>(std::toupper(c)));
            }
        }
    }
    // Games the xsystem4 project lists as unsupported: the forks' cores take them, and only them.
    const Engine plays = id == "RANCE10" || id == "RANCE03" ? Engine::RanceX
                         : id == "DOHNADOHNA"               ? Engine::Dohna
                                                            : Engine::Main;
    if (plays != ThisEngine) {
        return false;
    }
    if (title.empty()) {
        title = Utf8FromPath(file.stem());
    }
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

/// The running game's ID and its save folder (UTF-8). The engine's thread sets them when a game
/// starts and ends and reads them every frame; the program asks for them from its own thread
/// (SaveLocations).
std::mutex g_game_mutex;
std::string g_game_id;
std::string g_save_folder;

void SetGame(const std::string& id) {
    const char* folder = id.empty() ? nullptr : xsystem4_lr_save_dir();
    const std::lock_guard<std::mutex> lock{g_game_mutex};
    g_game_id = id;
    g_save_folder = folder != nullptr ? folder : "";
}

/// The engine writes its save files itself (save data, the game's settings, message skip marks)
/// with no one place to hear it from, so the folder is watched, the folders in it too. Called
/// from the engine's C code: nothing may be thrown out of it.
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

/// Only the running game's folder is known: it is named after the game's .ain file.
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

void BeforeLoad() {
    // The engine's shaders and fonts: beside the core, in a folder of their own; where nothing
    // can be put beside the core (an Android app's libraries), in the system folder.
    std::error_code error;
    std::string folder = ReaderLibretro::CoreFolder() + DataFolder;
    if (!std::filesystem::is_directory(PathFromUtf8(folder + "/shaders"), error) && !ReaderLibretro::SystemFolder().empty()) {
        folder = ReaderLibretro::SystemFolder() + DataFolder;
    }
    xsystem4_lr_set_data_dir(folder.c_str());
}

void GameLoaded() {
    const reader_core_host* host = Host();
    if (host == nullptr) {
        return;
    }
    if (host->game_loading != nullptr) {
        host->game_loading(host->user);
    }
    std::string id, title;
    GameOf(xsystem4_lr_game_path(), id, title);
    SetGame(id);
    // The engine libraries the game uses, as its modules: an engine script names the ones it
    // reads (SACT2 and MsgLogManager for the System 4.0 games), so a game with no script of its
    // own is read by its era's.
    if (READER_LIBRETRO_HOST_HAS(module_loaded)) {
        xsystem4_lr_each_library(
            [](void* context, const char* name) {
                const auto* to = static_cast<const reader_core_host*>(context);
                to->module_loaded(to->user, name, 0, 0, "");
            },
            const_cast<reader_core_host*>(host));
    }
    g_save_watch.Reset();
    // The engine first reads its saves on its first frame, after this: save sync puts the
    // newest save in the folder now, and the program waits for the service meanwhile.
    if (READER_LIBRETRO_HOST_HAS(saves_opening) && !id.empty()) {
        std::error_code error;
        const char* save_dir = xsystem4_lr_save_dir();
        if (save_dir != nullptr && *save_dir != '\0') {
            std::filesystem::create_directories(PathFromUtf8(save_dir), error);
        }
        const reader_core_save_location where{sizeof(reader_core_save_location), READER_CORE_SAVE_FOLDER,
                                              id.c_str(), save_dir};
        const reader_core_saves saves{sizeof(reader_core_saves), id.c_str(), title.c_str(), 0, &where, 1};
        host->saves_opening(host->user, &saves);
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
    glue.before_load = &BeforeLoad;
    glue.game_loaded = &GameLoaded;
    glue.game_unloading = &GameUnloading;
    glue.save_locations = &SaveLocations;
    glue.makes_up_late_frames = true;
    return glue;
}

ReaderLibretro::Glue g_glue;

} // namespace

extern "C" READER_CORE_EXPORT const reader_core_api* READER_CORE_CALL reader_core_get(uint32_t api_version) {
    if (api_version != READER_CORE_API_VERSION) {
        return nullptr;
    }
    if (g_glue.info.struct_size == 0) {
        g_glue = MakeGlue();
    }
    return ReaderLibretro::MakeApi(g_glue);
}
