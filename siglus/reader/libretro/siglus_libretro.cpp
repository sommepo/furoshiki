// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The Siglus engine (siglus.h) as a libretro core: one retro_run is one picture and the
// sound of the time since the last one: a sixtieth of a second, or several when the game is late.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "libretro.h"
#include "siglus.h"
#include "siglus_core.h"

namespace {

constexpr double FrameRate = 60.0;
constexpr unsigned SampleRate = 48000;
constexpr size_t FrameSamples = SampleRate / 60;
constexpr unsigned MaxTicks = 6;

retro_environment_t g_environment{};
retro_video_refresh_t g_video{};
retro_audio_sample_batch_t g_audio{};
retro_input_poll_t g_poll{};
retro_input_state_t g_input{};

SiglusPlayer* g_player{};
uint32_t g_width{};
uint32_t g_height{};
unsigned g_shoulders[2]{};
std::vector<uint32_t> g_pixels;
std::string g_program;

struct Key {
    unsigned joypad;
    uint32_t button;
};
/// A turns the page and B is the right mouse button, the game's menu or back; the shoulders turn the
/// wheel; R2 skips and Y hides the text window.
constexpr Key Keys[] = {
    {RETRO_DEVICE_ID_JOYPAD_A, SIGLUS_ENTER},       {RETRO_DEVICE_ID_JOYPAD_START, SIGLUS_ENTER},
    {RETRO_DEVICE_ID_JOYPAD_B, SIGLUS_RIGHT_BUTTON}, {RETRO_DEVICE_ID_JOYPAD_R2, SIGLUS_SKIP},
    {RETRO_DEVICE_ID_JOYPAD_UP, SIGLUS_UP},         {RETRO_DEVICE_ID_JOYPAD_DOWN, SIGLUS_DOWN},
    {RETRO_DEVICE_ID_JOYPAD_LEFT, SIGLUS_LEFT},     {RETRO_DEVICE_ID_JOYPAD_RIGHT, SIGLUS_RIGHT},
    {RETRO_DEVICE_ID_JOYPAD_Y, SIGLUS_SPACE},
};

SiglusInput ReadInput() {
    SiglusInput input{};
    g_poll();
    for (const Key& key : Keys) {
        if (g_input(0, RETRO_DEVICE_JOYPAD, 0, key.joypad) != 0) {
            input.buttons |= key.button;
        }
    }
    // A shoulder held down turns the wheel again and again, not at every picture.
    for (const auto& [joypad, notch] : {std::pair{RETRO_DEVICE_ID_JOYPAD_L, 1}, std::pair{RETRO_DEVICE_ID_JOYPAD_R, -1}}) {
        unsigned& held = g_shoulders[notch > 0 ? 0 : 1];
        held = g_input(0, RETRO_DEVICE_JOYPAD, 0, joypad) != 0 ? held + 1 : 0;
        if (held == 1 || (held > 24 && held % 6 == 0)) {
            input.wheel += notch;
        }
    }
    const int x = g_input(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X);
    const int y = g_input(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y);
    // (0, 0), the picture's centre, is also what a pointer that was never moved says.
    if (x != 0 || y != 0) {
        const auto place = [](int value, uint32_t size) {
            const int64_t at = (static_cast<int64_t>(value) + 0x7FFF) * size / 0xFFFF;
            return static_cast<int32_t>(std::clamp<int64_t>(at, 0, static_cast<int64_t>(size) - 1));
        };
        input.has_pointer = 1;
        input.x = place(x, g_width);
        input.y = place(y, g_height);
    }
    if (g_input(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_LEFT) != 0) {
        input.buttons |= SIGLUS_LEFT_BUTTON;
    }
    if (g_input(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_RIGHT) != 0) {
        input.buttons |= SIGLUS_RIGHT_BUTTON;
    }
    if (g_input(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_WHEELUP) != 0) {
        ++input.wheel;
    }
    if (g_input(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_WHEELDOWN) != 0) {
        --input.wheel;
    }
    return input;
}

void Close() {
    if (g_player != nullptr) {
        siglus_close(g_player);
        g_player = nullptr;
    }
    g_program.clear();
}

} // namespace

const std::string& SiglusProgram() {
    return g_program;
}

std::string SiglusError() {
    char text[1024] = {};
    siglus_error(text, sizeof text);
    return text;
}

RETRO_API unsigned retro_api_version(void) {
    return RETRO_API_VERSION;
}

RETRO_API void retro_set_environment(retro_environment_t callback) {
    g_environment = callback;
}
RETRO_API void retro_set_video_refresh(retro_video_refresh_t callback) {
    g_video = callback;
}
RETRO_API void retro_set_audio_sample(retro_audio_sample_t) {}
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t callback) {
    g_audio = callback;
}
RETRO_API void retro_set_input_poll(retro_input_poll_t callback) {
    g_poll = callback;
}
RETRO_API void retro_set_input_state(retro_input_state_t callback) {
    g_input = callback;
}

RETRO_API void retro_init(void) {}
RETRO_API void retro_deinit(void) {
    Close();
}

RETRO_API void retro_get_system_info(retro_system_info* info) {
    std::memset(info, 0, sizeof *info);
    info->library_name = "Siglus";
    info->library_version = "Furoshiki";
    info->valid_extensions = "exe";
    info->need_fullpath = true;
}

RETRO_API void retro_get_system_av_info(retro_system_av_info* info) {
    std::memset(info, 0, sizeof *info);
    info->geometry.base_width = info->geometry.max_width = g_width;
    info->geometry.base_height = info->geometry.max_height = g_height;
    info->geometry.aspect_ratio = g_height != 0 ? static_cast<float>(g_width) / static_cast<float>(g_height) : 0.0f;
    info->timing.fps = FrameRate;
    info->timing.sample_rate = SampleRate;
}

RETRO_API bool retro_load_game(const retro_game_info* game) {
    Close();
    if (game == nullptr || game->path == nullptr) {
        return false;
    }
    retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    if (!g_environment(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
        return false;
    }
    g_program = game->path;
    const std::string folder = SiglusGameFolder(g_program);
    const std::string saves = SiglusSaveFolder(g_program);
    if (folder.empty() || saves.empty()) {
        SiglusLogError("no folder for the game or its saves");
        return false;
    }
    SiglusStarting();
    g_player = siglus_open(folder.c_str(), saves.c_str());
    if (g_player == nullptr) {
        SiglusLogError(SiglusError());
        return false;
    }
    siglus_size(g_player, &g_width, &g_height);
    g_pixels.assign(static_cast<size_t>(g_width) * g_height, 0);
    return true;
}

RETRO_API bool retro_load_game_special(unsigned, const retro_game_info*, size_t) {
    return false;
}

RETRO_API void retro_unload_game(void) {
    Close();
}

RETRO_API void retro_run(void) {
    if (g_player == nullptr) {
        return;
    }
    const SiglusInput input = ReadInput();
    const unsigned ticks = std::clamp(SiglusTicks(), 1u, MaxTicks);
    const int going = siglus_run(g_player, &input, ticks);
    if (going < 0) {
        SiglusLogError(SiglusError());
    }
    siglus_picture(g_player, g_pixels.data(), g_width, g_height);
    int16_t samples[FrameSamples * MaxTicks * 2];
    siglus_sound(g_player, samples, FrameSamples * ticks);
    SiglusFrame(g_width, g_height);
    g_audio(samples, FrameSamples * ticks);
    g_video(g_pixels.data(), g_width, g_height, static_cast<size_t>(g_width) * 4);
    if (going < 0) {
        g_environment(RETRO_ENVIRONMENT_SHUTDOWN, nullptr);
    } else if (going == 0) {
        // The player chose the game's own "quit". The program closes a game itself and has no
        // way for a game to ask it to, so the game starts again at its title.
        retro_reset();
    }
}

RETRO_API void retro_reset(void) {
    const std::string program = g_program;
    retro_game_info game{};
    game.path = program.c_str();
    retro_load_game(&game);
}

RETRO_API void retro_set_controller_port_device(unsigned, unsigned) {}
RETRO_API size_t retro_serialize_size(void) {
    return 0;
}
RETRO_API bool retro_serialize(void*, size_t) {
    return false;
}
RETRO_API bool retro_unserialize(const void*, size_t) {
    return false;
}
RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned, bool, const char*) {}
RETRO_API unsigned retro_get_region(void) {
    return RETRO_REGION_NTSC;
}
RETRO_API void* retro_get_memory_data(unsigned) {
    return nullptr;
}
RETRO_API size_t retro_get_memory_size(unsigned) {
    return 0;
}
