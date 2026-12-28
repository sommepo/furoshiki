// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Ponscripter plays MP3 music through SMPEG, or through a wrapper of this name in its MP3_MAD
// build. This one decodes with the minimp3 that is in SDL2_mixer (pons_sound.cpp).

#pragma once

#include <SDL2/SDL.h>

struct SMPEG;
struct SMPEG_Frame;

SMPEG* SMPEG_new_rwops(SDL_RWops* source, void* info, int closes, int sound);
const char* SMPEG_error(SMPEG* music);
void SMPEG_play(SMPEG* music);
void SMPEG_stop(SMPEG* music);
void SMPEG_delete(SMPEG* music);
void SMPEG_setvolume(SMPEG* music, int volume);
/// The next `size` bytes for the mixer; 0 when the music has ended.
int SMPEG_playAudio(SMPEG* music, Uint8* stream, int size);
