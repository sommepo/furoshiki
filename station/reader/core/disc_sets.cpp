// SPDX-FileCopyrightText: Station Reader fork contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "reader/core/disc_sets.h"

#include "../../../cores/disc_sets.h"

namespace Reader {

namespace {

constexpr ReaderCore::LaterDisc kLaterDiscs[] = {
#include "reader/core/disc_sets.inc"
};

} // namespace

std::string CardSerialOf(std::string_view serial) {
    return ReaderCore::FirstDiscOf(kLaterDiscs, serial);
}

} // namespace Reader
