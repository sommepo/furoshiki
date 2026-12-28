// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Ponscripter's music (MadWrapper.h, vorbis/vorbisfile.h) with the decoders of SDL2_mixer.

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "MadWrapper.h"
#include "vorbis/vorbisfile.h"

#include "reader_engine.h"

// As SDL2_mixer builds them, whose copies are linked.
#define MINIMP3_NO_STDIO
#include "codecs/minimp3_ex.h"
#define STB_VORBIS_SDL 1
#define STB_VORBIS_NO_STDIO 1
#define STB_VORBIS_NO_PUSHDATA_API 1
#define STB_VORBIS_HEADER_ONLY
#include "codecs/stb_vorbis.h"

// ---- MP3 ----

struct SMPEG {
    std::vector<Uint8> file;
    mp3dec_ex_t decoder{};
    SDL_AudioStream* stream = nullptr; ///< to the mixer's rate and channels
    bool open = false, playing = false;
    int volume = 100;
};

SMPEG* SMPEG_new_rwops(SDL_RWops* source, void*, int, int) {
    auto* music = new SMPEG;
    if (source != nullptr) {
        const Sint64 size = SDL_RWsize(source);
        if (size > 0) {
            music->file.resize(static_cast<size_t>(size));
            SDL_RWread(source, music->file.data(), 1, music->file.size());
        }
        SDL_RWclose(source);
    }
    // What is no MP3 at all is tried as other kinds of file after this one.
    if (music->file.size() > 4 && std::memcmp(music->file.data(), "RIFF", 4) != 0 &&
        std::memcmp(music->file.data(), "MThd", 4) != 0 &&
        mp3dec_ex_open_buf(&music->decoder, music->file.data(), music->file.size(), MP3D_SEEK_TO_SAMPLE) == 0) {
        music->open = music->decoder.samples > 0 && music->decoder.info.hz > 0 && music->decoder.info.channels > 0;
        if (music->open) {
            music->stream = SDL_NewAudioStream(AUDIO_S16SYS, static_cast<Uint8>(music->decoder.info.channels),
                                               music->decoder.info.hz, AUDIO_S16SYS, 2, static_cast<int>(ReaderSampleRate));
            music->open = music->stream != nullptr;
        } else {
            mp3dec_ex_close(&music->decoder);
        }
    }
    return music;
}

const char* SMPEG_error(SMPEG* music) {
    if (music->open) {
        return nullptr;
    }
    // The engine forgets a file it cannot play, so it goes here.
    delete music;
    return "not an MP3 file";
}

void SMPEG_play(SMPEG* music) {
    music->playing = true;
}

void SMPEG_stop(SMPEG* music) {
    music->playing = false;
}

void SMPEG_delete(SMPEG* music) {
    if (music->open) {
        mp3dec_ex_close(&music->decoder);
        SDL_FreeAudioStream(music->stream);
    }
    delete music;
}

void SMPEG_setvolume(SMPEG* music, int volume) {
    music->volume = std::clamp(volume, 0, 100);
}

int SMPEG_playAudio(SMPEG* music, Uint8* stream, int size) {
    if (!music->playing) {
        return size;
    }
    while (SDL_AudioStreamAvailable(music->stream) < size) {
        mp3d_sample_t samples[4096];
        const size_t count = mp3dec_ex_read(&music->decoder, samples, SDL_arraysize(samples));
        if (count == 0) {
            SDL_AudioStreamFlush(music->stream);
            break;
        }
        SDL_AudioStreamPut(music->stream, samples, static_cast<int>(count * sizeof samples[0]));
    }
    const int got = std::max(0, SDL_AudioStreamGet(music->stream, stream, size));
    auto* out = reinterpret_cast<Sint16*>(stream);
    for (int i = 0; i < got / 2; ++i) {
        out[i] = static_cast<Sint16>(out[i] * music->volume / 100);
    }
    return got;
}

// ---- Vorbis ----

struct State {
    std::vector<unsigned char> file;
    stb_vorbis* decoder = nullptr;
    vorbis_info info;
    vorbis_comment comment;
    std::vector<int> lengths;
    ogg_int64_t place = 0; ///< samples handed out, a sample being one for each channel
};

int ov_open_callbacks(void* source, OggVorbis_File* file, const char*, long, ov_callbacks callbacks) {
    file->state = nullptr;
    unsigned char mark[4];
    if (callbacks.read_func(mark, 1, sizeof mark, source) != sizeof mark || std::memcmp(mark, "OggS", 4) != 0) {
        return -1;
    }
    auto* state = new State;
    callbacks.seek_func(source, 0, SEEK_END);
    state->file.resize(static_cast<size_t>(callbacks.tell_func(source)));
    callbacks.seek_func(source, 0, SEEK_SET);
    callbacks.read_func(state->file.data(), 1, state->file.size(), source);
    int error = 0;
    // SDL2_mixer's copy of the decoder reads from an SDL_RWops only.
    state->decoder = stb_vorbis_open_rwops(SDL_RWFromConstMem(state->file.data(), static_cast<int>(state->file.size())), 1, &error, nullptr);
    if (state->decoder == nullptr) {
        delete state;
        return -1;
    }
    const stb_vorbis_info info = stb_vorbis_get_info(state->decoder);
    state->info.channels = info.channels;
    state->info.rate = static_cast<long>(info.sample_rate);
    const stb_vorbis_comment comment = stb_vorbis_get_comment(state->decoder);
    for (int i = 0; i < comment.comment_list_length; ++i) {
        state->lengths.push_back(static_cast<int>(std::strlen(comment.comment_list[i])));
    }
    state->comment.user_comments = comment.comment_list;
    state->comment.comment_lengths = state->lengths.data();
    state->comment.comments = comment.comment_list_length;
    file->state = state;
    return 0;
}

vorbis_info* ov_info(OggVorbis_File* file, int) {
    return &file->state->info;
}

vorbis_comment* ov_comment(OggVorbis_File* file, int) {
    return &file->state->comment;
}

ogg_int64_t ov_pcm_total(OggVorbis_File* file, int) {
    return stb_vorbis_stream_length_in_samples(file->state->decoder);
}

ogg_int64_t ov_pcm_tell(OggVorbis_File* file) {
    return file->state->place;
}

int ov_pcm_seek(OggVorbis_File* file, ogg_int64_t place) {
    if (stb_vorbis_seek(file->state->decoder, static_cast<unsigned>(place)) == 0) {
        return -1;
    }
    file->state->place = place;
    return 0;
}

long ov_read(OggVorbis_File* file, char* out, int size, int, int, int, int* link) {
    State& state = *file->state;
    const int channels = state.info.channels;
    const int count = stb_vorbis_get_samples_short_interleaved(state.decoder, channels, reinterpret_cast<short*>(out), size / 2);
    state.place += count;
    if (link != nullptr) {
        *link = 0;
    }
    return static_cast<long>(count) * channels * 2;
}

int ov_clear(OggVorbis_File* file) {
    if (file->state != nullptr) {
        stb_vorbis_close(file->state->decoder);
        delete file->state;
        file->state = nullptr;
    }
    return 0;
}
