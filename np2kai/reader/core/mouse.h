// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The place of a game's own cursor, taken from the mouse driver's answers to the game (INT 33h).
// The processor calls these when a program calls the driver and when it returns to the program.

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/** Not 0 while a program waits for the driver to say where the cursor is. */
extern int ReaderMouseWaits;

/** A program calls the driver with these registers, and goes on at cs:ip. */
void ReaderMouseAsked(unsigned cs, unsigned ip, unsigned ax, unsigned cx, unsigned dx);

/** The processor returned from an interrupt to cs:ip, with these registers. */
void ReaderMouseAnswered(unsigned cs, unsigned ip, unsigned bx, unsigned cx, unsigned dx);

#ifdef __cplusplus
}
#endif
