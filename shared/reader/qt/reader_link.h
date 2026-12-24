// SPDX-FileCopyrightText: Flycast Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Integration file written for Reader Home (<local data>/reader-home/apps/<app>.json),
// describing the executable path, launch arguments, supported games, and reading statistics.
// Reader Home reads this file if present; nothing here depends on Reader Home being installed.
//
// Shared across all reader forks.

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace ReaderUi::HomeLink {

struct About {
    QString app;           ///< App identifier (e.g. "flycast-reader"), used as filename and stats key
    QString name;          ///< Display name (e.g. "Flycast Reader")
    QString system;        ///< Console name (e.g. "Dreamcast")
    QStringList game_args; ///< Launch arguments for a game; "%ROM%" is replaced with the game path
    QStringList menu_args; ///< Launch arguments for opening the app menu
    /// Optional arguments added for fullscreen launch when not starting windowed. "%ID%" in
    /// game_args is replaced with the game ID for apps that launch by ID. `short_name` and
    /// `order` override the console badge label (e.g. "PS2") and sort order in Reader Home
    /// (home/src/library.h); leave empty / -1 to use Reader Home's defaults.
    QStringList fullscreen_args{};
    QString short_name{};
    int order{-1};
};

struct Game {
    QString id;
    QString title;
    QString path;
    QString cover; ///< Path to cover art image, or empty
    /// False for games without a text-reading script that Furoshiki still lists (serialized as
    /// "script": false).
    bool script{true};
    /// The core that plays it, where an app has several for its console (serialized as "core"
    /// when set; shared/cores/core_manager.h).
    QString core;
};

/// Returns the shared Reader Home directory: READER_HOME_DIR if set (for tests), otherwise
/// "reader-home" inside the local application data directory.
[[nodiscard]] QString Folder();

/// Reads shared settings from <folder>/settings.json written by Reader Home, or returns an
/// empty object if absent. If `changed` is non-null, sets it to whether the file changed
/// since the previous call.
[[nodiscard]] QJsonObject SharedSettings(bool* changed = nullptr);

/// Updates the app descriptor file. Passing null for `games` or `stats` preserves their
/// existing values in the file. Returns true if written or if only the timestamp differed.
bool Write(const About& about, const QList<Game>* games, const QJsonObject* stats);

/// Puts new figures in every app file whose name begins with `prefix`, but for `except`'s, and
/// leaves the rest of each file as it is. `record` is every game's (ReaderDatabase::StatsRecord):
/// a file gets those of the games that it lists or had figures for.
void WriteStats(const QString& prefix, const QString& except, const QJsonObject& record);

} // namespace ReaderUi::HomeLink
