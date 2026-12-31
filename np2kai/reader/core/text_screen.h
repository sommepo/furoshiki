/* SPDX-FileCopyrightText: Furoshiki contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * What is written on the PC-98's screen, and where.
 *
 * A PC-98 has two screens over each other. The text screen holds character codes, so its text is
 * read from memory. On the graphics screen a program draws each character itself: it asks the font
 * ROM for the character by its JIS code, reads the 16 lines of its picture and writes them to video
 * memory. So the codes that a program asked for are known (ReaderFontSet, ReaderFontRead), and each
 * one is then looked for in the part of the picture that has changed. That works however the program
 * draws, and gives the place of every character.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The program chose a character of the font ROM. */
void ReaderFontSet(void);
/* The program reads the picture at `offset` of the font ROM's memory. */
void ReaderFontRead(uint32_t offset);
/* A frame was shown. */
void ReaderTextFrame(void);
/* The machine was started or reset: nothing is on the screen. */
void ReaderTextReset(void);

/* The text block that the script reads (its layout is in text_screen.cpp), from READER_TEXT_BASE. */
#define READER_TEXT_BASE 0x10000000u
size_t ReaderTextSize(void);
size_t ReaderTextBytes(uint64_t address, void* buffer, size_t size);

#ifdef __cplusplus
}
#endif
