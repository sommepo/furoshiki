// SPDX-FileCopyrightText: Flycast Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A debug build's memory watch (built with READER_WATCH, which also turns the recompiler off: its
// accesses go straight to memory and are not seen here). Each access that the processor makes to
// the watched range is recorded with the instruction's address (pc) and the return address (pr).
// Furoshiki's development channel asks for it: watch, watch-read, watch-log.
#ifdef READER_WATCH
#include <cstdint>
#include <string>

namespace Reader::Watch {
extern volatile bool active;
extern volatile bool reading;
void Hit(std::uint32_t addr, std::uint64_t value, std::uint32_t size);
/// Reads, from `watch-read ADDR LEN [MAX]`: recorded in the same log, marked "read".
void Read(std::uint32_t addr, std::uint32_t size);
void SetRead(std::uint32_t addr, std::uint32_t len, std::uint32_t max_hits);
void Set(std::uint32_t addr, std::uint32_t len, std::uint32_t max_hits);
std::string Log(bool clear);
} // namespace Reader::Watch
#endif
