// SPDX-FileCopyrightText: Vita3K Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What Vita3K's own files tell the reader's side, at their "Reader fork" comments. A build
// without a reader leaves these empty, and the upstream app behaves as it always did. Filled by
// a core (reader/core_library/vita3k_core.cpp) before a game starts.

#include "reader/core/registers.h"

namespace Reader::Emu {

struct Events {
    /// Whether the instruction at `address` is hooked. Any guest thread, as code is translated.
    bool (*is_hooked)(u32 address) = nullptr;
    /// A hooked instruction is about to run. Any guest thread.
    void (*hook)(const GuestRegisters& registers) = nullptr;
    /// No hook can be carried out at `address`.
    void (*hook_unusable)(u32 address, const char* why) = nullptr;
    /// The loader put a module into memory: `path` as the game names it ("app0:eboot.bin").
    /// `module_nid` differs between two builds of it.
    void (*module_loaded)(const char* name, const char* path, u32 base, u32 size, u32 module_nid) = nullptr;
};
inline Events events;

} // namespace Reader::Emu
