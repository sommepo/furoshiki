// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// N88-BASIC calls the sound board's ROM when memory switch 4 says that there is one. With a real
// BIOS the switch has to say what is there, or BASIC stops. The BIOS and the ROM here are made up.
//   np2kai_sound_switch_test FOLDER     (a folder to work in)

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "libretro.h"

extern "C" {
#include <compiler.h>
#include <cpucore.h>
#include <pccore.h>
}

namespace fs = std::filesystem;

namespace {
std::string g_system, g_saves;

bool Environment(unsigned command, void* data) {
    switch (command) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *static_cast<const char**>(data) = g_system.c_str();
        return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *static_cast<const char**>(data) = g_saves.c_str();
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* const asked = static_cast<retro_variable*>(data);
        asked->value = std::string(asked->key) == "np2kai_SNDboard" ? "PC9801-86" : nullptr;
        return asked->value != nullptr;
    }
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return true;
    default:
        return false;
    }
}

void Make(const fs::path& file, std::size_t size) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << std::string(size, '\x90');
}

/// Starts the machine and says whether the switch has the sound ROM: 1, 0, or -1 when it did not start.
int Switch(const std::string& disk) {
    retro_game_info game{};
    game.path = disk.c_str();
    if (!retro_load_game(&game)) {
        return -1;
    }
    retro_run();
    const int on = (mem[0xa3fee] & 0x08) != 0;
    retro_unload_game();
    return on;
}
} // namespace

int main(int count, char** arguments) {
    if (count != 2) {
        return 2;
    }
    const fs::path root = fs::path(arguments[1]) / "sound switch";
    fs::remove_all(root);
    g_system = (root / "system").string();
    g_saves = (root / "saves").string();
    const std::string disk = (root / "games/Made up.hdm").string();
    Make(disk, 1261568);
    retro_set_environment(Environment);
    retro_set_video_refresh([](const void*, unsigned, unsigned, size_t) {});
    retro_set_audio_sample([](int16_t, int16_t) {});
    retro_set_audio_sample_batch([](const int16_t*, size_t frames) { return frames; });
    retro_set_input_poll([] {});
    retro_set_input_state([](unsigned, unsigned, unsigned, unsigned) { return int16_t{0}; });
    retro_init();
    int failed = 0;
    const auto is = [&](int got, int wanted, const char* what) {
        if (got != wanted) {
            std::fprintf(stderr, "FAILED: %s (%d, not %d)\n", what, got, wanted);
            ++failed;
        }
    };
    is(Switch(disk), 1, "without a BIOS the switch stays as NP2kai has it");
    Make(root / "games/bios.rom", 0x18000);
    is(Switch(disk), 0, "a BIOS and no sound ROM");
    Make(root / "system/np2kai/sound86.rom", 0x4000);
    is(Switch(disk), 1, "a BIOS and a sound ROM");
    fs::remove_all(root);
    if (failed == 0) {
        std::puts("the sound ROM's switch says what is there");
    }
    return failed != 0;
}
