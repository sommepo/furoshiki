// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The part of libvorbisfile that Ponscripter uses, over the stb_vorbis that is in SDL2_mixer
// (pons_sound.cpp).

#pragma once

#include <cstddef>
#include <cstdint>

using ogg_int64_t = int64_t;

struct ov_callbacks {
    size_t (*read_func)(void* out, size_t size, size_t count, void* source);
    int (*seek_func)(void* source, ogg_int64_t offset, int from);
    int (*close_func)(void* source);
    long (*tell_func)(void* source);
};
struct vorbis_info {
    int channels = 0;
    long rate = 0;
};
struct vorbis_comment {
    char** user_comments = nullptr;
    int* comment_lengths = nullptr;
    int comments = 0;
};
struct OggVorbis_File {
    struct State* state = nullptr;
};

int ov_open_callbacks(void* source, OggVorbis_File* file, const char* initial, long size, ov_callbacks callbacks);
vorbis_info* ov_info(OggVorbis_File* file, int link);
vorbis_comment* ov_comment(OggVorbis_File* file, int link);
ogg_int64_t ov_pcm_total(OggVorbis_File* file, int link);
ogg_int64_t ov_pcm_tell(OggVorbis_File* file);
int ov_pcm_seek(OggVorbis_File* file, ogg_int64_t place);
long ov_read(OggVorbis_File* file, char* out, int size, int big_endian, int word, int is_signed, int* link);
int ov_clear(OggVorbis_File* file);
