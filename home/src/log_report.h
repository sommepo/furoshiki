// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Builds a shareable diagnostic log report (Settings › Sync & About › Share log) containing
// version and system info plus program/furoshiki.log and reader-home.old.log. Redacts stored
// passwords, tokens, keys, configured service hostnames (save sync, OCR), and the local home
// directory path (which contains the OS account name on Windows). Mirrors Android's LogReport.kt.

#include <QSet>
#include <QString>

namespace Home::LogReport {

/// The whole report as text.
[[nodiscard]] QString Build();

/**
 * Writes the report to the Downloads folder (falling back to Desktop, then the home directory)
 * as furoshiki-log-<date>-<time>.txt and returns its path, or an empty string on failure.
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

/// The text with a line that keeps coming (the same words after the time) kept `keep` times,
/// the last ones: a note stands where the first earlier one was, and the end lists how many
/// of each were left out.
[[nodiscard]] QString Folded(const QString& text, int keep = 5);

} // namespace Home::LogReport
