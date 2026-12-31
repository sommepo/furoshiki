/* SPDX-FileCopyrightText: Furoshiki contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * What NP2kai's libretro front (sdl/libretro/libretro.c) asks of the reader's side: starting a
 * game's disks, ending the game, and the controller as the PC-98's keyboard and mouse. */
#pragma once

#include "libretro.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the machine with the disk `game` and those that belong to it. `saves` and `system` are the
 * front's folders. 0 when it runs. */
int ReaderStart(const char* game, const char* saves, const char* system);
/* The copy that is played of the disk `path`, which belongs to the running game; NULL when it could
 * not be made. The text stays until the next call. */
const char* ReaderDisk(const char* path);
/* The drive whose disk is changed, from 1 (libretro.c). */
unsigned ReaderDiskDrive(void);
/* The file of a disk in the list, or an empty text (libretro.c). */
const char* ReaderDiskFile(unsigned index);
/* Ends the game: another can be started then. */
void ReaderStop(void);
/* The controller and the pointer, once a frame. */
void ReaderInput(retro_input_state_t state);
/* The keys and buttons are let go. */
void ReaderInputReset(void);
/* The four ways of the d-pad are the numeric keypad's keys (1) or the arrow keys (0). */
void ReaderInputKeypad(int keypad);

/* The running game's ID, title and folder of disks (UTF-8), empty without one. */
const char* ReaderGameId(void);
const char* ReaderGameTitle(void);
const char* ReaderGameFolder(void);
/* Why the game did not start, for the user. */
const char* ReaderStartError(void);

/* Defined by the core's glue; the front calls it after each frame. */
extern void (*ReaderFrame)(int width, int height);

#ifdef __cplusplus
}
#endif
