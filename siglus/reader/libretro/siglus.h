/* SPDX-FileCopyrightText: Furoshiki contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The Siglus engine's C interface (reader/engine/src/lib.rs). Paths and texts are UTF-8.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SiglusPlayer SiglusPlayer;

/* In the order of player.rs, KEYS. */
enum {
    SIGLUS_LEFT_BUTTON = 1 << 0,
    SIGLUS_RIGHT_BUTTON = 1 << 1,
    SIGLUS_UP = 1 << 2,
    SIGLUS_DOWN = 1 << 3,
    SIGLUS_LEFT = 1 << 4,
    SIGLUS_RIGHT = 1 << 5,
    SIGLUS_ENTER = 1 << 6,
    SIGLUS_SKIP = 1 << 7,
    SIGLUS_PAGE_UP = 1 << 8,
    SIGLUS_PAGE_DOWN = 1 << 9,
    SIGLUS_SPACE = 1 << 10,
};

typedef struct SiglusInput {
    int32_t x, y; /* the pointer in the game's pixels, when has_pointer */
    int32_t has_pointer;
    int32_t wheel; /* notches, up positive */
    uint32_t buttons;
} SiglusInput;

SiglusPlayer* siglus_open(const char* root, const char* saves);
void siglus_close(SiglusPlayer* player);
void siglus_size(const SiglusPlayer* player, uint32_t* width, uint32_t* height);
int siglus_run(SiglusPlayer* player, const SiglusInput* input, uint32_t ticks);
int siglus_picture(SiglusPlayer* player, uint32_t* pixels, uint32_t width, uint32_t height);
void siglus_sound(SiglusPlayer* player, int16_t* samples, size_t frames);
void siglus_error(char* text, size_t size);
size_t siglus_text_read(uint64_t address, uint8_t* buffer, size_t size);
uint64_t siglus_text_size(void);

#ifdef __cplusplus
}
#endif
