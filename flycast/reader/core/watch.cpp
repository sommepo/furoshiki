// SPDX-FileCopyrightText: Flycast Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/core/watch.h"

#ifdef READER_WATCH
#include <cstdio>
#include <mutex>
#include <vector>
#include "hw/sh4/sh4_if.h"

namespace Reader::Watch {
volatile bool active = false;
volatile bool reading = false;
namespace {
std::mutex watch_mutex;
u32 watch_lo = 0, watch_hi = 0, watch_max = 64;
u32 read_lo = 0, read_hi = 0;
std::vector<std::string> watch_hits;
} // namespace

void Set(std::uint32_t addr, std::uint32_t len, std::uint32_t max_hits) {
    std::scoped_lock lock{watch_mutex};
    watch_lo = addr & 0x1FFFFFFF;
    watch_hi = watch_lo + len;
    watch_max = max_hits ? max_hits : 64;
    watch_hits.clear();
    active = len > 0;
}

void Hit(std::uint32_t addr, std::uint64_t value, std::uint32_t size) {
    const u32 a = addr & 0x1FFFFFFF;
    if (a + size <= watch_lo || a >= watch_hi) {
        return;
    }
    std::scoped_lock lock{watch_mutex};
    if (watch_hits.size() >= watch_max) {
        active = false;
        return;
    }
    char line[160];
    std::snprintf(line, sizeof line, "pc=%08x pr=%08x addr=%08x size=%u value=%llx", Sh4cntx.pc,
                  Sh4cntx.pr, addr, size, static_cast<unsigned long long>(value));
    watch_hits.emplace_back(line);
}

void SetRead(std::uint32_t addr, std::uint32_t len, std::uint32_t max_hits) {
    std::scoped_lock lock{watch_mutex};
    read_lo = addr & 0x1FFFFFFF;
    read_hi = read_lo + len;
    watch_max = max_hits ? max_hits : 64;
    watch_hits.clear();
    reading = len > 0;
}

void Read(std::uint32_t addr, std::uint32_t size) {
    const u32 a = addr & 0x1FFFFFFF;
    if (a + size <= read_lo || a >= read_hi) {
        return;
    }
    std::scoped_lock lock{watch_mutex};
    if (watch_hits.size() >= watch_max) {
        reading = false;
        return;
    }
    char line[160];
    std::snprintf(line, sizeof line, "read pc=%08x pr=%08x addr=%08x size=%u", Sh4cntx.pc, Sh4cntx.pr,
                  addr, size);
    watch_hits.emplace_back(line);
}

std::string Log(bool clear) {
    std::scoped_lock lock{watch_mutex};
    std::string out;
    for (const std::string& hit : watch_hits) {
        out += hit;
        out += ';';
    }
    if (clear) {
        watch_hits.clear();
        active = watch_hi > watch_lo;
    }
    return out;
}
} // namespace Reader::Watch
#endif
