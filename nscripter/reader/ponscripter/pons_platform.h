// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Included before every source file of Ponscripter (tools/reader/build-core.sh), after which the
// two engines can be in one library: Ponscripter comes from the same old program as OnscripterYuri
// and has classes of the same names, so its own are renamed here. What it asks of the system goes
// to the same places as the other engine's calls (reader_platform.h).

#pragma once

#include <climits>
#include <deque>
#include <exception>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <stack>
#include <stdexcept>
#include <strstream>
#include <ctype.h>
#include <errno.h>

#ifdef _WIN32
// The header defines WIN32, which the engine takes for its own Windows program.
#include <windows.h>
#undef WIN32
#undef rad1
#undef rad2
#endif
#include "reader_platform.h"

#define AnimationInfo PonsAnimationInfo
#define BaseReader PonsBaseReader
#define DirectReader PonsDirectReader
#define DirtyRect PonsDirtyRect
#define NsaReader PonsNsaReader
#define SarReader PonsSarReader
#define ScriptHandler PonsScriptHandler
#define ScriptParser PonsScriptParser
#define mp3callback ponsMp3Callback
#define oggcallback ponsOggCallback
#define waveCallback ponsWaveCallback
#define midiCallback ponsMidiCallback
#define musicCallback ponsMusicCallback
#define mp3fadeoutCallback ponsMp3FadeoutCallback
#define decodeOggVorbis ponsDecodeOggVorbis
#define ext_music_play_once_flag pons_ext_music_play_once_flag
#define timer_mp3fadeout_id pons_timer_mp3fadeout_id
#define SDL_Quit_Wrapper ponsQuitWrapper
#define transKey ponsTransKey
#define transJoystickButton ponsTransJoystickButton
#define transJoystickAxis ponsTransJoystickAxis
#define transControllerButton ponsTransControllerButton
#define resizeImage ponsResizeImage
#define header pons_wave_header
#define breakup_window pons_breakup_window
#define breakup_mode pons_breakup_mode
#define last_frame pons_last_frame
#define tot_frames pons_tot_frames
#define n_cells pons_n_cells

/// The engine's messages: errors go to the front's log, the rest nowhere.
int PonsPrint(const char* format, ...);
int PonsPrintTo(FILE* file, const char* format, ...);
/// Puts `from` in the place of `to`, both of the engine's names (reader_files.h).
bool ReaderReplaceFile(const char* from, const char* to);

#define printf PonsPrint
#define fprintf PonsPrintTo
#define atexit(function) ((void)0)
#define system(command) (-1)
#define getenv(name) (static_cast<char*>(nullptr))
#define IMG_Load(name) (static_cast<SDL_Surface*>(nullptr))
// The window is as large as the game's picture, whatever the display.
#define SDL_GetCurrentDisplayMode(display, mode) ((mode)->h = 100000, 0)
#define SDL_ShowMessageBox(data, answer) (*(answer) = 1, 0)
