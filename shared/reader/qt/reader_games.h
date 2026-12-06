// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QList>
#include <QPixmap>
#include <QString>
#include "reader/core/types.h"
#include "reader/desktop/catalog.h"

class QWidget;

namespace ReaderUi {

/**
 * Games with text-reading support from either bundled profiles or custom profiles placed in
 * the application's profile directory.
 */
namespace Games {
/// Returns all games with a profile, sorted by title. A custom profile overrides a bundled one.
[[nodiscard]] QList<ReaderApp::ProfileInfo> Supported();
/// Returns true if `game_id` has an available text profile.
[[nodiscard]] bool Covers(const QString& game_id);
/// Returns the audio capture policy declared by `title_id`'s profile ("never", "ask",
/// "always"), or an empty string if unspecified.
[[nodiscard]] QString AudioOf(const QString& title_id);
/// Returns the touch input mode declared by `title_id`'s profile ("game", "press", or empty).
[[nodiscard]] QString TouchOf(const QString& title_id);
/// Invalidates the cached profile list so the next query rescans after profiles are added or removed.
void Forget();
/**
 * Returns `picture` with a small boxed book badge in its top-right corner when `game_id` has
 * a text profile, or returns `picture` unchanged otherwise.
 */
[[nodiscard]] QPixmap Badged(const QPixmap& picture, const QString& game_id);
} // namespace Games

/**
 * Opens the game scripts manager dialog for viewing installed and published scripts (title,
 * coverage, target version, ID, and status), installing, updating, or removing scripts, and
 * importing custom script files.
 */
void RunGameScriptsDialog(QWidget* parent);

} // namespace ReaderUi
