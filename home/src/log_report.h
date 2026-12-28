// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Builds a shareable diagnostic log report (Settings › About › Share log) containing version,
// system and display info plus program/furoshiki.log and reader-home.old.log. Redacts stored
// passwords, tokens, keys, configured service hostnames (save sync, OCR), and the local home
// directory path (which contains the OS account name on Windows). Mirrors Android's LogReport.kt.

#include <functional>
#include <set>
#include <string>
#include <QList>
#include <QSet>
#include <QSize>
#include <QString>

class QObject;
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

/// What the program keeps that may be a secret: from its settings, and from the settings files in
/// its folders.
[[nodiscard]] std::set<std::string> KeptSecrets();

/// The report's lines about the displays, one each.
[[nodiscard]] QString DisplayLines(const QList<Display>& displays);

/// The whole report as text; `window` is the program's window, or null.
[[nodiscard]] QString Build(const QWindow* window = nullptr);
/// The part about the computer, which is asked for on the main thread.
[[nodiscard]] QString About(const QWindow* window);

/**
 * Writes the report to the Downloads folder (falling back to Desktop, then the home directory)
 * as furoshiki-log-<date>-<time>.txt and returns its path, or an empty string on failure.
 */
[[nodiscard]] QString Write(const QWindow* window = nullptr);
/// Write, the logs read and searched beside the window's thread; the path is handed to `done` on it.
void WriteAside(const QWindow* window, QObject* owner, std::function<void(const QString& path)> done);

/// The text with the home folder `home` written "~", with either kind of slash.
[[nodiscard]] QString HideHome(QString text, const QString& home);

} // namespace Home::LogReport
