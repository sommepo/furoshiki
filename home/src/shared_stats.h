// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Reading statistics shared between devices through a folder that the user keeps in sync
// themself (Syncthing, a network share, a cloud folder). Each device writes one file of its own,
// <folder>/<device id>.json, and reads every other device's file to add its reading to the
// Statistics page. As no two devices ever write the same file, a sync tool never has two
// versions of one file to choose between. The daily, weekly, monthly and yearly goals are one
// more file, goals.json, the newest written wins. The Android app writes and reads the same
// files (android/app/.../SharedStats.kt).
//
//   {"format": "furoshiki.stats", "version": 1, "device": "<id>", "name": "Z13",
//    "platform": "windows", "written": <ms>, "install": "<install>", "games": {"<id>": "<title>"},
//    "systems": {"<id>": "<console>"},
//    "days": [{"day": "2026-11-27", "game": "<id>", "chars": 123, "active_ms": 456}]}
//
// "install" is the device's install ID on the save sync service, where it has one (an older
// file has none): a device that also comes from the service as service-<install>.json is
// counted by its own file alone.

#include <QJsonObject>
#include <QString>
#include "library.h"

namespace Home::SharedStats {

/// The folder chosen (Settings › Sync & About › Statistics folder), else <shared folder>/stats.
[[nodiscard]] QString Folder();
void SetFolder(const QString& folder);

/// This device's id in the folder: made once, kept in the program's settings.
[[nodiscard]] QString DeviceId();

/// This install's ID on the save sync service (ReaderSettings::StatsInstall), as last told by
/// SetOwnInstall or TakeFromService; empty before. Kept in the program's settings.
[[nodiscard]] QString OwnInstall();
void SetOwnInstall(const QString& install);

/// This device's own reading, as a file: the library's days before any other device's are added.
[[nodiscard]] QJsonObject Record(const Library& library);
/// Writes the record to <folder>/<device id>.json when it differs from what is there.
/// False when the folder cannot be written.
bool WriteOwn(const QString& folder, const QJsonObject& record);

/// Adds every other device's file in the folder to the library's days, game days and totals.
/// Left out: Syncthing's conflict copies (*.sync-conflict-*), service-<OwnInstall()>.json (this
/// device as the service has it, written by another device), a device's service file when its
/// own file is there too (by the file's "install"), and a device id met twice.
/// Returns how many devices were added.
int AddOthers(Library& library, const QString& folder);

/**
 * The other Furoshikis' reading from the save sync service's GET /v1/stats (every device's
 * record, as each sends its own database's), written into the folder as
 * service-<install>.json in this folder's format, so that AddOthers adds them as it adds a
 * synced device's file. Only Furoshiki's records (app "reader-home", and Furoshiki for
 * Android's, "furoshi..."): the retired reader apps' records are left out, as a device's
 * library already counts those apps' reading. `own_install` (this install's ID) is left out
 * too, and kept as OwnInstall. A file is written only when its reading changed. Returns how
 * many files changed.
 */
int TakeFromService(const QString& folder, const QByteArray& stats_json, const QString& own_install);

/// Goals: what goals.json holds and when it was written (0 for none).
struct Goals {
    int daily{}, weekly{}, monthly{}, yearly{};
    qint64 written{};
};
[[nodiscard]] Goals ReadGoals(const QString& folder);
/**
 * A statistics folder was just chosen: when it has goals.json, this device takes those goals at
 * the next reload (HomeWindow::Reload) and true is returned; else false, and this device's
 * goals are to be written there (HomeWindow::ShareGoals).
 */
bool TakeGoalsOnChoosing(const QString& folder);
bool WriteGoals(const QString& folder, const Goals& goals);

} // namespace Home::SharedStats
