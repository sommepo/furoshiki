// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The CRT filter's values (../shared/reader/core/crt.h) in the program's layers
// (play_settings.h): for all consoles, one console or one game, as picture.screen in
// program/settings.json, one line of text ("screen=2.000;strength=0.600"). A layer keeps only
// what differs from the layers under it, so a console that changes the curvature still follows
// all consoles' strength. Under every layer: the table's first values.
//
// The settings from before there were kinds of screen (picture.crt, and picture/crt in
// reader.ini) are read once, by CarryOver, and left as they are: an earlier version of the
// program finds its own again.

#include <QMap>
#include <QString>
#include <QStringList>
#include "play_settings.h"
#include "reader/core/crt.h"

namespace Home::CrtLayers {

/// The key in program/settings.json.
inline const QString Key = QStringLiteral("picture.screen");
/// The older settings' key there, and the reader's own (ReaderCrtPage::SettingsKey), which were
/// under every layer.
inline const QString OldKey = QStringLiteral("picture.crt");
inline const QString ReaderKey = QStringLiteral("picture/crt");

using Values = QMap<QString, double>;

/// A line of text as values; a key the table does not know is skipped.
[[nodiscard]] Values Parse(const QString& text);
/// Values as a line of text, in the table's order (only the keys given).
[[nodiscard]] QString Join(const Values& values);
/// Every key of the table at its first value (but those the program fills in by itself).
[[nodiscard]] Values Initial();

/// As the shader's side takes them.
[[nodiscard]] Reader::Crt::Values ForCrt(const Values& values);

/// Whether a console's games are shown through the filter: not the 3DS's and the DS's, whose two
/// screens are handhelds', nor the Vita's, whose core does not draw it. Their games have it off whatever the layers say.
[[nodiscard]] bool Takes(const QString& console);

/// Every value for a game of a console (either may be empty: all consoles, or a console).
[[nodiscard]] Values Resolved(const PlaySettings& play, const QString& console,
                              const QString& game = {});
/// What that layer shows where it has nothing of its own: the layers under it.
[[nodiscard]] Values Below(const PlaySettings& play, const QString& console,
                           const QString& game = {});
/// Keeps `values` in that layer as what differs from the layers under it; takes the layer's
/// own out when nothing does. Not saved: the caller saves.
void Store(PlaySettings& play, const Values& values, const QString& console,
           const QString& game = {});

/// The layer a change made over a game goes to (the Reader menu's CRT page): the game's when it
/// has values of its own, else its console's when that has, else all consoles'.
struct Layer {
    QString console;
    QString game;
};
[[nodiscard]] Layer Target(const PlaySettings& play, const QString& console, const QString& game);

/// An older line with the filter switched off, its other values as they were; `text` itself
/// where it does not switch it on.
[[nodiscard]] QString Off(const QString& text);
/// Every layer's older settings as settings of today, beside the older ones; `base` is
/// reader.ini's line. How many layers were carried over. Not saved: the caller saves, and calls
/// this once.
int CarryOver(PlaySettings& play, const QString& base);

/// The kind of screen a console has (empty: all consoles), as the settings say it ("Television",
/// "Off").
[[nodiscard]] QString ScreenName(const PlaySettings& play, const QString& console = {},
                                 const QString& game = {});
/// The settings row's word for every console at once: the screen's name where they all have the
/// same, else how many have the filter on ("On · 3 consoles"; "On · 1 game" where only games do).
[[nodiscard]] QString Summary(const PlaySettings& play, const QStringList& consoles);

} // namespace Home::CrtLayers
