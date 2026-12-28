// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader_game.h"

#include "reader_files.h"
#include "reader_platform.h"

namespace ReaderGame {
namespace {

const ReaderPlayer* g_player = nullptr;

} // namespace

void Load(uint32_t& width, uint32_t& height) {
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_SetHintWithPriority(SDL_HINT_VIDEODRIVER, "dummy", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_AUDIODRIVER, "dummy", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "software", SDL_HINT_OVERRIDE);
    // The frames are the core's, so a renderer that waits for a display would only lose time.
    SDL_SetHintWithPriority(SDL_HINT_RENDER_VSYNC, "0", SDL_HINT_OVERRIDE);
    // The scripts that only Ponscripter knows (shared/identify/nscripter.h).
    bool ponscripter = false;
    for (const char* script : {"@g/0.u", "@g/00.u", "@g/0.utf", "@g/00.utf", "@g/pscript.dat"}) {
        ponscripter |= !ReaderFindFile(script).empty();
    }
    g_player = ponscripter ? &PonscripterPlayer() : &NScripterPlayer();
    g_player->load(width, height);
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
}

SDL_Window* Window() {
    return g_player->window();
}

void Run() {
    g_player->run();
}

void SaveAll() {
    g_player->save_all();
}

void Unload() {
    if (g_player != nullptr) {
        g_player->unload();
    }
    g_player = nullptr;
}

void Look() {
    g_player->look();
}

uint32_t BreakEvent() {
    return g_player->break_event;
}

void Log(const std::string& message) {
    ReaderLog(message);
}

} // namespace ReaderGame
