/* Copyright (C) 2026 Furoshiki contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Reader fork: the engine as the core's front (xsystem4_front.cpp) uses it.
 *
 * The engine keeps its state in global variables and cannot start twice, so the front calls it
 * only through this table. For a second game the front loads a copy of the core's library, which
 * has variables of its own, and uses the copy's table.
 */

#ifndef XSYSTEM4_ENGINE_H
#define XSYSTEM4_ENGINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <libretro.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What the front gives the engine. It outlives every engine. */
struct xsystem4_front {
	retro_environment_t environment;
	retro_video_refresh_t video_refresh;
	retro_audio_sample_batch_t audio_batch;
	retro_input_poll_t input_poll;
	retro_input_state_t input_state;
	/* The engine presented a frame of this size. Called on the engine's coroutine. */
	void (*frame)(unsigned width, unsigned height);
	/* How many runs' sound the present run should give. */
	unsigned (*frames_due)(void);
	/* Where the engine's shaders and fonts are, and the game's .ain file (UTF-8). */
	const char *data_dir;
	const char *game;
};

struct xsystem4_engine {
	/* False, with the reason logged, when the game cannot start. Once for each copy. */
	bool (*load)(const struct xsystem4_front *front);
	void (*unload)(void);
	void (*run)(void);
	void (*av_info)(struct retro_system_av_info *info);
	/* The loaded game's save folder (UTF-8). */
	const char *(*save_dir)(void);
	/* The engine libraries that the game's .ain names, one at a time. */
	void (*each_library)(void (*each)(void *context, const char *name), void *context);
	/* The text block (src/libretro_frontend.h, LR_TEXT_BASE). */
	size_t (*text_read)(uint64_t address, void *buffer, size_t size);
	uint64_t (*text_size)(void);
};

/* The table of this copy of the library, which exports the function. */
#ifdef _WIN32
__declspec(dllexport)
#else
__attribute__((visibility("default")))
#endif
const struct xsystem4_engine *xsystem4_engine_get(void);

#ifdef __cplusplus
}
#endif

#endif
