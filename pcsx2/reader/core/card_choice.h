// SPDX-FileCopyrightText: PCSX2 Reader fork contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

// Which memory card a disc uses. Only the standard library is used, for the tests.

#include <string>
#include <string_view>

namespace Reader {

/// Whether a card (an image file, or a folder card) has anything in its root folder. False for
/// a card that is not there, is blank or was only formatted.
[[nodiscard]] bool CardHasSaves(const std::string& path);

/// The serial whose card ("<saves>/<serial>/card.ps2") a disc uses. Every disc of a game on
/// several discs uses the first disc's (disc_sets.inc, written by tools/reader/disc-sets.py from
/// PCSX2's game index), so that a later disc finds the saves made on the first. A later disc
/// that already has saves on a card of its own keeps that card.
[[nodiscard]] std::string CardSerialOf(const std::string& saves, std::string_view serial);

} // namespace Reader
