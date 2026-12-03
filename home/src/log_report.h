// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The log a user sends with a bug report (Settings › Sync & About › Share log): the program's
// version and the computer, then program/furoshiki.log (this run) and reader-home.old.log (the
// run before), without the passwords, tokens and keys the program keeps, the hosts of the
// addresses it keeps (a save sync service, an OCR service) and the user's home folder's name
// (which on Windows is the account's). Furoshiki for Android
// makes the same report (android/app/.../LogReport.kt).

#include <QSet>
#include <QString>

namespace Home::LogReport {

/// The whole report as text.
[[nodiscard]] QString Build();

/**
 * Writes the report to the user's Downloads folder (else the desktop, else their home folder)
 * as furoshiki-log-<date>-<time>.txt and returns its path; empty when it could not be written.
 */
[[nodiscard]] QString Write();

/// The values kept under a name like a password's, a token's or a key's in an INI-like list of
/// names and values, or in JSON text, and the hosts of what is kept under a name like an address's.
[[nodiscard]] QSet<QString> SecretsIn(const QString& text);

/// The text without `secrets` and without what reads as a password, a token or a key in it.
[[nodiscard]] QString Redact(QString text, const QSet<QString>& secrets);

/// The text with the home folder `home` written "~", with either kind of slash.
[[nodiscard]] QString HideHome(QString text, const QString& home);

/// The last `count` lines of the text, with a line saying how many were left out before them.
[[nodiscard]] QString LastLines(const QString& text, int count);

} // namespace Home::LogReport
