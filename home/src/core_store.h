// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Cores a user installs, updates, rolls back and removes (home/docs/cores.md, "Where cores come
// from", "Safe installs, updates, rollback, locking, and crash recovery"). The index of cores
// published for download, and every step of an install that touches the disk: the checksum, a
// safe unpack into <id>.new, the swap that keeps <id>.prev, and the markers applied at the next
// start for a core that is loaded. No network and no windows here: the Cores page
// (core_shelf.h) downloads, and calls these in a thread of its own.
//
// What the user-data cores folder (`<program>/cores`) can hold:
//   <id>/            an installed core (core.json, its file, COPYING.txt, SOURCE.txt, licenses/)
//   <id>.prev/       the revision before, for Roll back
//   <id>.new/        an unpack not finished (removed at the next start)
//   <id>.staged/     an update of a core that was loaded, put in place at the next start
//   <id>.remove      remove this core at the next start
//   <id>.disabled    ignore copies packaged with the program, even after an upgrade
//   <id>.rollback    roll this core back at the next start
//   <id>.loading     the core was being started; still there at a start, it crashed doing so
//   .tmp/            downloads not finished
//   .lock            held while anything here changes

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include "core_manifest.h"

namespace Home::Cores {

/// What index.json's format is; a newer one is refused.
inline constexpr int IndexFormat = 1;

/// One platform's download of a core's release.
struct Asset {
    QString url;
    qint64 size{};          ///< The zip's bytes
    qint64 unpacked_size{}; ///< What it unpacks to
    QString sha256;         ///< The zip's, lower-case hex
    QString max_glibc;      ///< Linux: the newest glibc symbol its files need
};

/// One revision of a core, as the index lists it.
struct Release {
    int revision{};
    QString upstream_version; ///< The emulator's own version, "2.3"
    int api_version{};
    QString min_program; ///< The oldest Furoshiki that runs it, "0.7.0"
    QString source_commit, source_tag, notes;
    QHash<QString, Asset> platforms; ///< By platform: "windows-x64", "linux-x64", "android-arm64"
};

/// One core of the index.
struct IndexCore {
    QString id, console, kind, name, system, short_name, licence, source_url, runs_on, saves_note,
        script_index_url;
    QStringList file_types, unique_file_types;
    QList<Release> releases; ///< Newest first
};

/// Reads index.json. False, with `error` for the user, when it is not one or is of a newer
/// format ("Update Furoshiki to see newer cores.").
[[nodiscard]] bool ParseIndex(const QByteArray& text, QList<IndexCore>& cores, QString& error);

/// `base`'s cores with `extra`'s: a core both name is `extra`'s.
[[nodiscard]] QList<IndexCore> MergeIndexes(const QList<IndexCore>& base, const QList<IndexCore>& extra);

/// This build's platform as the index names it: "windows-x64" or "linux-x64".
[[nodiscard]] QString Platform();

/// Whether program version `have` is `need` or newer ("0.7.12" against "0.7.0"). A build that is
/// no release ("dev") is newer than every version.
[[nodiscard]] bool ProgramAtLeast(const QString& have, const QString& need);

/// Core compatibility is independent of app update ordering.
[[nodiscard]] bool SupportsCore(const QString& program, const QString& minimum);

/// The release of `core` to install here: the newest whose interface version is this program's,
/// with a download for `platform`, that `program` runs. None (`release` null) when there is none;
/// `needs_program` then says which Furoshiki the newest one for this platform needs, if one
/// needs a newer program.
struct Pick {
    const Release* release{};
    const Asset* asset{};
    QString needs_program;
};
[[nodiscard]] Pick PickRelease(const IndexCore& core, const QString& platform, int api_version, const QString& program);

/// The SHA-256 of a file, lower-case hex; empty when it cannot be read.
[[nodiscard]] QString Sha256Of(const QString& file);

/// The file a core of id `id` has in its folder on this platform: reader_core_<id>.dll or .so.
[[nodiscard]] QString CoreFileName(const QString& id);

/// Whether `id` is a safe core identifier that can name a subfolder under `cores/`.
[[nodiscard]] bool UsableId(const QString& id);

/// Unpacks the zip `zip` into the new folder `into`, refusing an entry whose path is absolute,
/// has a drive letter or "..", is a link, or lands outside `into`, and stopping past `cap` bytes
/// unpacked. A zip whose files are all inside one folder is unpacked without it. False, with
/// `error` for the user, and `into` removed, when it fails.
[[nodiscard]] bool SafeUnpack(const QString& zip, const QString& into, qint64 cap, QString& error);

struct Installed;

/// Reads the core.json in a core's zip without unpacking it (at its top, or in the one folder
/// everything is in). False, with `error` for the user, when there is none.
[[nodiscard]] bool PeekZip(const QString& zip, Installed& out, QString& error);

/// What a core's folder says of itself, beyond core.json's common fields.
struct Installed {
    QString id;
    CoreManifest manifest;
    int revision{};          ///< 0: none said (a core installed before there were revisions)
    QString min_program;     ///< The oldest Furoshiki that runs it
    QString licence;         ///< "GPL-3.0"
    QString source_commit;   ///< The commit it was built from
    QString source_url;      ///< Where its source is
    bool local{};            ///< Installed from a file, not from the index
};

/// Reads `folder/core.json` and checks that the folder is a core of this program: its interface
/// version, and its file there. `want_id`, when given, must be its id. False, with `error` for
/// the user.
[[nodiscard]] bool CheckCoreFolder(const QString& folder, const QString& want_id, int api_version, Installed& out,
                                   QString& error);

/// Reads core.json's text with its extra fields; false when it is no core.json.
[[nodiscard]] bool ParseInstalled(const QByteArray& text, Installed& out, QString& error);

/// Whether `folder` holds the core `id` whole: a core.json that names it, and its library.
[[nodiscard]] bool HoldsCore(const QString& folder, const QString& id);

/// Marks the core in `folder` as installed from a file (core.json's "source": "local").
void MarkLocal(const QString& folder);

/// Puts `<cores>/<id>.new` in place as `<cores>/<id>`, the one before kept as `<id>.prev`. A core
/// that is `loaded` cannot be swapped now: it becomes `<id>.staged`, put in place at the next
/// start (ApplyPending); `staged` says so. False, with `error`, when a folder cannot be moved.
[[nodiscard]] bool Place(const QString& cores, const QString& id, bool loaded, bool& staged, QString& error);

/// Removes the user-data copy of a core (its revision before too); a loaded one at the next start.
/// `<id>.remove` marks the removal until it is done, so that one stopped half way is finished.
[[nodiscard]] bool Remove(const QString& cores, const QString& id, bool loaded, bool& later, QString& error);

/// Puts the revision before back (`<id>.prev` becomes `<id>`, the current one dropped); a loaded
/// core at the next start.
[[nodiscard]] bool RollBack(const QString& cores, const QString& id, bool loaded, bool& later, QString& error);

/// What waits for the next start for one core: "update", "remove", "rollback" or empty.
[[nodiscard]] QString PendingOf(const QString& cores, const QString& id);

/// Whether the folder has a revision before for Roll back, and which (0 when unknown).
[[nodiscard]] bool HasPrevious(const QString& cores, const QString& id, int* revision = nullptr);

/// Applies what waits for this start (staged updates, removals, roll backs), puts the revision
/// before back where an update or a roll back stopped between its renames, and clears what an
/// install left unfinished. Called before any core is found or loaded, by the one Furoshiki
/// running. Returns a line a change, for the log. The rules are the folder examples in
/// shared/cores/tests/install_examples.json, which Android's installer follows too.
[[nodiscard]] QStringList ApplyPending(const QString& cores);

/// The crash mark around a core's start (`<cores>/<id>.loading`): written before the core is
/// loaded and started, removed once it has started.
void MarkLoading(const QString& cores, const QString& id, bool on);
/// Whether a core was being started when the program stopped last.
[[nodiscard]] bool CrashedLoading(const QString& cores, const QString& id);

/// Free bytes where `folder` is (or would be made).
[[nodiscard]] qint64 FreeSpace(const QString& folder);

/// A core's licence files: COPYING.txt and everything under licenses/, for Settings › About.
struct LicenceFile {
    QString core;  ///< The core's id
    QString title; ///< "PCSX2: COPYING.txt"
    QString path;
};
[[nodiscard]] QList<LicenceFile> LicenceFiles(const QString& cores);

} // namespace Home::Cores
