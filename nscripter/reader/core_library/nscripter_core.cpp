// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The NScripter engine as a core of Furoshiki (cores/reader_core.h at the top of the repository):
// its libretro front (reader/libretro/nscripter_libretro.cpp) with the libretro host every
// libretro-made core shares (cores/libretro/libretro_core.*) as its frontend. This file is the
// core's part: the description of the "console", how a game's folder is told apart, its saves, and
// the engine's text block as memory.

#include <algorithm>
#include <array>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

#include "libretro.h"
#include "libretro_core.h"
#include "save_watch.h"
#include "identify/nscripter.h"
#include "nscripter_core.h"
#include "reader_text.h"
#include "sjis2utf16.h"

namespace {

using ReaderLibretro::Host;

// ---- NScripter as the reader knows it ----

/// The keys the libretro front gives the joypad: A confirms, B is the right button, R2 skips.
const reader_core_button Buttons[] = {
    {"Confirm", RETRO_DEVICE_ID_JOYPAD_A}, {"Menu", RETRO_DEVICE_ID_JOYPAD_B},
    {"X", RETRO_DEVICE_ID_JOYPAD_X},       {"Y", RETRO_DEVICE_ID_JOYPAD_Y},
    {"Backlog", RETRO_DEVICE_ID_JOYPAD_L},       {"Backlog forward", RETRO_DEVICE_ID_JOYPAD_R},
    {"Skip", RETRO_DEVICE_ID_JOYPAD_R2},
    {"Start", RETRO_DEVICE_ID_JOYPAD_START}, {"Auto", RETRO_DEVICE_ID_JOYPAD_SELECT},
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
    info.key = "nscripter";
    info.name = "NScripter";
    info.version = "0.1.0 (OnscripterYuri c8d053c, Ponscripter ba457e4)";
    info.system = "NScripter";
    info.short_name = "NScripter";
    info.app_key = "nscripter";
    info.app_name = "NScripter";
    info.media_prefix = "nscripter_";
    info.game_id_pattern = "[A-Z0-9_]+";
    info.game_id_upper = 1;
    info.game_page = "";
    // Furoshiki 0.7 has no address of its own for this engine's scripts and takes the core's.
    info.script_index_url = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/nscripter/index.json";
    info.button_yes = RETRO_DEVICE_ID_JOYPAD_A;
    info.button_up = RETRO_DEVICE_ID_JOYPAD_UP;
    info.button_down = RETRO_DEVICE_ID_JOYPAD_DOWN;
    info.button_left = RETRO_DEVICE_ID_JOYPAD_LEFT;
    info.button_right = RETRO_DEVICE_ID_JOYPAD_RIGHT;
    info.button_press_ms = 80;
    info.pick_step_ms = 220;
    // A profile's places in the game's own pixels; most of the engine's games are 640x480.
    // The text's places come from the engine, in its picture's size.
    info.screen_width = 640.0f;
    info.screen_height = 480.0f;
    // No processor: the reader reads the engine's text block, not addresses.
    info.cpu.family = "nscripter";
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

// ---- The reader's way in: the engine's text block (reader/engine/reader_text.cpp) ----

constexpr uint64_t TextBase = 0x10000000u;

size_t ReadMemory(uint64_t address, void* buffer, size_t size) {
    return address >= TextBase ? ReaderText::ReadBlock(address - TextBase, buffer, size) : 0;
}

uint32_t MemoryRegions(reader_core_region* regions, uint32_t capacity) {
    if (regions != nullptr && capacity > 0) {
        regions[0] = reader_core_region{};
        regions[0].base = TextBase;
        regions[0].size = ReaderText::BlockSize();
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

/// The first text after a command of the script's define block ('caption "..."'), in UTF-8.
std::string TextOf(const std::string& script, std::string_view command, bool utf8) {
    size_t line = 0;
    while (line < script.size()) {
        size_t end = script.find_first_of("\r\n", line);
        end = end == std::string::npos ? script.size() : end;
        size_t at = script.find_first_not_of(" \t", line);
        if (at < end && script.compare(at, 5, "*game") != 0 && script.compare(at, command.size(), command) == 0) {
            at = script.find_first_not_of(" \t", at + command.size());
            const size_t close = at < end && script[at] == '"' ? script.find('"', at + 1) : std::string::npos;
            if (close < end && utf8) {
                return script.substr(at + 1, close - at - 1);
            }
            if (close < end) {
                static const SJIS2UTF16 table = [] {
                    SJIS2UTF16 made;
                    made.init();
                    return made;
                }();
                std::string text;
                for (size_t i = at + 1; i < close; ++i) {
                    const auto byte = static_cast<unsigned char>(script[i]);
                    unsigned code = byte;
                    if ((byte & 0xE0) == 0xA0 || (byte & 0xE0) == 0xC0) { // half-width katakana
                        code = byte - 0xA0u + 0xFF60u;
                    } else if (byte >= 0x80 && i + 1 < close) {
                        code = table.conv2UTF16(static_cast<unsigned short>(byte << 8 | static_cast<unsigned char>(script[++i])));
                    }
                    if (code < 0x80) {
                        text.push_back(static_cast<char>(code));
                    } else {
                        unsigned char bytes[4] = {};
                        text.append(reinterpret_cast<const char*>(bytes),
                                    static_cast<size_t>(table.convUTF16ToUTF8(bytes, static_cast<unsigned short>(code))));
                    }
                }
                return text;
            }
        }
        line = end + 1;
    }
    return {};
}

using Identify::PcGame::Foreign;

/// The titles in the first `most` bytes of a script: its version box's and its window's.
std::array<std::string, 2> TitlesIn(const std::filesystem::path& script, size_t most) {
    std::error_code error;
    const auto size = std::filesystem::file_size(script, error);
    std::string data(error ? 0 : static_cast<size_t>(std::min<uintmax_t>(size, most)), '\0');
    std::ifstream in(script, std::ios::binary);
    in.read(data.data(), static_cast<std::streamsize>(data.size()));
    data.resize(static_cast<size_t>(in.gcount()));
    const std::string name = Identify::Nscripter::LowerName(script);
    if (name == "nscript.dat" || name == "pscript.dat") {
        std::transform(data.begin(), data.end(), data.begin(), [](char c) { return static_cast<char>(c ^ 0x84); });
    } else if (name == "nscr_sec.dat") {
        static constexpr unsigned char Key[] = {0x79, 0x57, 0x0d, 0x80, 0x04};
        for (size_t i = 0; i < data.size(); ++i) {
            data[i] = static_cast<char>(data[i] ^ Key[i % std::size(Key)]);
        }
    }
    const bool utf8 = Identify::Nscripter::IsPonscripter(name);
    return {TextOf(data, "versionstr", utf8), TextOf(data, "caption", utf8)};
}

/// The titles a script gives its version box and its window, as they are written there.
std::array<std::string, 2> TitlesOf(const std::filesystem::path& script) {
    // The commands are in the define block. It is at the start of most scripts; Tsukihime's is near
    // the end of five megabytes. Without a title the ID would be made from the folder's name.
    const auto titles = TitlesIn(script, 256u << 10);
    return titles[0].empty() && titles[1].empty() ? TitlesIn(script, 64u << 20) : titles;
}

/// A game's ID (shared/identify/nscripter.h) and its title: the script's own where it is Japanese,
/// else the program's name or its folder's. `former`: the ID that earlier versions gave.
bool GameOf(const std::string& path, std::string& id, std::string& title, std::string* former = nullptr) {
    const std::filesystem::path file = PathFromUtf8(path);
    const std::filesystem::path script = Identify::Nscripter::Script(file);
    if (script.empty()) {
        return false;
    }
    const std::string stem = Utf8FromPath(file.stem()), folder = Utf8FromPath(file.parent_path().filename());
    const auto [version, caption] = TitlesOf(script);
    title = Foreign(version) ? version : Foreign(caption) ? caption : Foreign(stem) || folder.empty() ? stem : folder;
    id = Identify::Nscripter::IdOf(file, script, version.empty() ? caption : version);
    if (former != nullptr) {
        *former = Identify::Nscripter::FormerIdOf(file, title);
    }
    return true;
}

int32_t IdentifyGame(const char* path, char* id, size_t id_size, char* title, size_t title_size) {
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
    const std::string folder = id.empty() ? std::string{} : NscripterSaveFolder(NscripterProgram());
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
        if (!id.empty() && !folder.empty() && g_save_watch.ChangedUtf8(folder.c_str())) {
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
    GameOf(NscripterProgram(), id, title);
    // The engine as the game's module: an engine script that names NSCRIPTER reads every NScripter
    // game that has no script of its own. Told before the game, which is when the script is chosen.
    if (READER_LIBRETRO_HOST_HAS(module_loaded)) {
        host->module_loaded(host->user, "NSCRIPTER", 0, 0, "");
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
    glue.identify = &IdentifyGame;
    glue.game_loaded = &GameLoaded;
    glue.game_unloading = &GameUnloading;
    glue.save_locations = &SaveLocations;
    glue.makes_up_late_frames = true;
    glue.pointer_is_mouse = true;
    glue.says_why_not_loaded = true;
    return glue;
}

ReaderLibretro::Glue g_glue;

} // namespace

// ---- What the libretro front asks (nscripter_core.h) ----

std::string NscripterGameFolder(const std::string& program) {
    return Utf8FromPath(PathFromUtf8(program).parent_path());
}

namespace {
std::filesystem::path AllSaves() {
    return PathFromUtf8(ReaderLibretro::SavesFolder()) / "NScripter";
}
} // namespace

std::string NscripterSaveFolder(const std::string& program) {
    std::string id, title, former;
    if (!GameOf(program, id, title, &former)) {
        return {};
    }
    return Utf8FromPath(Identify::PcGame::SaveFolder(AllSaves(), id, former));
}

/// The game's save folder has to be there before the engine reads it. Save sync then puts the newest
/// save in it; the program waits for the service meanwhile. A failure leaves the game to start
/// without it.
unsigned NscripterTicks() {
    return ReaderLibretro::FramesDue();
}

void NscripterStarting() {
    try {
        std::string id, title, former;
        GameOf(NscripterProgram(), id, title, &former);
        if (!Identify::PcGame::CarrySaves(AllSaves(), id, former)) {
            ReaderLibretro::Log(READER_CORE_LOG_WARNING, "the game's saves could not be copied to a folder of their own");
        }
        SetGame(id);
        std::error_code error;
        const std::string folder = NscripterSaveFolder(NscripterProgram());
        std::filesystem::create_directories(PathFromUtf8(folder), error);
        g_save_watch.Reset();
        const reader_core_host* host = Host();
        if (host == nullptr || !READER_LIBRETRO_HOST_HAS(saves_opening) || id.empty() || folder.empty()) {
            return;
        }
        const reader_core_save_location where{sizeof(reader_core_save_location), READER_CORE_SAVE_FOLDER,
                                              id.c_str(), folder.c_str()};
        const reader_core_saves saves{sizeof(reader_core_saves), id.c_str(), title.c_str(), 0, &where, 1};
        host->saves_opening(host->user, &saves);
    } catch (const std::exception& error) {
        ReaderLibretro::Log(READER_CORE_LOG_ERROR, std::string("the game's save folder: ") + error.what());
    }
}

void NscripterFrame(uint32_t width, uint32_t height) {
    const reader_core_host* host = Host();
    if (host != nullptr && host->frame != nullptr) {
        host->frame(host->user, width, height);
    }
    WatchSaves();
}

void NscripterLogError(const std::string& message) {
    ReaderLibretro::Log(READER_CORE_LOG_ERROR, "NScripter: " + message);
}

void NscripterLogWarning(const std::string& message) {
    ReaderLibretro::Log(READER_CORE_LOG_WARNING, "NScripter: " + message);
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
