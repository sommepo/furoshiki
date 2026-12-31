/* Copyright (C) 2026 Furoshiki contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Reader fork: xsystem4 as a libretro core (XSYS4_LIBRETRO).
 *
 * The engine is written as a program with a main loop of its own: it draws, swaps the window,
 * waits and polls events wherever its scripts ask. Here it runs as a coroutine (libco) on the
 * front end's thread. Each retro_run switches into it; it comes back when it has presented a
 * frame (lr_present), when it waits (lr_delay) past the time a frame has, or when it looks at its
 * input after that time (lr_poll_input). The picture is drawn into the front end's framebuffer,
 * the sound is mixed here, 735 frames a run, and the front end's pointer and buttons become the
 * engine's mouse and keys.
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
/* Only MultiByteToWideChar is needed. Without NOUSER, winuser.h defines VK_LBUTTON and the other
 * key codes as macros, which break the engine's enum of the same names in input.h. */
#define WIN32_LEAN_AND_MEAN
#define NOUSER
#include <windows.h>
#endif

#include <libco.h>
#include <libretro.h>

#include "system4/ain.h"

#include "input.h"
#include "xsystem4.h"
#include "libretro_frontend.h"

int xsystem4_main(int argc, char *argv[]);

#define LR_FPS 60.0
#define LR_SAMPLE_RATE 44100
#define LR_FRAMES_PER_RUN (LR_SAMPLE_RATE / 60)
#define LR_MAX_RUNS_DUE 6
#define LR_STACK_SIZE (64 * 1024 * 1024)
#define LR_MAX_WIDTH 2560
#define LR_MAX_HEIGHT 1440
/* How long the engine may run in one retro_run before it hands control back at a wait. */
#define LR_RUN_BUDGET_MS 14

static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;
static retro_log_printf_t log_cb;
static struct retro_hw_render_callback hw_render;

static cothread_t main_thread;
static cothread_t engine_thread;
static bool engine_started;
static bool engine_ended;
static bool context_ready;
static bool frame_presented;
static uint64_t run_started_ms;

static char game_path[4096];
static char game_dir[4096];
static char save_dir[4096];
static char data_dir[4096];
static int view_width = 1024, view_height = 768;

static int pointer_x, pointer_y;
static bool pointer_moved_by_game;
static int16_t last_pointer_raw_x = INT16_MIN, last_pointer_raw_y = INT16_MIN;
static bool wheel_held[2];

static void lr_log(enum retro_log_level level, const char *fmt, ...)
{
	char buffer[1024];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buffer, sizeof(buffer), fmt, ap);
	va_end(ap);
	if (log_cb)
		log_cb(level, "[xsystem4] %s\n", buffer);
	else
		fprintf(stderr, "[xsystem4] %s\n", buffer);
}

static uint64_t now_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

#ifdef _WIN32
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
/* Windows rounds a plain sleep up to its timer tick (15.6 ms by default), so a wait of a few
 * milliseconds inside a frame made each retro_run take about 20 ms: 50 runs a second instead of
 * 60, and the sound ran short. A high resolution waitable timer (Windows 10 1803 and later) sleeps
 * for the time asked; older systems fall back to Sleep. */
static void sleep_ms(uint32_t ms)
{
	// One timer a thread: a waitable timer shared by two waiting threads would wake the wrong one.
	static _Thread_local HANDLE timer;
	static _Thread_local bool tried;
	if (!tried) {
		tried = true;
		timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	}
	if (timer) {
		LARGE_INTEGER due;
		due.QuadPart = -(LONGLONG)ms * 10000;
		if (SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) {
			WaitForSingleObject(timer, INFINITE);
			return;
		}
	}
	Sleep(ms);
}
#else
static void sleep_ms(uint32_t ms)
{
	struct timespec ts = { .tv_sec = ms / 1000, .tv_nsec = (long)(ms % 1000) * 1000000 };
	nanosleep(&ts, NULL);
}
#endif

/* ---- What the engine asks of its front end (libretro_frontend.h) ---- */

/* The glue sets this from where the core's library is, before a game is loaded. */
void xsystem4_lr_set_data_dir(const char *dir)
{
	snprintf(data_dir, sizeof(data_dir), "%s", dir ? dir : ".");
}

/* The game file the front end loaded (its .ain), for the glue. */
const char *xsystem4_lr_game_path(void)
{
	return game_path;
}

/* The engine libraries the loaded game's .ain names (SACT2, MsgLogManager, PartsEngine...),
 * one at a time, for the glue: they say which era of the engine the game is of, and so which
 * script reads a game that has none of its own. The file is read here on its own, before the
 * engine has started. */
void xsystem4_lr_each_library(void (*each)(void *context, const char *name), void *context)
{
	int error = 0;
	struct ain *game = game_path[0] ? ain_open(game_path, &error) : NULL;
	if (!game)
		return;
	for (int i = 0; i < game->nr_libraries; i++) {
		if (game->libraries[i].name)
			each(context, game->libraries[i].name);
	}
	ain_free(game);
}

const char *lr_data_dir(void)
{
	return data_dir[0] ? data_dir : ".";
}

unsigned lr_framebuffer(void)
{
	return hw_render.get_current_framebuffer ? (unsigned)hw_render.get_current_framebuffer() : 0;
}

static bool on_engine_thread(void)
{
	return engine_thread && co_active() == engine_thread;
}

/* Back to retro_run; the engine goes on at the next one, with its GL state set again. */
static void yield_to_frontend(void)
{
	co_switch(main_thread);
	gfx_lr_restore_state();
}

void xsystem4_lr_frame(unsigned width, unsigned height);
unsigned xsystem4_lr_frames_due(void);

void lr_present(void)
{
	if (!on_engine_thread())
		return;
	xsystem4_lr_frame((unsigned)view_width, (unsigned)view_height);
	frame_presented = true;
	yield_to_frontend();
}

void lr_delay(uint32_t ms)
{
	if (!on_engine_thread()) {
		sleep_ms(ms);
		return;
	}
	uint64_t until = now_ms() + ms;
	for (;;) {
		uint64_t now = now_ms();
		if (now >= until)
			return;
		uint64_t budget_end = run_started_ms + LR_RUN_BUDGET_MS;
		if (now < budget_end) {
			uint64_t left = until - now, budget = budget_end - now;
			sleep_ms((uint32_t)(left < budget ? left : budget));
		} else {
			yield_to_frontend();
		}
	}
}

static void read_input(void);

void lr_poll_input(void)
{
	if (on_engine_thread() && now_ms() >= run_started_ms + LR_RUN_BUDGET_MS)
		yield_to_frontend();
	read_input();
}

void lr_mouse_get_pos(int *x, int *y)
{
	*x = pointer_x;
	*y = pointer_y;
}

void lr_mouse_set_pos(int x, int y)
{
	pointer_x = x;
	pointer_y = y;
	pointer_moved_by_game = true;
}

_Noreturn void lr_exit(int code)
{
	lr_log(code ? RETRO_LOG_ERROR : RETRO_LOG_INFO, "the game ended (code %d)", code);
	engine_ended = true;
	if (environ_cb)
		environ_cb(RETRO_ENVIRONMENT_SHUTDOWN, NULL);
	for (;;)
		co_switch(main_thread);
}

int lr_show_simple_message_box(const char *title, const char *message)
{
	lr_log(RETRO_LOG_WARN, "%s: %s", title ? title : "", message ? message : "");
	return 0;
}

int lr_show_message_box(const SDL_MessageBoxData *data, int *button)
{
	lr_log(RETRO_LOG_WARN, "%s: %s", data->title ? data->title : "", data->message ? data->message : "");
	/* The button Enter would choose, as a player who closed the box would. */
	*button = data->numbuttons > 0 ? data->buttons[0].buttonid : 0;
	for (int i = 0; i < data->numbuttons; i++) {
		if (data->buttons[i].flags & SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT) {
			*button = data->buttons[i].buttonid;
			break;
		}
	}
	return 0;
}

int lr_open_url(const char *url)
{
	lr_log(RETRO_LOG_INFO, "the game asked to open %s", url ? url : "");
	return -1;
}

/* ---- Input ---- */

/* A button of the front end's joypad and the game's key it presses. */
static const struct { unsigned id; int key; } joypad_keys[] = {
	{ RETRO_DEVICE_ID_JOYPAD_A,      VK_RETURN },
	{ RETRO_DEVICE_ID_JOYPAD_B,      VK_RBUTTON },
	{ RETRO_DEVICE_ID_JOYPAD_X,      VK_SPACE },
	{ RETRO_DEVICE_ID_JOYPAD_R,      VK_CONTROL },
	{ RETRO_DEVICE_ID_JOYPAD_START,  VK_ESCAPE },
	{ RETRO_DEVICE_ID_JOYPAD_SELECT, VK_TAB },
	{ RETRO_DEVICE_ID_JOYPAD_UP,     VK_UP },
	{ RETRO_DEVICE_ID_JOYPAD_DOWN,   VK_DOWN },
	{ RETRO_DEVICE_ID_JOYPAD_LEFT,   VK_LEFT },
	{ RETRO_DEVICE_ID_JOYPAD_RIGHT,  VK_RIGHT },
};

static void read_input(void)
{
	if (!input_state_cb)
		return;

	/* The pointer, from -0x7fff to 0x7fff over the picture, in the game's pixels. A game that
	 * moved the cursor keeps it where it put it until the pointer moves again. */
	int16_t rx = input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X);
	int16_t ry = input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y);
	if (rx != last_pointer_raw_x || ry != last_pointer_raw_y || !pointer_moved_by_game) {
		pointer_x = (int)(((int32_t)rx + 0x7fff) * (int64_t)view_width / 0xfffe);
		pointer_y = (int)(((int32_t)ry + 0x7fff) * (int64_t)view_height / 0xfffe);
		if (pointer_x < 0) pointer_x = 0;
		if (pointer_y < 0) pointer_y = 0;
		if (pointer_x >= view_width) pointer_x = view_width - 1;
		if (pointer_y >= view_height) pointer_y = view_height - 1;
		if (rx != last_pointer_raw_x || ry != last_pointer_raw_y)
			pointer_moved_by_game = false;
		last_pointer_raw_x = rx;
		last_pointer_raw_y = ry;
	}
	bool left = input_state_cb(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED) != 0;
	bool right = input_state_cb(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_RELOAD) != 0;

	bool keys[VK_NR_KEYCODES] = { 0 };
	keys[VK_LBUTTON] = left;
	keys[VK_RBUTTON] = right;
	for (size_t i = 0; i < sizeof(joypad_keys) / sizeof(*joypad_keys); i++) {
		if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, joypad_keys[i].id))
			keys[joypad_keys[i].key] = true;
	}
	static const int used[] = { VK_LBUTTON, VK_RBUTTON, VK_RETURN, VK_SPACE, VK_CONTROL, VK_ESCAPE,
	                            VK_TAB, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT };
	for (size_t i = 0; i < sizeof(used) / sizeof(*used); i++)
		input_lr_set_key(used[i], keys[used[i]]);

	/* L and R2 turn the wheel back and forward once a press: the backlog in most games. */
	bool l = input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L) != 0;
	bool r2 = input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2) != 0;
	if (l && !wheel_held[0])
		input_lr_wheel(1);
	if (r2 && !wheel_held[1])
		input_lr_wheel(-1);
	wheel_held[0] = l;
	wheel_held[1] = r2;
}

/* ---- The engine's coroutine ---- */

static void engine_entry(void)
{
	char *argv[] = { "xsystem4", "--save-folder", save_dir, game_dir, NULL };
	int rc = xsystem4_main(4, argv);
	lr_exit(rc);
}

/* ---- libretro ---- */

static void context_reset(void)
{
	context_ready = true;
}

static void context_destroy(void)
{
	context_ready = false;
}

/* Reads the view size a game's AliceStart.ini gives (Rance 01's 1024x768); the engine says the
 * size it settles on when it starts drawing (gfx_init), so this is only the first guess. */
static void read_view_size(const char *dir)
{
	char path[4200];
	snprintf(path, sizeof(path), "%s/AliceStart.ini", dir);
#ifdef _WIN32
	FILE *f = NULL;
	int wlen = MultiByteToWideChar(CP_UTF8, 0, path, -1, NULL, 0);
	if (wlen > 0) {
		wchar_t *wpath = malloc((size_t)wlen * sizeof(wchar_t));
		if (wpath) {
			if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, wlen) > 0)
				f = _wfopen(wpath, L"rb");
			free(wpath);
		}
	}
#else
	FILE *f = fopen(path, "rb");
#endif
	if (!f)
		return;
	char line[512];
	int w = 0, h = 0;
	while (fgets(line, sizeof(line), f)) {
		if (!strncmp(line, "ViewWidth", 9))
			w = atoi(strchr(line, '=') ? strchr(line, '=') + 1 : "0");
		else if (!strncmp(line, "ViewHeight", 10))
			h = atoi(strchr(line, '=') ? strchr(line, '=') + 1 : "0");
	}
	fclose(f);
	if (w > 0 && h > 0) {
		view_width = w;
		view_height = h;
	}
}

void gfx_lr_view_size(int width, int height)
{
	if (width <= 0 || height <= 0 || (width == view_width && height == view_height))
		return;
	view_width = width;
	view_height = height;
	struct retro_game_geometry geometry = {
		.base_width = (unsigned)width,
		.base_height = (unsigned)height,
		.max_width = LR_MAX_WIDTH,
		.max_height = LR_MAX_HEIGHT,
		.aspect_ratio = (float)width / height,
	};
	if (environ_cb)
		environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &geometry);
}

RETRO_API void retro_set_environment(retro_environment_t cb)
{
	environ_cb = cb;
	struct retro_log_callback logging;
	if (cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &logging))
		log_cb = logging.log;
}

RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { input_poll_cb = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { input_state_cb = cb; }
RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device) { (void)port; (void)device; }

RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }

RETRO_API void retro_init(void) {}

RETRO_API void retro_deinit(void) {}

RETRO_API void retro_get_system_info(struct retro_system_info *info)
{
	memset(info, 0, sizeof(*info));
	info->library_name = "xsystem4";
	info->library_version = "Furoshiki";
	info->valid_extensions = "ain";
	info->need_fullpath = true;
	info->block_extract = true;
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info *info)
{
	memset(info, 0, sizeof(*info));
	info->geometry.base_width = (unsigned)view_width;
	info->geometry.base_height = (unsigned)view_height;
	info->geometry.max_width = LR_MAX_WIDTH;
	info->geometry.max_height = LR_MAX_HEIGHT;
	info->geometry.aspect_ratio = (float)view_width / view_height;
	info->timing.fps = LR_FPS;
	info->timing.sample_rate = LR_SAMPLE_RATE;
}

RETRO_API bool retro_load_game(const struct retro_game_info *game)
{
	if (!game || !game->path)
		return false;
	if (engine_started) {
		/* The engine keeps its state in globals and cannot start over in one process. */
		lr_log(RETRO_LOG_ERROR, "a System 4 game already ran in this process; quit Furoshiki to play another");
		return false;
	}

	snprintf(game_path, sizeof(game_path), "%s", game->path);
	snprintf(game_dir, sizeof(game_dir), "%s", game->path);
	char *slash = strrchr(game_dir, '/');
#ifdef _WIN32
	char *backslash = strrchr(game_dir, '\\');
	if (!slash || (backslash && backslash > slash))
		slash = backslash;
#endif
	if (slash)
		*slash = '\0';
	else
		snprintf(game_dir, sizeof(game_dir), ".");
	read_view_size(game_dir);

	const char *saves = NULL;
	if (!environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &saves) || !saves || !*saves)
		saves = game_dir;
	const char *name = slash ? slash + 1 : game->path;
	char base[256];
	snprintf(base, sizeof(base), "%s", name);
	char *dot = strrchr(base, '.');
	if (dot)
		*dot = '\0';
	snprintf(save_dir, sizeof(save_dir), "%s/%s", saves, base);

	enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
	environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format);

	memset(&hw_render, 0, sizeof(hw_render));
#ifdef USE_GLES
	hw_render.context_type = RETRO_HW_CONTEXT_OPENGLES3;
	hw_render.version_major = 3;
	hw_render.version_minor = 0;
#else
	hw_render.context_type = RETRO_HW_CONTEXT_OPENGL_CORE;
	hw_render.version_major = 3;
	hw_render.version_minor = 3;
#endif
	hw_render.context_reset = context_reset;
	hw_render.context_destroy = context_destroy;
	hw_render.depth = true;
	hw_render.stencil = true;
	hw_render.bottom_left_origin = true;
	if (!environ_cb(RETRO_ENVIRONMENT_SET_HW_RENDER, &hw_render)) {
		lr_log(RETRO_LOG_ERROR, "no OpenGL context of the version the engine needs");
		return false;
	}

	engine_thread = co_create(LR_STACK_SIZE, engine_entry);
	if (!engine_thread) {
		lr_log(RETRO_LOG_ERROR, "could not make the engine's coroutine");
		return false;
	}
	engine_started = true;
	lr_log(RETRO_LOG_INFO, "game %s, saves in %s", game_dir, save_dir);
	return true;
}

/* The game's save folder, set by retro_load_game: the core's glue tells save sync about it. */
const char *xsystem4_lr_save_dir(void)
{
	return save_dir;
}

RETRO_API bool retro_load_game_special(unsigned type, const struct retro_game_info *info, size_t num)
{
	(void)type; (void)info; (void)num;
	return false;
}

RETRO_API void retro_unload_game(void)
{
	/* The engine's coroutine stays as it is: it holds the game's memory and is never resumed. */
	engine_ended = true;
}

RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

RETRO_API void retro_reset(void) {}

RETRO_API void retro_run(void)
{
	input_poll_cb();
	main_thread = co_active();
	frame_presented = false;
	run_started_ms = now_ms();

	if (context_ready && !engine_ended)
		co_switch(engine_thread);

	if (frame_presented)
		video_cb(RETRO_HW_FRAME_BUFFER_VALID, (unsigned)view_width, (unsigned)view_height, 0);
	else
		video_cb(NULL, (unsigned)view_width, (unsigned)view_height, 0);

	// The engine goes by the clock, so a run that comes late owes the sound of the time that passed.
	const unsigned due = xsystem4_lr_frames_due();
	const int frames = LR_FRAMES_PER_RUN * (int)(due < 1 ? 1 : due > LR_MAX_RUNS_DUE ? LR_MAX_RUNS_DUE : due);
	static float mix[LR_FRAMES_PER_RUN * LR_MAX_RUNS_DUE * 2];
	static int16_t samples[LR_FRAMES_PER_RUN * LR_MAX_RUNS_DUE * 2];
	if (engine_ended || !context_ready)
		memset(mix, 0, sizeof(mix));
	else
		mixer_lr_render(mix, frames);
	for (int i = 0; i < frames * 2; i++) {
		float v = mix[i] * 32767.0f;
		samples[i] = v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int16_t)v;
	}
	audio_batch_cb(samples, (size_t)frames);
}

RETRO_API size_t retro_serialize_size(void) { return 0; }
RETRO_API bool retro_serialize(void *data, size_t size) { (void)data; (void)size; return false; }
RETRO_API bool retro_unserialize(const void *data, size_t size) { (void)data; (void)size; return false; }
RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned index, bool enabled, const char *code) { (void)index; (void)enabled; (void)code; }
RETRO_API void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
RETRO_API size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
