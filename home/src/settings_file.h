// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The program's settings as one file (Settings › About › Export settings, Import settings).
//
// Settings are kept in several places (docs/guide/settings.md). The file has those that a user
// chooses on the pages, by an allow-list for each place. It never has a password, a token, a key or
// an address, a folder or a file's path, a command, or what belongs to this computer alone (save
// sync, the statistics' ID, the window's place). As a last check, a value that has one of the
// secrets the program keeps in it is left out, whatever its name is.
//
// Loading works in two steps, because the running program holds its settings in memory: the
// file is checked and left for the next start, and that start puts it in place before
// anything reads a setting. The settings that the file may have are replaced as a whole: one that
// it does not have goes back to its default. Everything else stays as it is.

#include <functional>
#include <set>
#include <string>
#include <QJsonObject>
#include <QString>

class QSettings;

namespace Home::SettingsFile {

/// Where the settings are kept.
struct Places {
    QSettings* program{};   ///< The window's own choices
    QString reader;         ///< reader.ini of this program alone
    QString reader_shared;  ///< reader.ini in the shared folder
    QString play;           ///< program/settings.json: the layers
    QString shared;         ///< settings.json in the shared folder: the trackpad's
    /// Whether a key of reader.ini belongs in `reader`, else in `reader_shared`.
    std::function<bool(const QString& key)> own;
};

/// The settings now, as the file has them. `secrets`: what the program keeps that is private.
[[nodiscard]] QJsonObject Read(const Places& places, const std::set<std::string>& secrets);
[[nodiscard]] QByteArray Text(const QJsonObject& file);

/// The settings of a file's text, with only what such a file may have; empty with `error` said
/// when it is no settings file or comes from a newer Furoshiki.
[[nodiscard]] QJsonObject Parse(const QByteArray& text, QString& error);

/// Puts a file's settings in place. Running it again gives the same result. False when a file could
/// not be read or written; settings.json files that cannot be read are never replaced.
bool Apply(const QJsonObject& file, const Places& places);

/// Leaves `file` for the next start, after a copy of the settings now is written in
/// `folder`/settings-backups. Returns the copy's path, or nothing when either could not be written.
[[nodiscard]] QString LeaveForNextStart(const QString& folder, const QJsonObject& file, const QJsonObject& now);
/// The file left for this start, or empty.
[[nodiscard]] QString Waiting(const QString& folder);

} // namespace Home::SettingsFile
