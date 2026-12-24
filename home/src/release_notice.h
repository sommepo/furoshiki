// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QByteArray>
#include <QObject>
#include <QString>

/**
 * The published program's look for a newer release on GitHub, at most once a day and only at the
 * library (Android's Updater does the same). It says that one is out and opens its page; the
 * program is not replaced here, as it may have come from Scoop or lie in a folder of the user's.
 */
namespace Home::ReleaseNotice {

struct Release {
    QString version; ///< "0.7.2"; empty: none
    QString page;    ///< Its page on GitHub
    [[nodiscard]] bool IsNone() const {
        return version.isEmpty();
    }
};

/// The release in GitHub's answer to releases/latest, or none: a draft, a pre-release, one that is
/// not the program's (a core's), or one without a package whose name ends in `package`.
[[nodiscard]] Release Read(const QByteArray& json, const QString& package);
/// The end of this system's package's name ("-windows.zip", "-linux.tar.gz").
[[nodiscard]] QString Package();
/// Whether the once-a-day look is due: a day after the last answer, an hour after the last try.
/// Times are ms since 1970; a clock set back counts as due.
[[nodiscard]] bool Due(qint64 now, qint64 checked, qint64 tried);

/// Whether this program is a release: another build is never told of one.
[[nodiscard]] bool IsRelease();
/// The release found last, if it is newer than this program. A build that is no release has none.
[[nodiscard]] Release Newer();
/// Whether the user was told of `release` before; asking marks it.
[[nodiscard]] bool TellOnce(const Release& release);
/// Asks GitHub now, or, with `only_if_due`, when the daily look is due. `done` gets the newer
/// release, if any, and what went wrong; it is not called for a look that is not due.
void Check(QObject* context, bool only_if_due, std::function<void(const Release& newer, const QString& error)> done);

} // namespace Home::ReleaseNotice
