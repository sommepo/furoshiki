/* SPDX-FileCopyrightText: Furoshiki contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The Lucifen engine's C interface (reader/engine/src/lib.rs). Paths and texts are UTF-8.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LucifenPlayer LucifenPlayer;

enum {
    LUCIFEN_PRIMARY = 1 << 0, /* the left mouse button */
    LUCIFEN_SECONDARY = 1 << 1,
    LUCIFEN_UP = 1 << 2,
    LUCIFEN_DOWN = 1 << 3,
    LUCIFEN_LEFT = 1 << 4,
    LUCIFEN_RIGHT = 1 << 5,
    LUCIFEN_CONFIRM = 1 << 6,
    LUCIFEN_CANCEL = 1 << 7,
    LUCIFEN_SKIP = 1 << 8,
    LUCIFEN_PAGE_UP = 1 << 9,
    LUCIFEN_PAGE_DOWN = 1 << 10,
};

typedef struct LucifenInput {
    int32_t x, y; /* the pointer in the game's pixels, when has_pointer */
    int32_t has_pointer;
    int32_t wheel; /* notches, up positive */
    uint32_t buttons;
} LucifenInput;

int lucifen_identify(const char* program, char* title, size_t size);
LucifenPlayer* lucifen_open(const char* root, const char* saves);
void lucifen_close(LucifenPlayer* player);
void lucifen_size(const LucifenPlayer* player, uint32_t* width, uint32_t* height);
int lucifen_run(LucifenPlayer* player, uint32_t microseconds, const LucifenInput* input);
int lucifen_picture(const LucifenPlayer* player, uint32_t* pixels, uint32_t width, uint32_t height);
void lucifen_sound(const LucifenPlayer* player, int16_t* samples, size_t frames);
void lucifen_error(char* text, size_t size);
size_t lucifen_text_read(uint64_t address, uint8_t* buffer, size_t size);
uint64_t lucifen_text_size(void);

#ifdef __cplusplus
}
#endif
