// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Neko Project II kai as a core of Furoshiki (cores/reader_core.h at the top of the repository): its
// libretro build with the libretro host that every libretro-made core shares (cores/libretro) as its
// frontend. This file is the core's part: the PC-98's description, how a game's disk is told apart,
// its saves, the program's settings as NP2kai's options, and the text on the screen as memory
// (reader/core/text_screen.h).

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <string>

#include "libretro.h"
#include "libretro_core.h"
#include "identify/pc98.h"
#include "library/discs.h"
#include "reader/core/front.h"
#include "reader/core/text_screen.h"

extern "C" unsigned char mem[]; // NP2kai's: the machine's memory from address 0

namespace {

using ReaderLibretro::Host;

// ---- The PC-98 as the reader knows it ----

/// The keys and mouse buttons that reader/core/input.cpp gives the joypad.
const reader_core_button Buttons[] = {
    {"Return", RETRO_DEVICE_ID_JOYPAD_A},     {"Esc", RETRO_DEVICE_ID_JOYPAD_B},
    {"Space", RETRO_DEVICE_ID_JOYPAD_X},      {"Left click", RETRO_DEVICE_ID_JOYPAD_Y},
    {"Right click", RETRO_DEVICE_ID_JOYPAD_L}, {"Ctrl", RETRO_DEVICE_ID_JOYPAD_R},
    {"Shift", RETRO_DEVICE_ID_JOYPAD_L2},     {"Tab", RETRO_DEVICE_ID_JOYPAD_R2},
    {"F1", RETRO_DEVICE_ID_JOYPAD_START},     {"F2", RETRO_DEVICE_ID_JOYPAD_SELECT},
    {"Up", RETRO_DEVICE_ID_JOYPAD_UP},        {"Down", RETRO_DEVICE_ID_JOYPAD_DOWN},
    {"Left", RETRO_DEVICE_ID_JOYPAD_LEFT},    {"Right", RETRO_DEVICE_ID_JOYPAD_RIGHT},
};

const char* const FileTypes[] = {"hdi", "nhd", "thd", "hdn", "d88", "88d", "d98", "98d", "fdi",
                                 "xdf", "hdm", "nfd", "dcp", "dcu", "tfd", "2hd", "fdd", "m3u"};

const char* const AspectChoices[] = {"auto", "stretch"};
const char* const AspectLabels[] = {"Automatic", "Stretch"};
const char* const SpeedChoices[] = {"4", "8", "16", "24", "40", "64"};
const char* const SpeedLabels[] = {"10 MHz", "20 MHz", "40 MHz", "60 MHz", "100 MHz", "160 MHz"};
const char* const KeyChoices[] = {"arrows", "keypad"};
const char* const KeyLabels[] = {"Arrow keys", "Numpad"};
const char* const DriveChoices[] = {"1", "2"};
const char* const DriveLabels[] = {"Drive 1", "Drive 2"};
#define READER_CHOICES(list) list, static_cast<uint32_t>(std::size(list))
const reader_core_setting Settings[] = {
    {READER_CORE_SETTING_ASPECT, nullptr, READER_CORE_SETTING_CHOICE, "auto", 0, 0, 0, READER_CHOICES(AspectChoices)},
    {READER_CORE_SETTING_FRAME_LIMIT, nullptr, READER_CORE_SETTING_SWITCH, "1", 0, 0, 0, nullptr, 0},
    {READER_CORE_SETTING_VOLUME, nullptr, READER_CORE_SETTING_NUMBER, "100", 0, 100, 5, nullptr, 0},
    {"pc98.cpu", "CPU speed", READER_CORE_SETTING_CHOICE, "8", 0, 0, 0, READER_CHOICES(SpeedChoices)},
    {"pc98.dpad", "D-pad", READER_CORE_SETTING_CHOICE, "arrows", 0, 0, 0, READER_CHOICES(KeyChoices)},
    {"pc98.drive", "Disk swap drive", READER_CORE_SETTING_CHOICE, "2", 0, 0, 0, READER_CHOICES(DriveChoices)},
    {READER_CORE_SETTING_CRT, nullptr, READER_CORE_SETTING_TEXT, "", 0, READER_CORE_CRT_SCREENS, 0, nullptr, 0},
    {READER_CORE_SETTING_SPEED, nullptr, READER_CORE_SETTING_NUMBER, "100", 0, 1000, 10, nullptr, 0},
};
const char* const* const SettingLabels[] = {AspectLabels, nullptr, nullptr, SpeedLabels, KeyLabels, DriveLabels, nullptr, nullptr};
static_assert(std::size(SettingLabels) == std::size(Settings));
#undef READER_CHOICES

reader_core_info MakeInfo() {
    reader_core_info info{};
    info.struct_size = sizeof(info);
    info.api_version = READER_CORE_API_VERSION;
    info.key = "pc98";
    info.name = "Neko Project II kai";
    info.version = "rev.22 (1f9d90c)";
    info.system = "NEC PC-98";
    info.short_name = "PC-98";
    info.app_key = "pc98";
    info.app_name = "PC-98";
    info.media_prefix = "pc98_";
    info.game_id_pattern = "[A-Z0-9_]+";
    info.game_id_upper = 1;
    info.game_page = "";
    info.script_index_url = "https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts/pc98/index.json";
    info.button_yes = RETRO_DEVICE_ID_JOYPAD_A;
    info.button_up = RETRO_DEVICE_ID_JOYPAD_UP;
    info.button_down = RETRO_DEVICE_ID_JOYPAD_DOWN;
    info.button_left = RETRO_DEVICE_ID_JOYPAD_LEFT;
    info.button_right = RETRO_DEVICE_ID_JOYPAD_RIGHT;
    info.button_press_ms = 80;
    info.pick_step_ms = 220;
    info.screen_width = 640.0f;
    info.screen_height = 400.0f;
    // The reader reads the text on the screen, not the processor.
    info.cpu.family = "pc98";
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
    info.features = READER_CORE_HAS_POINTER | READER_CORE_HAS_DISCS;
    info.port_count = 1;
    info.pointer_screens = 0b1;
    return info;
}

// ---- Memory: the machine's first megabyte, and the text on the screen ----

constexpr uint64_t MainSize = 0xA0000;

size_t ReadMemory(uint64_t address, void* buffer, size_t size) {
    if (address < MainSize) {
        const size_t take = std::min<uint64_t>(size, MainSize - address);
        std::memcpy(buffer, mem + address, take);
        return take;
    }
    return ReaderTextBytes(address, buffer, size);
}

int32_t WriteMemory(uint64_t address, const void* buffer, size_t size) {
    if (address >= MainSize || size > MainSize - address) {
        return -1;
    }
    std::memcpy(mem + address, buffer, size);
    return 0;
}

uint32_t MemoryRegions(reader_core_region* regions, uint32_t capacity) {
    if (regions != nullptr && capacity > 1) {
        regions[0] = reader_core_region{};
        regions[0].size = MainSize;
        regions[0].flags = READER_CORE_REGION_READ | READER_CORE_REGION_WRITE;
        regions[1] = reader_core_region{};
        regions[1].base = READER_TEXT_BASE;
        regions[1].size = ReaderTextSize();
        regions[1].flags = READER_CORE_REGION_READ;
    }
    return 2;
}

// ---- A game's disk ----

int32_t Identify(const char* path, char* id, size_t id_size, char* title, size_t title_size) {
    if (path == nullptr || id == nullptr || id_size == 0) {
        return -1;
    }
    const std::string file = path;
    const Identify::Pc98::Game game = Identify::Pc98::GameOf(std::filesystem::path(std::u8string(file.begin(), file.end())));
    if (game.id.empty()) {
        return -1;
    }
    std::snprintf(id, id_size, "%s", game.id.c_str());
    if (title != nullptr && title_size > 0) {
        std::snprintf(title, title_size, "%s", game.title.c_str());
    }
    return 0;
}

int32_t DiskDrive() {
    return static_cast<int32_t>(ReaderDiskDrive());
}

/// The game asks for its disks by letter or by number: both are in the name.
std::string DiskLabel(unsigned index) {
    const std::string file = ReaderDiskFile(index);
    return Library::FloppyLabel(file.substr(file.find_last_of("/\\") + 1), static_cast<int>(index) + 1);
}

// ---- The game's life ----

/// The running game's ID and its folder of disks: set on the game's thread, asked for from the
/// program's.
std::mutex g_game_mutex;
std::string g_game_id, g_game_folder;

void SetGame(const std::string& id, const std::string& folder) {
    const std::lock_guard<std::mutex> lock{g_game_mutex};
    g_game_id = id;
    g_game_folder = folder;
}

/// A game saves on its own disks, so its copies of them are its save.
int32_t SaveLocations(const char* game_id, reader_core_location_fn each, void* context) {
    if (game_id == nullptr || each == nullptr) {
        return -1;
    }
    std::string folder;
    {
        const std::lock_guard<std::mutex> lock{g_game_mutex};
        if (g_game_folder.empty() || g_game_id != game_id) {
            return -1;
        }
        folder = g_game_folder;
    }
    const reader_core_save_location where{sizeof(reader_core_save_location), READER_CORE_SAVE_FOLDER, game_id, folder.c_str()};
    each(context, &where);
    return 1;
}

void Frame(int width, int height) {
    if (const reader_core_host* host = Host(); host != nullptr && host->frame != nullptr) {
        host->frame(host->user, static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    }
}

void GameLoaded() {
    ReaderFrame = &Frame;
    SetGame(ReaderGameId(), ReaderGameFolder());
    const reader_core_host* host = Host();
    if (host == nullptr) {
        return;
    }
    if (host->game_loading != nullptr) {
        host->game_loading(host->user);
    }
    // The machine as the game's module: the engine script that names PC98 reads every game that has no
    // script of its own. Told before the game, which is when the script is chosen.
    if (READER_LIBRETRO_HOST_HAS(module_loaded)) {
        host->module_loaded(host->user, "PC98", 0, 0, "");
    }
    if (host->game_loaded != nullptr) {
        host->game_loaded(host->user, ReaderGameId(), ReaderGameTitle());
    }
}

void GameUnloading() {
    ReaderFrame = nullptr;
    SetGame({}, {});
}

// ---- The program's settings, as NP2kai's options ----

void ApplySetting(const std::string& key, const std::string& value,
                  const std::function<void(const std::string&, const std::string&)>& set) {
    if (key == "pc98.cpu") {
        set("np2kai_clk_mult", value);
    } else if (key == "pc98.drive") {
        set("np2kai_drive", value == "1" ? "FDD1" : "FDD2");
    } else if (key == "pc98.dpad") {
        ReaderInputKeypad(value == "keypad" ? 1 : 0);
    }
}

const char* const FixedOptions[] = {
    "np2kai_model", "PC-9801VX", "np2kai_clk_base", "2.4576 MHz", "np2kai_ExMemory", "7",
    "np2kai_SNDboard", "PC9801-86", "np2kai_usefmgen", "fmgen", "np2kai_Seek_Snd", "OFF",
    "np2kai_skipline", "Full 255 lines", "np2kai_uselasthddmount", "OFF",
    nullptr, nullptr,
};
const char* const DefaultOptions[] = {"np2kai_clk_mult", "8", "np2kai_drive", "FDD2", nullptr, nullptr};

ReaderLibretro::Glue MakeGlue() {
    ReaderLibretro::Glue glue;
    glue.info = MakeInfo();
    glue.read_memory = &ReadMemory;
    glue.write_memory = &WriteMemory;
    glue.memory_regions = &MemoryRegions;
    glue.identify = &Identify;
    glue.apply_setting = &ApplySetting;
    glue.fixed_options = FixedOptions;
    glue.default_options = DefaultOptions;
    glue.game_loaded = &GameLoaded;
    glue.game_unloading = &GameUnloading;
    glue.save_locations = &SaveLocations;
    glue.disc_drive = &DiskDrive;
    glue.disc_label = &DiskLabel;
    glue.says_why_not_loaded = true;
    glue.one_frame_a_run = true;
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
