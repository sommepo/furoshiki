// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QByteArray>
#include <QObject>
#include <QString>

/**
 * Self-updater fetching newer builds from a configured Files server (Downloads page,
 * services.h "files"). Compares the current executable's SHA-256 against the remote index; when
 * a newer build is available, downloads it alongside the executable, verifies its SHA-256, and
 * swaps it into place (renaming the running binary aside on Windows) for the next launch.
 * Updates only the main executable (cores update separately). Dev builds only.
 */
namespace Home::Updater {

/// The index's entry this program is: the Windows program's, or the Linux one's.
[[nodiscard]] QString EntryId();

struct Offer {
    QString url;     ///< Where the build is, whole
    QString sha256;
    QString version; ///< As the index says it, may be empty
    QString changes; ///< The first of what changed, may be empty
    [[nodiscard]] bool IsNone() const {
        return url.isEmpty();
    }
};
/// Parses entry `id` from `index_json` at base URL `files` into an Offer. Returns an empty Offer
/// if missing, if its SHA-256 matches `own`, or if its timestamp is older than `own_written`
/// (ms since Unix epoch; 0 if unknown) so updates never downgrade to an older build.
[[nodiscard]] Offer Read(const QByteArray& index_json, const QString& files, const QString& id, const QString& own,
                         qint64 own_written = 0);
/// The SHA-256 of a file, in small hexadecimal; empty when it cannot be read.
[[nodiscard]] QString Sha256(const QString& file);

/// Asks the Files page whether it has another build of this program.
void Check(QObject* context, const QString& files, std::function<void(const Offer&, const QString& error)> done);
/// Takes `offer`: `done` gets nothing when the new program is in place, else what went wrong.
void Take(QObject* context, const Offer& offer, std::function<void(const QString& error)> done);

} // namespace Home::Updater
