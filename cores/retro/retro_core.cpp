// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// A console played by a libretro emulator that is already on the computer (Batocera's, a
// distribution's, RetroArch's): the emulator's own *_libretro.so is loaded as it is, and
// libretro/libretro_core.* is its frontend, as for the cores that are linked with their emulator.
// One module for each console, chosen by READER_RETRO_CONSOLE (an entry of Consoles below). The
// file is looked for in the folder FUROSHIKI_LIBRETRO names, the console's system folder, beside
// the core, and where Linux distributions put them.
//
// These games have no game script: the console's memory can be read, and nothing is hooked.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "libretro.h"
#include "libretro_core.h"

namespace {

using ReaderLibretro::Host;
using ReaderLibretro::Log;
namespace fs = std::filesystem;

// ---- The consoles ----

enum class Kind { Gba, MegaDrive, Famicom, PcEngine };

struct Console {
    const char* key;
    const char* name; ///< The emulator's
    const char* system;
    const char* short_name;
    const char* app_key;
    const char* id_prefix;
    const char* id_pattern;
    Kind kind;
    float width, height;
    std::array<const char*, 4> libraries; ///< The emulator's file, the first that is there
    std::array<const char*, 5> types;
    std::array<const char*, 12> options; ///< Core options that are always so: name, value...
};

constexpr Console Consoles[] = {
    {"gba", "mGBA", "Game Boy Advance", "GBA", "gba-reader", "GBA-", "GBA-[0-9A-Z]{4,8}", Kind::Gba, 240, 160,
     {"mgba_libretro"}, {"gba"}, {"mgba_skip_bios", "ON"}},
    {"md", "Genesis Plus GX", "Mega Drive", "MD", "md-reader", "MD-", "MD-[0-9A-F]{8}", Kind::MegaDrive, 320, 224,
     {"genesisplusgx_libretro", "genesis_plus_gx_libretro", "picodrive_libretro"}, {"md", "gen", "smd", "bin"}, {}},
    {"nes", "FCEUmm", "Famicom", "FC", "nes-reader", "NES-", "NES-[0-9A-F]{8}", Kind::Famicom, 256, 240,
     {"fceumm_libretro", "nestopia_libretro"}, {"nes"}, {}},
    {"pce", "Beetle PCE Fast", "PC Engine", "PCE", "pce-reader", "PCE-", "PCE-[0-9A-F]{8}", Kind::PcEngine, 256, 224,
     {"pce_fast_libretro", "mednafen_pce_fast_libretro", "pce_libretro"}, {"pce"}, {}},
};
constexpr const Console& This = Consoles[READER_RETRO_CONSOLE];

// ---- The emulator's own functions ----

#define RETRO_FUNCTIONS(X)                                                                                             \
    X(void, retro_set_environment, (retro_environment_t a), (a))                                                       \
    X(void, retro_set_video_refresh, (retro_video_refresh_t a), (a))                                                   \
    X(void, retro_set_audio_sample, (retro_audio_sample_t a), (a))                                                     \
    X(void, retro_set_audio_sample_batch, (retro_audio_sample_batch_t a), (a))                                         \
    X(void, retro_set_input_poll, (retro_input_poll_t a), (a))                                                         \
    X(void, retro_set_input_state, (retro_input_state_t a), (a))                                                       \
    X(void, retro_init, (), ())                                                                                        \
    X(void, retro_deinit, (), ())                                                                                      \
    X(unsigned, retro_api_version, (), ())                                                                             \
    X(void, retro_get_system_info, (retro_system_info * a), (a))                                                       \
    X(void, retro_get_system_av_info, (retro_system_av_info * a), (a))                                                 \
    X(void, retro_set_controller_port_device, (unsigned a, unsigned b), (a, b))                                        \
    X(void, retro_reset, (), ())                                                                                       \
    X(void, retro_run, (), ())                                                                                         \
    X(size_t, retro_serialize_size, (), ())                                                                            \
    X(bool, retro_serialize, (void* a, size_t b), (a, b))                                                              \
    X(bool, retro_unserialize, (const void* a, size_t b), (a, b))                                                      \
    X(void, retro_cheat_reset, (), ())                                                                                 \
    X(void, retro_cheat_set, (unsigned a, bool b, const char* c), (a, b, c))                                           \
    X(bool, retro_load_game, (const retro_game_info* a), (a))                                                          \
    X(bool, retro_load_game_special, (unsigned a, const retro_game_info* b, size_t c), (a, b, c))                      \
    X(void, retro_unload_game, (), ())                                                                                 \
    X(unsigned, retro_get_region, (), ())                                                                              \
    X(void*, retro_get_memory_data, (unsigned a), (a))                                                                 \
    X(size_t, retro_get_memory_size, (unsigned a), (a))

#define RETRO_POINTER(result, name, parameters, arguments) result(*name) parameters = nullptr;
struct Emulator {
    RETRO_FUNCTIONS(RETRO_POINTER)
    void* library = nullptr;
} emulator;
#undef RETRO_POINTER

/// Loads the emulator's file, once; false when it is nowhere, or is no libretro core.
bool LoadEmulator() {
    static bool tried = false;
    if (tried) {
        return emulator.library != nullptr;
    }
    tried = true;
    std::vector<std::string> folders;
    if (const char* named = std::getenv("FUROSHIKI_LIBRETRO"); named != nullptr && *named != 0) {
        folders.emplace_back(named);
    }
    folders.push_back(ReaderLibretro::SystemFolder());
    folders.push_back(ReaderLibretro::CoreFolder());
    for (const char* folder : {"/usr/lib/libretro", "/usr/lib64/libretro", "/usr/lib/x86_64-linux-gnu/libretro"}) {
        folders.emplace_back(folder);
    }
    std::string last;
    for (const char* name : This.libraries) {
        for (const std::string& folder : folders) {
            if (name == nullptr || folder.empty()) {
                continue;
            }
            const std::string file = folder + "/" + name + ".so";
            std::error_code error;
            if (!fs::exists(file, error)) {
                continue;
            }
            void* library = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
            if (library == nullptr) {
                const char* why = dlerror();
                last = why != nullptr ? why : file;
                continue;
            }
            bool whole = true;
#define RETRO_FIND(result, name, parameters, arguments)                                                                \
    emulator.name = reinterpret_cast<decltype(emulator.name)>(dlsym(library, #name));                                  \
    whole = whole && emulator.name != nullptr;
            RETRO_FUNCTIONS(RETRO_FIND)
#undef RETRO_FIND
            if (whole && emulator.retro_api_version() == RETRO_API_VERSION) {
                emulator.library = library;
                Log(READER_CORE_LOG_INFO, std::string(This.name) + ": " + file);
                return true;
            }
            last = file + " is not a libretro core";
            emulator = Emulator{};
            dlclose(library);
        }
    }
    Log(READER_CORE_LOG_ERROR, std::string(This.name) + ": the emulator's file " + This.libraries[0] +
                                   ".so was not found" + (last.empty() ? "" : ": " + last));
    return false;
}

// ---- Battery saves: <saves>/<the game's file>.srm, as RetroArch keeps them ----

std::string game_path;
fs::path save_path;
std::vector<uint8_t> saved;
std::chrono::steady_clock::time_point save_looked;

void WriteSave(bool closing) {
    if (save_path.empty()) {
        return;
    }
    const auto* data = static_cast<const uint8_t*>(emulator.retro_get_memory_data(RETRO_MEMORY_SAVE_RAM));
    const size_t size = emulator.retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (data == nullptr || size == 0 || (saved.size() == size && std::equal(saved.begin(), saved.end(), data))) {
        return;
    }
    std::vector<uint8_t> now(data, data + size);
    std::error_code error;
    fs::create_directories(save_path.parent_path(), error);
    const fs::path part = save_path.string() + ".part";
    std::ofstream out(part, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(now.data()), static_cast<std::streamsize>(now.size()));
    out.close();
    if (out.fail()) {
        Log(READER_CORE_LOG_ERROR, "the save could not be written: " + save_path.string());
        fs::remove(part, error);
        return;
    }
    fs::rename(part, save_path, error);
    if (error) {
        Log(READER_CORE_LOG_ERROR, "the save could not be put in place: " + save_path.string());
        return;
    }
    saved = std::move(now);
    if (const reader_core_host* host = Host(); host != nullptr && host->saved != nullptr && !closing) {
        host->saved(host->user, save_path.string().c_str());
    }
}

void ReadSave() {
    auto* data = static_cast<uint8_t*>(emulator.retro_get_memory_data(RETRO_MEMORY_SAVE_RAM));
    const size_t size = emulator.retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    saved.clear();
    save_path = fs::path(ReaderLibretro::SavesFolder()) / (fs::path(game_path).stem().string() + ".srm");
    save_looked = std::chrono::steady_clock::now();
    if (data == nullptr || size == 0) {
        return;
    }
    if (std::ifstream in(save_path, std::ios::binary); in) {
        const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::memcpy(data, bytes.data(), std::min(size, bytes.size()));
        if (bytes.size() > size) {
            // Larger than this emulator's: kept as it is, under another name, before any write.
            std::error_code error;
            fs::copy_file(save_path, save_path.string() + ".larger", fs::copy_options::skip_existing, error);
        }
    }
    saved.assign(data, data + size);
}

// ---- Which game a file is ----

uint32_t Crc32(const std::vector<char>& bytes) {
    static const auto table = [] {
        std::array<uint32_t, 256> made{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t value = i;
            for (int bit = 0; bit < 8; ++bit) {
                value = (value & 1) != 0 ? 0xEDB88320u ^ (value >> 1) : value >> 1;
            }
            made[i] = value;
        }
        return made;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for (const char byte : bytes) {
        crc = table[(crc ^ static_cast<uint8_t>(byte)) & 0xFF] ^ (crc >> 8);
    }
    return ~crc;
}

/// The game's ID and its name: the file's own, without what a dump's name says in brackets.
bool IdentifyFile(const std::string& path, std::string& id, std::string& title) {
    std::error_code error;
    const auto size = fs::file_size(path, error);
    constexpr uintmax_t Largest = 256u << 20;
    if (error || size < 256 || size > Largest) {
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto has = [&](size_t at, const char* text) {
        const size_t length = std::strlen(text);
        return bytes.size() >= at + length && std::memcmp(bytes.data() + at, text, length) == 0;
    };
    std::string type = fs::path(path).extension().string();
    std::transform(type.begin(), type.end(), type.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string code;
    switch (This.kind) {
    case Kind::Gba:
        if (static_cast<uint8_t>(bytes[0xB2]) != 0x96) {
            return false; // every cartridge the console starts has it
        }
        code.assign(bytes.data() + 0xAC, 4);
        if (!std::all_of(code.begin(), code.end(), [](unsigned char c) { return std::isdigit(c) || (c >= 'A' && c <= 'Z'); })) {
            code.clear(); // homemade, without a code
        }
        break;
    case Kind::MegaDrive:
        // A .bin is many things; a cartridge's says SEGA in its header (.smd is interleaved).
        if (type == ".bin" && !has(0x100, "SEGA") && !has(0x101, "SEGA")) {
            return false;
        }
        break;
    case Kind::Famicom:
        if (!has(0, "NES\x1A")) {
            return false;
        }
        break;
    case Kind::PcEngine:
        break;
    }
    if (code.empty()) {
        char text[9];
        std::snprintf(text, sizeof(text), "%08X", Crc32(bytes));
        code = text;
    }
    id = This.id_prefix + code;
    title = fs::path(path).stem().string();
    for (const char* open : {" (", " ["}) {
        if (const size_t at = title.find(open); at != std::string::npos && at > 0) {
            title.resize(at);
        }
    }
    return true;
}

int32_t Identify(const char* path, char* id, size_t id_size, char* title, size_t title_size) {
    std::string game_id, name;
    if (path == nullptr || id == nullptr || id_size == 0 || !IdentifyFile(path, game_id, name)) {
        return -1;
    }
    std::snprintf(id, id_size, "%s", game_id.c_str());
    if (title != nullptr && title_size > 0) {
        std::snprintf(title, title_size, "%s", name.c_str());
    }
    return 0;
}

// ---- The console as the program knows it ----

// A button's name says its place on the controller in hand (A the bottom one, B the right one);
// its bit is libretro's. On the consoles whose letters are Nintendo's or NEC's the bottom button is
// the game's A or I, as on the DS; the others' buttons keep their places.
constexpr bool ByLetter = This.kind == Kind::Gba || This.kind == Kind::Famicom || This.kind == Kind::PcEngine;
const reader_core_button Buttons[] = {
    {"A", ByLetter ? RETRO_DEVICE_ID_JOYPAD_A : RETRO_DEVICE_ID_JOYPAD_B},
    {"B", ByLetter ? RETRO_DEVICE_ID_JOYPAD_B : RETRO_DEVICE_ID_JOYPAD_A},
    {"X", ByLetter ? RETRO_DEVICE_ID_JOYPAD_X : RETRO_DEVICE_ID_JOYPAD_Y},
    {"Y", ByLetter ? RETRO_DEVICE_ID_JOYPAD_Y : RETRO_DEVICE_ID_JOYPAD_X},
    {"L1", RETRO_DEVICE_ID_JOYPAD_L},
    {"R1", RETRO_DEVICE_ID_JOYPAD_R},
    {"L2", RETRO_DEVICE_ID_JOYPAD_L2},
    {"R2", RETRO_DEVICE_ID_JOYPAD_R2},
    {"L3", RETRO_DEVICE_ID_JOYPAD_L3},
    {"R3", RETRO_DEVICE_ID_JOYPAD_R3},
    {"Start", RETRO_DEVICE_ID_JOYPAD_START},
    {"Select", RETRO_DEVICE_ID_JOYPAD_SELECT},
    {"Up", RETRO_DEVICE_ID_JOYPAD_UP},
    {"Down", RETRO_DEVICE_ID_JOYPAD_DOWN},
    {"Left", RETRO_DEVICE_ID_JOYPAD_LEFT},
    {"Right", RETRO_DEVICE_ID_JOYPAD_RIGHT},
};

const char* const AspectChoices[] = {"auto", "4:3", "16:9", "stretch"};
const char* const AspectLabels[] = {"Automatic", "4:3", "16:9", "Stretch"};
const reader_core_setting Settings[] = {
    {READER_CORE_SETTING_ASPECT, nullptr, READER_CORE_SETTING_CHOICE, "auto", 0, 0, 0, AspectChoices,
     static_cast<uint32_t>(std::size(AspectChoices))},
    {READER_CORE_SETTING_FRAME_LIMIT, nullptr, READER_CORE_SETTING_SWITCH, "1", 0, 0, 0, nullptr, 0},
    {READER_CORE_SETTING_VOLUME, nullptr, READER_CORE_SETTING_NUMBER, "100", 0, 100, 5, nullptr, 0},
    {READER_CORE_SETTING_CRT, nullptr, READER_CORE_SETTING_TEXT, "", 0, READER_CORE_CRT_SCREENS, 0, nullptr, 0},
    {READER_CORE_SETTING_SPEED, nullptr, READER_CORE_SETTING_NUMBER, "100", 0, 1000, 10, nullptr, 0},
};
const char* const* const SettingLabels[] = {AspectLabels, nullptr, nullptr, nullptr, nullptr};
static_assert(std::size(SettingLabels) == std::size(Settings));

/// The glue needs the options as a list that ends with null; a console without any has none.
const char* const* FixedOptions() {
    static const char* list[This.options.size() + 2]{};
    std::copy(This.options.begin(), This.options.end(), list);
    return list;
}

reader_core_info MakeInfo() {
    reader_core_info info{};
    info.struct_size = sizeof(info);
    info.api_version = READER_CORE_API_VERSION;
    info.key = This.key;
    info.name = This.name;
    info.version = "libretro";
    info.system = This.system;
    info.short_name = This.short_name;
    info.app_key = This.app_key;
    info.app_name = This.name;
    info.media_prefix = "furoshiki_";
    info.game_id_pattern = This.id_pattern;
    info.game_id_upper = 1;
    info.game_page = "";
    info.script_index_url = "";
    info.script_system = This.key;
    info.button_yes = Buttons[0].bit;
    info.button_up = RETRO_DEVICE_ID_JOYPAD_UP;
    info.button_down = RETRO_DEVICE_ID_JOYPAD_DOWN;
    info.button_left = RETRO_DEVICE_ID_JOYPAD_LEFT;
    info.button_right = RETRO_DEVICE_ID_JOYPAD_RIGHT;
    info.button_press_ms = 60;
    info.pick_step_ms = 150;
    info.screen_width = This.width;
    info.screen_height = This.height;
    info.file_types = This.types.data();
    info.file_type_count = static_cast<uint32_t>(
        std::count_if(This.types.begin(), This.types.end(), [](const char* type) { return type != nullptr; }));
    info.buttons = Buttons;
    info.button_count = static_cast<uint32_t>(std::size(Buttons));
    info.cpu.family = "none";
    info.cpu.hook_alignment = 1;
    info.cpu.highest_address = 0xFFFFFFFFULL;
    info.settings = Settings;
    info.setting_count = static_cast<uint32_t>(std::size(Settings));
    info.setting_choice_labels = SettingLabels;
    info.port_count = 4;
    return info;
}

// ---- The console's memory, from 0 ----

size_t ReadMemory(uint64_t address, void* buffer, size_t size) {
    if (emulator.library == nullptr || game_path.empty()) {
        return 0;
    }
    const auto* data = static_cast<const uint8_t*>(emulator.retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
    const size_t all = emulator.retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
    if (data == nullptr || address >= all) {
        return 0;
    }
    size = std::min<size_t>(size, all - static_cast<size_t>(address));
    std::memcpy(buffer, data + address, size);
    return size;
}

int32_t WriteMemory(uint64_t address, const void* buffer, size_t size) {
    if (emulator.library == nullptr || game_path.empty()) {
        return -1;
    }
    auto* data = static_cast<uint8_t*>(emulator.retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM));
    const size_t all = emulator.retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
    if (data == nullptr || address >= all || size > all - static_cast<size_t>(address)) {
        return -1;
    }
    std::memcpy(data + address, buffer, size);
    return 0;
}

uint32_t MemoryRegions(reader_core_region* regions, uint32_t capacity) {
    const size_t all = emulator.library != nullptr && !game_path.empty()
                           ? emulator.retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM)
                           : 0;
    if (all == 0) {
        return 0;
    }
    if (regions != nullptr && capacity > 0) {
        regions[0] = {0, all, READER_CORE_REGION_READ | READER_CORE_REGION_WRITE, 2};
    }
    return 1;
}

// ---- A game begins and ends ----

void GameLoaded() {
    ReadSave();
    const reader_core_host* host = Host();
    if (host == nullptr) {
        return;
    }
    std::string id, title;
    IdentifyFile(game_path, id, title);
    if (host->game_loading != nullptr) {
        host->game_loading(host->user);
    }
    if (host->game_loaded != nullptr) {
        host->game_loaded(host->user, id.c_str(), title.c_str());
    }
}

void GameUnloading() {
    WriteSave(true);
}

ReaderLibretro::Glue MakeGlue() {
    ReaderLibretro::Glue glue;
    glue.info = MakeInfo();
    glue.read_memory = &ReadMemory;
    glue.write_memory = &WriteMemory;
    glue.memory_regions = &MemoryRegions;
    glue.identify = &Identify;
    glue.fixed_options = FixedOptions();
    glue.game_loaded = &GameLoaded;
    glue.game_unloading = &GameUnloading;
    return glue;
}

ReaderLibretro::Glue glue;

} // namespace

// ---- What libretro_core.cpp calls by name ----

extern "C" {

void retro_set_environment(retro_environment_t callback) {
    if (LoadEmulator()) {
        emulator.retro_set_environment(callback);
    }
}

bool retro_load_game(const retro_game_info* game) {
    if (emulator.library == nullptr || game == nullptr) {
        return false;
    }
    game_path = game->path != nullptr ? game->path : "";
    if (!emulator.retro_load_game(game)) {
        game_path.clear();
        return false;
    }
    return true;
}

void retro_unload_game() {
    if (emulator.library != nullptr) {
        emulator.retro_unload_game();
    }
    game_path.clear();
    save_path.clear();
}

void retro_run() {
    emulator.retro_run();
    const reader_core_host* host = Host();
    if (host != nullptr && host->frame != nullptr) {
        host->frame(host->user, static_cast<uint32_t>(This.width), static_cast<uint32_t>(This.height));
    }
    if (const auto now = std::chrono::steady_clock::now(); now - save_looked > std::chrono::seconds(3)) {
        save_looked = now;
        WriteSave(false);
    }
}

// The rest go to the emulator as they are, and answer nothing where there is none.
#define RETRO_FORWARD(result, name, parameters, arguments)                                                             \
    result name parameters {                                                                                           \
        return emulator.library != nullptr ? emulator.name arguments : result();                                       \
    }
RETRO_FORWARD(void, retro_set_video_refresh, (retro_video_refresh_t a), (a))
RETRO_FORWARD(void, retro_set_audio_sample, (retro_audio_sample_t a), (a))
RETRO_FORWARD(void, retro_set_audio_sample_batch, (retro_audio_sample_batch_t a), (a))
RETRO_FORWARD(void, retro_set_input_poll, (retro_input_poll_t a), (a))
RETRO_FORWARD(void, retro_set_input_state, (retro_input_state_t a), (a))
RETRO_FORWARD(void, retro_init, (), ())
RETRO_FORWARD(void, retro_deinit, (), ())
RETRO_FORWARD(void, retro_get_system_info, (retro_system_info * a), (a))
RETRO_FORWARD(void, retro_get_system_av_info, (retro_system_av_info * a), (a))
RETRO_FORWARD(void, retro_set_controller_port_device, (unsigned a, unsigned b), (a, b))
RETRO_FORWARD(size_t, retro_serialize_size, (), ())
RETRO_FORWARD(bool, retro_serialize, (void* a, size_t b), (a, b))
RETRO_FORWARD(bool, retro_unserialize, (const void* a, size_t b), (a, b))
RETRO_FORWARD(void, retro_cheat_reset, (), ())
RETRO_FORWARD(void, retro_cheat_set, (unsigned a, bool b, const char* c), (a, b, c))
#undef RETRO_FORWARD

READER_CORE_EXPORT const reader_core_api* READER_CORE_CALL reader_core_get(uint32_t api_version) {
    if (api_version != READER_CORE_API_VERSION) {
        return nullptr;
    }
    if (glue.info.struct_size == 0) {
        glue = MakeGlue();
    }
    return ReaderLibretro::MakeApi(glue);
}

} // extern "C"
