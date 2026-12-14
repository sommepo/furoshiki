/* Copyright (C) 2026 Furoshiki contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Reader fork: what the engine asks of its libretro front end
 * (reader/libretro/libretro_xsystem4.c) when it is built as a libretro core
 * (XSYS4_LIBRETRO). The engine then has no window, event loop or audio device of
 * its own: it runs as a coroutine of the front end's retro_run and hands control
 * back at each frame it presents, and whenever it waits.
 */

#ifndef SYSTEM4_LIBRETRO_FRONTEND_H
#define SYSTEM4_LIBRETRO_FRONTEND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef XSYS4_LIBRETRO

/* Where the engine's own files are (shaders, fonts): beside the core, not where it was built. */
const char *lr_data_dir(void);

/* The framebuffer the front end draws from: the window's framebuffer of a standalone build. */
unsigned lr_framebuffer(void);

/* A frame is ready in lr_framebuffer(): the front end shows it, and the engine goes on at the
 * next retro_run. The engine's GL state is set again before this returns. */
void lr_present(void);

/* The engine waits (SDL_Delay): the front end runs its frames meanwhile. */
void lr_delay(uint32_t ms);

/* The engine looks at its input (handle_events): the front end's input, read into the
 * engine's key and mouse state. Hands control back first when a frame's time has gone by. */
void lr_poll_input(void);

/* The pointer in the game's coordinates, and the game moving it. */
void lr_mouse_get_pos(int *x, int *y);
void lr_mouse_set_pos(int x, int y);

/* The engine ends (sys_exit): its coroutine never runs again. */
_Noreturn void lr_exit(int code);

/* input.c: a key of the game's (enum sact_keycode) pressed or let go by the front end, and
 * the mouse wheel turned (1 forward, -1 back). */
void input_lr_set_key(int code, bool down);
void input_lr_wheel(int direction);

/* video.c: the engine's GL state, set again after the front end drew with the same context. */
void gfx_lr_restore_state(void);

/* The game's view size, as the engine sets it: the front end's picture follows it. */
void gfx_lr_view_size(int width, int height);

/* audio_mixer.c: the next `frames` stereo frames of the mix, as 32-bit floats, into `out`. */
void mixer_lr_render(float *out, int frames);

/* parts/reader_text.c: the text the engine shows, for Furoshiki's game scripts. The core shows
 * this block as its memory from LR_TEXT_BASE; every field is little-endian, as the machines
 * the core runs on are. A script reads the header, then each slot newer than the last it read
 * (a slot's own serial says it was not written over meanwhile). */
#define LR_TEXT_BASE 0x10000000u
#define LR_TEXT_MAGIC 0x52345358u /* "XS4R" */
#define LR_TEXT_WINDOW_SLOTS 8
#define LR_TEXT_PART_SLOTS 512
#define LR_TEXT_MAX_GLYPHS 2048
#define LR_TEXT_PART_SET 1  /* Parts_SetText: value is the state, text the text */
#define LR_TEXT_PART_LINK 2 /* the part follows the message window (value 1) or not (0) */
#define LR_TEXT_PART_RELEASE 3 /* the part was released (-1: all parts) */
#define LR_TEXT_PART_SHOW 4 /* the part was shown (value 1) or hidden (0) */
#define LR_TEXT_PART_CG 5 /* the part got a picture by its name: value is the state, text the name */
/* StoatSpriteEngine's character sprites (CharSpriteManager), one character each, which older
 * games (Rance 02) lay their message text out with. The part field is the sprite's handle;
 * a handle is used again once it is released. */
#define LR_TEXT_CHAR_SET 6     /* the sprite got its character: text the character, box its place */
#define LR_TEXT_CHAR_SHOW 7    /* the sprite was shown (value 1) or hidden (0) */
#define LR_TEXT_CHAR_RELEASE 8 /* the sprite was released (-1: all, as when a save is loaded) */
/* The game's backlog (ADVLogList): value LR_TEXT_LOG_TEXT with the text added, LR_TEXT_LOG_LINE for
 * a new line, LR_TEXT_LOG_PAGE for a new page. The part field is unused. */
#define LR_TEXT_LOG 9
#define LR_TEXT_LOG_TEXT 0
#define LR_TEXT_LOG_LINE 1
#define LR_TEXT_LOG_PAGE 2
/* SACT2's sprite text (SP_TextDraw and the rest), which the System 4.0 games (Rance VI, Sengoku
 * Rance) draw their message text with. The part field is the sprite's number. */
#define LR_TEXT_SPRITE_TEXT 10  /* text drawn on the sprite: box where, in the game's view */
#define LR_TEXT_SPRITE_CLEAR 11 /* the sprite's text was cleared */
#define LR_TEXT_SPRITE_LINE 12  /* the sprite's text went to a new line */
/* The game's backlog in MsgLogManager: value is the entry's type, which each game gives its own
 * meaning (a message, a name, a voice). The part field is unused. */
#define LR_TEXT_MSGLOG_STRING 13 /* a string entry: text the string */
#define LR_TEXT_MSGLOG_INT 14    /* a number entry: box[0] the number */

struct lr_text_header {             /* at LR_TEXT_BASE */
	uint32_t magic;             /* +0 */
	uint32_t version;           /* +4 */
	uint32_t view_width;        /* +8: the game's view, the units of every box */
	uint32_t view_height;       /* +12 */
	uint32_t window_serial;     /* +16: message window texts written so far */
	uint32_t window_slots;      /* +20 */
	uint32_t window_slot_size;  /* +24 */
	uint32_t window_base;       /* +28: slot n of serial s is at window_base + (s % slots) * size */
	uint32_t part_serial;       /* +32: part events written so far */
	uint32_t part_slots;        /* +36 */
	uint32_t part_slot_size;    /* +40 */
	uint32_t part_base;         /* +44 */
	uint32_t reserved[4];
};

struct lr_text_window_slot {
	uint32_t serial;            /* +0 */
	int32_t part;               /* +4: the message window's part number */
	int32_t message_no;         /* +8: the MSG row the game said this was, -1 if none */
	int32_t box[4];             /* +12: the text area: x, y, width, height */
	uint32_t text_bytes;        /* +28 */
	uint32_t glyph_count;       /* +32: one per code point of the text */
	uint32_t cleared_at;        /* +36: the part serial when the window was last emptied since
	                               the slot before (0: it was not) */
	uint32_t waiting;           /* +40: the window shows its "click to go on" mark */
	uint32_t reserved[5];
	int32_t glyphs[LR_TEXT_MAX_GLYPHS][4]; /* +64: x, y, width, height; 0 width: nothing drawn */
	char text[16384];           /* +64 + 32768: UTF-8, no markup, '\n' where a line ends */
};

struct lr_text_part_slot {
	uint32_t serial;            /* +0 */
	uint32_t kind;              /* +4: LR_TEXT_PART_SET or LR_TEXT_PART_LINK */
	int32_t part;               /* +8 */
	int32_t value;              /* +12 */
	uint32_t text_bytes;        /* +16 */
	int32_t box[4];             /* +20: a text's place in the view, as drawn at the next frame
	                               (x, y, width, height; 0 width: not known) */
	uint32_t reserved[3];
	char text[464];             /* +48: UTF-8 */
};

struct lr_text_memory {
	struct lr_text_header header;
	struct lr_text_window_slot windows[LR_TEXT_WINDOW_SLOTS];
	struct lr_text_part_slot parts[LR_TEXT_PART_SLOTS];
};

struct string;
void lr_text_publish(void);
void lr_text_part_set(int part_no, int state, const struct string *text);
void lr_text_window_link(int part_no, bool link);
void lr_text_part_released(int part_no);
void lr_text_part_show(int part_no, bool show);
void lr_text_part_cg(int part_no, int state, const struct string *name);
void lr_text_char_set(int handle, const struct string *ch);
void lr_text_char_show(int handle, bool show);
void lr_text_char_released(int handle);
void lr_text_log(int what, const struct string *text);
void lr_text_sprite_text(int sp_no, const struct string *text, const int32_t box[4]);
void lr_text_sprite_clear(int sp_no);
void lr_text_sprite_line(int sp_no);
void lr_text_msglog_string(int type, const struct string *text);
void lr_text_msglog_int(int type, int value);
/* hll/CharSpriteManager.c: where a character sprite is in the view (false: no such sprite). */
bool lr_charsprite_box(int handle, int32_t box[4]);
size_t lr_text_read(uint64_t address, void *buffer, size_t size);
uint64_t lr_text_size(void);

/* The engine's dialogs, links and text input have no window of their own here. Every engine
 * source is compiled with this header included first (-include), so these replace SDL's.
 * The C headers first: several engine files use them without including them, and SDL's own
 * headers bring them in on Linux but not in the Windows build. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
int lr_show_simple_message_box(const char *title, const char *message);
int lr_show_message_box(const SDL_MessageBoxData *data, int *button);
int lr_open_url(const char *url);
#define SDL_ShowSimpleMessageBox(flags, title, message, window) lr_show_simple_message_box(title, message)
#define SDL_ShowMessageBox(data, button) lr_show_message_box(data, button)
#define SDL_OpenURL(url) lr_open_url(url)
#define SDL_StartTextInput() ((void)0)
#define SDL_StopTextInput() ((void)0)
#define SDL_Delay(ms) lr_delay(ms)

#endif /* XSYS4_LIBRETRO */

#endif /* SYSTEM4_LIBRETRO_FRONTEND_H */
