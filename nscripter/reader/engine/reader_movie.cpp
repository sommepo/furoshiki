// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The engines' films (their mpegplay, movie and avi commands). OnscripterYuri hands them to a player of
// the system, by running it on Windows, and Ponscripter to SMPEG; the core plays MPEG-1 itself, with
// pl_mpeg, and leaves other kinds out, as if they were skipped.

#include "reader_film.h"

#include <deque>
#include <mutex>

#define PLM_AUDIO_SEPARATE_CHANNELS
#define PL_MPEG_IMPLEMENTATION
#undef fopen
#include <pl_mpeg.h>
#define fopen ReaderFopen

#include "reader_engine.h"

namespace {

struct Sound {
    std::mutex mutex;
    std::deque<float> samples; ///< left, right, left...
    float volume = 1.0f;
    double step = 1.0, at = 0.0; ///< the film's samples for each of the mixer's
};

void TakeSound(void* user, Uint8* stream, int size) {
    Sound& sound = *static_cast<Sound*>(user);
    const std::lock_guard<std::mutex> lock{sound.mutex};
    auto* out = reinterpret_cast<Sint16*>(stream);
    for (int i = 0; i < size / 4; ++i) {
        const auto place = static_cast<size_t>(sound.at);
        if ((place + 2) * 2 > sound.samples.size()) {
            out[i * 2] = out[i * 2 + 1] = 0;
            continue;
        }
        const auto part = static_cast<float>(sound.at - static_cast<double>(place));
        for (size_t side = 0; side < 2; ++side) {
            const float value = sound.samples[place * 2 + side] * (1.0f - part) + sound.samples[place * 2 + 2 + side] * part;
            out[i * 2 + side] = static_cast<Sint16>(std::clamp(value * sound.volume, -1.0f, 1.0f) * 32767.0f);
        }
        sound.at += sound.step;
    }
    const auto used = std::min(static_cast<size_t>(sound.at), sound.samples.size() / 2);
    sound.samples.erase(sound.samples.begin(), sound.samples.begin() + static_cast<std::ptrdiff_t>(used * 2));
    sound.at -= static_cast<double>(used);
}

struct Film {
    std::vector<Uint8> file;
    std::vector<Uint8> rgb;
    Sound sound;
    plm_t* player = nullptr;
    bool heard = false;

    ~Film() {
        if (heard) {
            Mix_HookMusic(nullptr, nullptr);
        }
        if (player != nullptr) {
            plm_destroy(player);
        }
    }
};

} // namespace

bool ReaderPlayFilm(SDL_Renderer* renderer, ReaderFilm given, const std::function<void(const SDL_Event&)>& seen) {
    Film film;
    film.file = std::move(given.file);
    film.player = plm_create_with_memory(film.file.data(), film.file.size(), 0);
    if (film.player == nullptr || !plm_probe(film.player, 5000 * 1024) || plm_get_num_video_streams(film.player) == 0 ||
        plm_get_width(film.player) <= 0 || plm_get_framerate(film.player) <= 0) {
        return false;
    }
    const int width = plm_get_width(film.player), height = plm_get_height(film.player);
    film.rgb.resize(static_cast<size_t>(width) * height * 4, 0xFF);
    plm_set_loop(film.player, given.loops);
    plm_set_audio_enabled(film.player, given.sound && plm_get_num_audio_streams(film.player) > 0);
    if (plm_get_audio_enabled(film.player)) {
        film.sound.step = static_cast<double>(plm_get_samplerate(film.player)) / ReaderSampleRate;
        film.sound.volume = given.volume;
        plm_set_audio_lead_time(film.player, 0.1);
        plm_set_audio_decode_callback(film.player, [](plm_t*, plm_samples_t* samples, void* user) {
            Sound& sound = static_cast<Film*>(user)->sound;
            const std::lock_guard<std::mutex> lock{sound.mutex};
            for (unsigned i = 0; i < samples->count; ++i) {
                sound.samples.push_back(samples->left[i]);
                sound.samples.push_back(samples->right[i]);
            }
        }, &film);
        Mix_HookMusic(TakeSound, &film.sound);
        film.heard = true;
    }
    plm_set_video_decode_callback(film.player, [](plm_t*, plm_frame_t* frame, void* user) {
        plm_frame_to_bgra(frame, static_cast<Film*>(user)->rgb.data(), static_cast<int>(frame->width) * 4);
    }, &film);

    SDL_Texture* picture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width, height);
    struct Free {
        SDL_Texture* texture;
        ~Free() { SDL_DestroyTexture(texture); }
    } free{picture};
    // The film fills the window, as the player of the original engine does.
    Uint32 before = SDL_GetTicks();
    bool done = false;
    while (!done && !plm_has_ended(film.player)) {
        const Uint32 now = SDL_GetTicks();
        plm_decode(film.player, (now - before) / 1000.0);
        before = now;
        SDL_UpdateTexture(picture, nullptr, film.rgb.data(), width * 4);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, picture, nullptr, nullptr);
        SDL_RenderPresent(renderer);
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            const bool click = event.type == SDL_MOUSEBUTTONUP;
            const bool key = event.type == SDL_KEYUP && (event.key.keysym.sym == SDLK_RETURN || event.key.keysym.sym == SDLK_ESCAPE);
            done |= given.click_ends && (click || key);
            seen(event);
        }
        SDL_Delay(16);
    }
    return true;
}
