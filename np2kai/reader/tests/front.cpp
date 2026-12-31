// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// np2kai_front: NP2kai's libretro frontend as a library of its own, for trials with a libretro
// program and no window. It shows what the reader's side needs by name.

#include "reader/core/front.h"
#include "reader/core/text_screen.h"

extern "C" __attribute__((visibility("default"))) size_t reader_text_bytes(uint64_t address, void* buffer, size_t size) {
    return ReaderTextBytes(address, buffer, size);
}
