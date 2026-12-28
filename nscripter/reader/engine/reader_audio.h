// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Included before every source file of SDL2_mixer (tools/reader/build-deps.sh). The mixer's sound
// device is the core's: retro_run asks the mixer for the samples of each frame, so the sound keeps
// the frames' pace and stops with them.

#pragma once
#include <SDL.h>

#ifdef __cplusplus
extern "C" {
#endif
SDL_AudioDeviceID ReaderOpenAudioDevice(const char* device, int is_capture, const SDL_AudioSpec* desired,
                                        SDL_AudioSpec* obtained, int allowed_changes);
void ReaderCloseAudioDevice(SDL_AudioDeviceID device);
void ReaderPauseAudioDevice(SDL_AudioDeviceID device, int pause);
void ReaderLockAudioDevice(SDL_AudioDeviceID device);
void ReaderUnlockAudioDevice(SDL_AudioDeviceID device);
#ifdef __cplusplus
}
#endif

#ifndef READER_AUDIO_NO_REDIRECT
#define SDL_OpenAudioDevice ReaderOpenAudioDevice
#define SDL_CloseAudioDevice ReaderCloseAudioDevice
#define SDL_PauseAudioDevice ReaderPauseAudioDevice
#define SDL_LockAudioDevice ReaderLockAudioDevice
#define SDL_UnlockAudioDevice ReaderUnlockAudioDevice
#endif
