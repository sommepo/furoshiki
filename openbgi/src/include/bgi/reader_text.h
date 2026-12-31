/*
 * This file is part of OpenBGI (https://openbgi.net).
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * reader_text.h - (Reader fork) the text block a reading frontend reads
 *
 * Built only with BGI_READER (Furoshiki's core, reader/ at the top of this
 * tree).  The engine writes what it lays out and draws as text into one
 * block of memory, which the core shows to the frontend as memory from
 * BGI_READER_BASE.  Every field is little-endian.  A reader reads the
 * header, then each slot newer than the last one it read; a slot's own
 * serial says it was not written over meanwhile.
 *
 * Slot kinds:
 *   BGI_READER_MESSAGE  a text output laid out in a window ("91 90" and
 *                       the rest): `window` the window, `box` its text
 *                       layer on the screen, a box per code point of the
 *                       text in the screen's pixels, ruby left out
 *   BGI_READER_SURFACE  text drawn into a picture slot ("92 1C" .. "92 1E"):
 *                       `value` the slot, box[0], box[1] where in it
 *   BGI_READER_CLEAR    a window's text was cleared: `window` the window
 */
#ifndef BGI_READER_TEXT_H
#define BGI_READER_TEXT_H

#include <stddef.h>
#include <stdint.h>

#define BGI_READER_BASE 0x10000000u
#define BGI_READER_MAGIC 0x52494742u /* "BGIR" */
#define BGI_READER_VERSION 1
#define BGI_READER_SLOTS 32
#define BGI_READER_GLYPHS 1024
#define BGI_READER_TEXT 8192

#define BGI_READER_MESSAGE 1
#define BGI_READER_SURFACE 2
#define BGI_READER_CLEAR 3

typedef struct BgiReaderHeader /* at BGI_READER_BASE */
{
	uint32_t magic;     /* +0 */
	uint32_t version;   /* +4 */
	uint32_t serial;    /* +8: the newest slot's serial (0: none yet) */
	uint32_t slotCount; /* +12: BGI_READER_SLOTS */
	int32_t viewW;      /* +16: the game's picture, pixels */
	int32_t viewH;      /* +20 */
	uint32_t frame;     /* +24: pictures presented since the game started */
	uint32_t slotSize;  /* +28: sizeof(BgiReaderSlot_t) */
} BgiReaderHeader_t;

typedef struct BgiReaderSlot /* at BGI_READER_BASE + 32 + n * slotSize, n = serial % slotCount */
{
	uint32_t serial;     /* +0 */
	uint32_t kind;       /* +4 */
	int32_t window;      /* +8: a small number for the window, the same while it lives */
	int32_t value;       /* +12 */
	int32_t box[4];      /* +16: x, y, width, height */
	uint32_t glyphCount; /* +32 */
	uint32_t textBytes;  /* +36 */
	int32_t vertical;    /* +40: the window writes top to bottom */
	int32_t reserved[5]; /* +44 */
	int32_t glyphs[BGI_READER_GLYPHS][4]; /* +64: x, y, width, height per code point of the text */
	char text[BGI_READER_TEXT];           /* +64 + 16384: UTF-8, no markup, '\n' where a line ends */
} BgiReaderSlot_t;

#ifdef BGI_READER
struct OpenBGI;
struct Window;
struct RichChar;
/* scrollY: the document's scroll when the window keeps its text as one (glyphs are in its coordinates) */
void BgiReader_Message(struct OpenBGI* o, struct Window* win, const char* str, const struct RichChar* head, int scrollY);
void BgiReader_Surface(struct OpenBGI* o, int bmp, int x, int y, const char* str);
void BgiReader_Clear(struct OpenBGI* o, struct Window* win);
/* the host presented a picture: counts it and calls BgiReader_OnFrame */
void BgiReader_Frame(void);
/* set by the frontend's glue: how many calls' time the present one should cover, more than 1 when
   the game is late; NULL: always 1 */
extern unsigned (*BgiReader_FramesDue)(void);
/* set by the frontend's glue: called once a picture, on the engine's thread */
extern void (*BgiReader_OnFrame)(int viewW, int viewH);
/* set by the frontend's glue: called once a game is about to start, before the engine opens any
   file of its own (its saves among them), on the engine's thread */
extern void (*BgiReader_OnStarting)(void);
/* set by the host (src/host/libretro/core.c): runs fn(arg, from, to) over the rows 0 .. rows - 1,
   shared out in bands of whole rows to a few threads, and returns once every band is done; when
   NULL, the caller runs fn(arg, 0, rows) itself.  Only for work whose every row is written by the
   one call that has it (Blit_Xform's sprite blend, reader/patches/bgi-xform-rows.patch). */
typedef void (*BgiReaderRowsFn_t)(void* arg, int from, int to);
extern void (*BgiReader_RunRows)(BgiReaderRowsFn_t fn, void* arg, int rows);
size_t BgiReader_Read(uint64_t address, void* buffer, size_t size);
uint64_t BgiReader_Size(void);
void BgiReader_Reset(void);
#endif

#endif
