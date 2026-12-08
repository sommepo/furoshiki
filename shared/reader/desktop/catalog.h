// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include <QString>

namespace ReaderApp {

/// Metadata parsed from a text profile's header comments.
struct ProfileInfo {
    QString title_id;
    /// Game title; defaults to the title ID if unspecified in the profile.
    QString title;
    /// Short description of which game text the profile captures; may be empty.
    QString reads;
    /// Target game version for the profile; may be empty.
    QString version;
    /// True if loaded from the local profiles folder, overriding any bundled profile.
    bool own{};
    /// Default card audio behavior declared by the profile ("never", "ask", or "always") for
    /// unvoiced games; empty if unspecified. Overridden by any per-game setting.
    QString audio;
    /// Touch-play mode declared by "-- reader: touch <mode>": "game" (game handles touch input
    /// directly), "press" (reader translates taps to button presses), or empty (disabled).
    QString touch;
    /// The console key of a game whose ID does not tell it ("-- reader: console system4"), such
    /// as a PC engine's game, whose ID is the game's own name; empty if unspecified.
    QString console;
};

/// Which games the reader can read, from the profiles themselves.
namespace Catalog {
/**
 * Reads the lines "-- reader: <key> <value>" among the comments a profile begins with: title,
 * reads, version and audio. Other lines, and other keys, are passed over.
 */
[[nodiscard]] ProfileInfo Describe(const QString& title_id, const QString& source, bool own);
/// The title ID a profile file of this name is for, or nothing when it is not a profile.
[[nodiscard]] std::optional<QString> TitleIdOf(const QString& file_name);
} // namespace Catalog

} // namespace ReaderApp
