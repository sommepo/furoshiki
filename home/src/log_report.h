// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Builds a shareable diagnostic log report (Settings › About › Share log) containing version,
// system and display info plus program/furoshiki.log and reader-home.old.log. Redacts stored
// passwords, tokens, keys, configured service hostnames (save sync, OCR), and the local home
// directory path (which contains the OS account name on Windows). Mirrors Android's LogReport.kt.

#include <QList>
#include <QSet>
#include <QSize>
#include <QString>

class QWindow;

namespace Home::LogReport {

/// One of the computer's displays, as the report says it. A size in real pixels.
struct Display {
    QSize size;      ///< The resolution in use
    QSize native;    ///< The display's own resolution; empty where the system does not say
    double scale{1}; ///< The scaling in use (1.5 is 150%)
    double rate{};   ///< Hz; 0 where not known
    bool window{};   ///< The program's window is on it
};

/// The report's lines about the displays, one each.
[[nodiscard]] QString DisplayLines(const QList<Display>& displays);

/// The whole report as text; `window` is the program's window, or null.
[[nodiscard]] QString Build(const QWindow* window = nullptr);

/**
 * Writes the report to the Downloads folder (falling back to Desktop, then the home directory)
 * as furoshiki-log-<date>-<time>.txt and returns its path, or an empty string on failure.
 */
[[nodiscard]] QString Write(const QWindow* window = nullptr);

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
