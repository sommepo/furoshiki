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

/// The text with the home folder `home` written "~", with either kind of slash.
[[nodiscard]] QString HideHome(QString text, const QString& home);

} // namespace Home::LogReport
