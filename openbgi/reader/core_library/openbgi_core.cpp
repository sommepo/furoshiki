// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-only

// OpenBGI as a core of Furoshiki (cores/reader_core.h at the top of the repository): the games of
// Buriko General Interpreter (BGI, Ethornell) through OpenBGI's libretro core
// (src/host/libretro/core.c), with the libretro host every libretro-made core shares
// (cores/libretro/libretro_core.*) as its frontend. This file is the core's part: the description
// of the "console", how a game's folder is told apart, and the engine's text block as memory.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <exception>
#include <mutex>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

#include "libretro.h"
#include "libretro_core.h"
#include "save_watch.h"

extern "C" {
int bgi_reader_identify(const char* dir, char* product, size_t product_size, char* hash, size_t hash_size);
size_t BgiReader_Read(uint64_t address, void* buffer, size_t size);
uint64_t BgiReader_Size(void);
extern void (*BgiReader_OnFrame)(int view_width, int view_height);
const char* bgi_reader_game_path(void);
const char* bgi_reader_save_dir(void);
const char* bgi_reader_game_save_dir(void);
extern void (*BgiReader_OnStarting)(void);
extern unsigned (*BgiReader_FramesDue)(void);
}

namespace {

using ReaderLibretro::Host;

void WatchSaves();

/// The engine presented a picture (src/core/reader_text.c): a script's on_frame runs now, on the
/// engine's thread, with the text block as the engine left it.
void Frame(int width, int height) {
    const reader_core_host* host = Host();
    if (host != nullptr && host->frame != nullptr) {
        host->frame(host->user, static_cast<uint32_t>(std::max(width, 0)), static_cast<uint32_t>(std::max(height, 0)));
    }
    WatchSaves();
}

// ---- BGI as the reader knows it ----

/// The keys OpenBGI's libretro core gives the joypad (docs/manual/libretro.md): A confirms, B
/// cancels (the right button), the shoulders skip and read automatically.
const reader_core_button Buttons[] = {
    {"Confirm", RETRO_DEVICE_ID_JOYPAD_A}, {"Cancel", RETRO_DEVICE_ID_JOYPAD_B},
    {"X", RETRO_DEVICE_ID_JOYPAD_X},       {"Y", RETRO_DEVICE_ID_JOYPAD_Y},
    {"L", RETRO_DEVICE_ID_JOYPAD_L},       {"R", RETRO_DEVICE_ID_JOYPAD_R},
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

/// The program scales the picture itself: the core hands over the game's own picture, so the
/// reader's places are the game's pixels.
const char* const FixedOptions[] = {"openbgi_canvas", "game", nullptr};

reader_core_info MakeInfo() {
    reader_core_info info{};
    info.struct_size = sizeof(info);
    info.api_version = READER_CORE_API_VERSION;
    info.key = "bgi";
    info.name = "OpenBGI";
    info.version = "OpenBGI (Furoshiki)";
    info.system = "BGI / Ethornell";
    info.short_name = "BGI";
    info.app_key = "openbgi";
    info.app_name = "OpenBGI";
    info.media_prefix = "openbgi_";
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
    // A profile's places in the game's own pixels; most of the engine's later games are 1280x720.
    // The text's places come from the engine, in its picture's size.
    info.screen_width = 1280.0f;
    info.screen_height = 720.0f;
    // No processor: the reader reads the engine's text block, not addresses.
    info.cpu.family = "bgi";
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
    info.features = READER_CORE_HAS_POINTER | READER_CORE_HAS_SAVE_SYNC;
    info.port_count = 1;
    info.pointer_screens = 0b1;
    return info;
}

// ---- The reader's way in: the engine's text block (src/include/bgi/reader_text.h) ----

constexpr uint64_t TextBase = 0x10000000u;

size_t ReadMemory(uint64_t address, void* buffer, size_t size) {
    return BgiReader_Read(address, buffer, size);
}

uint32_t MemoryRegions(reader_core_region* regions, uint32_t capacity) {
    if (regions != nullptr && capacity > 0) {
        regions[0] = reader_core_region{};
        regions[0].base = TextBase;
        regions[0].size = BgiReader_Size();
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

/// A folder's path in UTF-8 with its separator at the end, as bgi_reader_identify takes it. The
/// identify step makes the engine's native path from it (UTF-8 on Linux and Android, Shift-JIS on
/// Windows whatever the system's code page is).
std::string FolderUtf8(const std::filesystem::path& folder) {
#ifdef _WIN32
    return Utf8FromPath(folder) + "\\";
#else
    return folder.string() + "/";
#endif
}

/// A game's ID: the product name its scripts check for, in capitals with only letters and
/// digits ("SUBARASHIKIHIBI10TH"); for a game whose name is not in Latin letters, its programs'
/// hash ("H" and 16 hex digits). Its title is the product name as it is.
bool GameOf(const std::string& path, std::string& id, std::string& title) {
    std::error_code error;
    const std::filesystem::path file = PathFromUtf8(path);
    if (!std::filesystem::is_regular_file(file, error)) {
        return false;
    }
    std::string extension = Utf8FromPath(file.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension != ".exe") {
        return false;
    }
    const std::filesystem::path folder = file.parent_path();
    if (!std::filesystem::is_regular_file(folder / "sysprg.arc", error)) {
        return false; // no BGI game: its programs are in sysprg.arc beside the program
    }
    char product[256] = {};
    char hash[32] = {};
    if (bgi_reader_identify(FolderUtf8(folder).c_str(), product, sizeof product, hash, sizeof hash) == 0) {
        return false;
    }
    id.clear();
    bool latin = product[0] != '\0';
    for (const char* p = product; *p != '\0'; ++p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (c >= 0x80) {
            latin = false;
            break;
        }
        if (std::isalnum(c)) {
            id.push_back(static_cast<char>(std::toupper(c)));
        }
    }
    if (!latin || id.empty()) {
        id = "H";
        for (const char* p = hash; *p != '\0'; ++p) {
            id.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(*p))));
        }
    }
    title = product[0] != '\0' ? product : Utf8FromPath(folder.filename());
    return id.size() > 1;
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
/// (SaveLocations). The engine's own answer, bgi_reader_game_save_dir, is written into one
/// buffer at each call, so it is only called from the engine's thread and a copy is kept here.
std::mutex g_game_mutex;
std::string g_game_id;
std::string g_save_folder;

void SetGame(const std::string& id) {
    const char* folder = id.empty() ? nullptr : bgi_reader_game_save_dir();
    const std::lock_guard<std::mutex> lock{g_game_mutex};
    g_game_id = id;
    g_save_folder = folder != nullptr ? folder : "";
}

/// The engine writes its save files itself, with no one place to hear it from, so its folder is
/// watched, the folders in it too. Called from the engine's C code: nothing may be thrown out of it.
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

/// The game is about to start (src/host/libretro/core.c): its folder of what it writes, games/<its
/// folder's name> in the save folder, is handed to save sync, which puts the newest save there
/// before the engine reads BGI.gdb and its saves. The program waits for the service meanwhile.
void StartingNow();

/// Called from the engine's C code: nothing may be thrown out of it, and a failure leaves the
/// game to start without save sync.
void Starting() {
    try {
        StartingNow();
    } catch (const std::exception& error) {
        // No "save sync" in a core's strings: release-check.py refuses a published core with it.
        ReaderLibretro::Log(READER_CORE_LOG_ERROR, std::string("the game's save folder: ") + error.what());
    } catch (...) {
    }
}

void StartingNow() {
    const reader_core_host* host = Host();
    std::string id, title;
    GameOf(bgi_reader_game_path(), id, title);
    SetGame(id);
    g_save_watch.Reset();
    const char* folder = bgi_reader_game_save_dir();
    if (host == nullptr || !READER_LIBRETRO_HOST_HAS(saves_opening) || id.empty() || folder == nullptr ||
        *folder == '\0') {
        return;
    }
    std::error_code error;
    std::filesystem::create_directories(PathFromUtf8(folder), error);
    const reader_core_save_location where{sizeof(reader_core_save_location), READER_CORE_SAVE_FOLDER, id.c_str(),
                                          folder};
    const reader_core_saves saves{sizeof(reader_core_saves), id.c_str(), title.c_str(), 0, &where, 1};
    host->saves_opening(host->user, &saves);
}

// ---- The game's life ----

void BeforeLoad() {
    BgiReader_OnFrame = &Frame;
    BgiReader_FramesDue = &ReaderLibretro::FramesDue;
    BgiReader_OnStarting = &Starting;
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
    GameOf(bgi_reader_game_path(), id, title);
    SetGame(id);
    g_save_watch.Reset();
    // The engine as the game's module: an engine script that names BGI reads every BGI game that
    // has no script of its own. Told before the game, which is when the script is chosen.
    if (READER_LIBRETRO_HOST_HAS(module_loaded)) {
        host->module_loaded(host->user, "BGI", 0, 0, "");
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
    glue.fixed_options = FixedOptions;
    glue.before_load = &BeforeLoad;
    glue.game_loaded = &GameLoaded;
    glue.game_unloading = &GameUnloading;
    glue.save_locations = &SaveLocations;
    glue.makes_up_late_frames = true;
    glue.pointer_is_mouse = true;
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
