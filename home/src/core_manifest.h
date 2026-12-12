// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The cores installed on this computer, found without loading them, and what each says of
// itself in its core.json (core_json.h). A core is loaded only when it is needed
// (home/docs/cores.md, "Where cores live on disk" and "Lazy loading").

#include <cstdint>
#include <string>
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include "core_manager.h"
#include "play_settings.h"

namespace Home {

/// A core's file found in one of the folders cores are looked for in.
struct InstalledCore {
    QString id;     ///< "pcsx2", from reader_core_pcsx2.dll
    QString binary; ///< The core's file
    bool user_data{}; ///< In the program's own folder (downloaded or installed from a file), not the program's
};

/// The folders cores are looked for in, first first: `given` (READER_HOME_CORES, for tests),
/// the program's user-data folder `<program>/cores`, then the program's own `<app>/cores` and
/// `<app>`.
[[nodiscard]] QStringList CoreFolders(const QString& given, const QString& program, const QString& app);

/// Every core in `folders`: a folder of its own (`cores/<id>/reader_core_<id>.dll`) or a file
/// straight in the folder (as the packages have them so far). The first core of an id found
/// wins, so that a core in the user-data folder takes the place of the one packaged with the
/// program. Those in `user_data` are marked as the program's own to change.
[[nodiscard]] QList<InstalledCore> FindInstalledCores(const QStringList& folders, const QString& user_data);

/// What a core's core.json says. The fields the program needs before it loads the core.
struct CoreManifest {
    QString id, key, name, version, system, short_name, app, app_name, game_id, script_index_url;
    int api_version{};
    int script_api{1}; ///< The script interface version the core offers (core_manager.h)
    uint32_t features{};
    bool identifies{}; ///< It can tell a game's ID from its file (reader_core_api.identify)
    uint32_t ports{1};
    uint32_t pointer_screens{};
    int32_t state_slots{};
    QStringList types; ///< The files its games are, lower case without the dot
    QList<PlaySetting> settings;
};

/// Reads core.json's text. False, with `error`, when it is not one or is of a newer format.
[[nodiscard]] bool ParseCoreJson(const QByteArray& text, CoreManifest& manifest, QString& error);

/// The shared manifest (shared/cores/core_manager.h) in the program's own types.
[[nodiscard]] CoreManifest FromShared(const ::Cores::CoreManifest& shared);

/// The fields the core manager chooses a game's core by, back in its plain types.
[[nodiscard]] ::Cores::CoreManifest ToShared(const CoreManifest& manifest);

/// The console as the settings' pages and layers have it.
[[nodiscard]] PlayConsole ConsoleOf(const CoreManifest& manifest);

/// The core's description without loading it: core.json beside the core's file, else the copy
/// kept in `cache` (KeepCoreJson) while the core's file is the same one (its size and time).
/// Empty when there is neither.
[[nodiscard]] QByteArray StoredCoreJson(const InstalledCore& core, const QString& cache);

/// Keeps `json` in `cache` for a core that has no core.json of its own (one packaged before
/// there was core.json), with its file's size and time, so that the next start need not load it.
void KeepCoreJson(const InstalledCore& core, const QString& cache, const std::string& json);

/// The folders looked in for games without being added (::Cores::FoundGameFolders on this
/// computer): "Games" in the home folder and on each drive, and other front ends' game folders.
[[nodiscard]] QStringList FoundGameFolders();

} // namespace Home
