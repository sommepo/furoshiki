// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Included before every source file of the engine (tools/reader/build-core.sh). The engine is a
// program with a loop of its own: it asks SDL for the time, waits for events, sleeps, and ends
// with exit(). Here it runs on a thread that takes turns with retro_run, so those calls go to
// reader_platform.cpp: time passes 1/60 s a frame, a wait lets the frame end, and exit() ends the
// engine's thread and not the program.

#pragma once

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <new>
#include <string>
#include <utility>
#include <vector>
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_mixer.h>
#include <SDL2/SDL_ttf.h>
#include <math.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dirent.h>
#include <strings.h>
#include <unistd.h>
#endif

Uint32 ReaderGetTicks();
void ReaderDelay(Uint32 ms);
int ReaderWaitEvent(SDL_Event* event);
int ReaderPollEvent(SDL_Event* event);
SDL_TimerID ReaderAddTimer(Uint32 interval, SDL_TimerCallback callback, void* param);
SDL_bool ReaderRemoveTimer(SDL_TimerID id);
Uint32 ReaderGetMouseState(int* x, int* y);
void ReaderWarpMouse(int x, int y);
void ReaderPresent(SDL_Renderer* renderer);
/// Lets the frame end when the engine has been at work for a while without waiting for anything.
void ReaderBreathe();
[[noreturn]] void ReaderExit(int code);
// The engine's files (reader_files.h).
FILE* ReaderFopen(const char* path, const char* mode);
SDL_RWops* ReaderRWFromFile(const char* path, const char* mode);
int ReaderStat(const char* path, struct stat* out);
int ReaderMkdir(const char* path, int mode);
int ReaderPrint(FILE* file, const char* format, va_list arguments);
/// Music from one of the engine's files. SDL_mixer's own call looks for a missing file through Java
/// on Android.
inline Mix_Music* ReaderLoadMusic(const char* path) {
  SDL_RWops* file = ReaderRWFromFile(path, "rb");
  return file ? Mix_LoadMUS_RW(file, 1) : nullptr;
}

#ifndef READER_PLATFORM_NO_REDIRECT
#define SDL_GetTicks ReaderGetTicks
#define SDL_Delay ReaderDelay
#define SDL_WaitEvent ReaderWaitEvent
#define SDL_PollEvent ReaderPollEvent
#define SDL_AddTimer ReaderAddTimer
#define SDL_RemoveTimer ReaderRemoveTimer
#define SDL_GetMouseState ReaderGetMouseState
#define SDL_WarpMouseInWindow(window, x, y) ReaderWarpMouse(x, y)
#define SDL_GetWindowFlags(window) (SDL_WINDOW_SHOWN | SDL_WINDOW_MOUSE_FOCUS)
#define SDL_SetWindowFullscreen(window, flags) ((void)(window), 0)
#define SDL_RenderPresent ReaderPresent
#define SDL_Quit() ((void)0)
#define exit(code) ReaderExit(code)
#define fopen ReaderFopen
#define SDL_RWFromFile ReaderRWFromFile
#define Mix_LoadMUS ReaderLoadMusic
#define stat(path, out) ReaderStat(path, out)
#define mkdir(path, mode) ReaderMkdir(path, mode)
#define vfprintf ReaderPrint
#endif
