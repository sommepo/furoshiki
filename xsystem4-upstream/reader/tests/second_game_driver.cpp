// Starts an engine in the core's library and in two copies of it, as the front does for a second
// and a third game (reader/libretro/xsystem4_front.cpp). No window and no game: an engine that is
// given none ends by itself. Built and run by test_second_game.py.
//   second_game_driver CORE FOLDER

#include <dlfcn.h>

#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <string>

#include "xsystem4_engine.h"

namespace {

std::string g_saves;
int g_failed = 0;

void Check(bool right, const char* what, int library) {
    if (!right) {
        ++g_failed;
        std::printf("FAILED: %s (library %d)\n", what, library);
    }
}

void Log(retro_log_level, const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    std::vprintf(format, arguments);
    va_end(arguments);
}

bool Environment(unsigned command, void* data) {
    switch (command) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        static_cast<retro_log_callback*>(data)->log = &Log;
        return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *static_cast<const char**>(data) = g_saves.c_str();
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
    case RETRO_ENVIRONMENT_SET_HW_RENDER:
        return true;
    default:
        return false;
    }
}

} // namespace

int main(int count, char** words) {
    if (count != 3) {
        return 2;
    }
    const std::filesystem::path core = words[1], folder = words[2];
    g_saves = folder.string();
    xsystem4_front front{};
    front.environment = &Environment;
    front.video_refresh = [](const void*, unsigned, unsigned, size_t) {};
    front.audio_batch = [](const int16_t*, size_t frames) { return frames; };
    front.input_poll = [] {};
    front.input_state = [](unsigned, unsigned, unsigned, unsigned) -> int16_t { return 0; };
    front.frame = [](unsigned, unsigned) {};
    front.frames_due = [] { return 1u; };
    front.data_dir = words[2];
    const std::string game = (folder / "Game.ain").string();
    front.game = game.c_str();

    const xsystem4_engine* engines[3]{};
    for (int i = 0; i < 3; ++i) {
        std::filesystem::path file = core;
        if (i > 0) {
            file = folder / ("engine-" + std::to_string(i) + ".so");
            std::filesystem::copy_file(core, file, std::filesystem::copy_options::overwrite_existing);
        }
        void* library = dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (library == nullptr) {
            std::printf("FAILED: %s\n", dlerror());
            return 1;
        }
        if (i > 0) {
            std::filesystem::remove(file);
        }
        const auto get = reinterpret_cast<decltype(&xsystem4_engine_get)>(dlsym(library, "xsystem4_engine_get"));
        Check(get != nullptr, "the library gives its engine", i);
        if (get == nullptr) {
            return 1;
        }
        engines[i] = get();
        Check(i == 0 || engines[i] != engines[i - 1], "each copy has an engine of its own", i);
        Check(engines[i]->load(&front), "the engine starts", i);
        engines[i]->run();
        engines[i]->unload();
        Check(!engines[i]->load(&front), "an engine does not start twice", i);
    }
    std::printf("%s\n", g_failed == 0 ? "a second and a third game start" : "failed");
    std::fflush(stdout);
    std::_Exit(g_failed == 0 ? 0 : 1);
}
