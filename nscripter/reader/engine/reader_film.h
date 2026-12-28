// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <vector>

#include "reader_platform.h"

struct ReaderFilm {
    std::vector<Uint8> file;
    float volume = 1.0f;
    bool sound = true; ///< the film's own; the music goes on when it is off
    bool loops = false;
    bool click_ends = false;
};

/// Plays an MPEG-1 film over the whole window. `seen` is given each event that comes meanwhile.
/// False when it is another kind of file.
bool ReaderPlayFilm(SDL_Renderer* renderer, ReaderFilm film, const std::function<void(const SDL_Event&)>& seen);
