// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Furoshiki starting itself again (the Cores page's Restart). The new program is told which
// process it follows: Windows neither replaces nor removes a core's file while a process has it
// loaded, and the old program has its cores loaded until its very end.

#pragma once

#include <QString>
#include <QStringList>
#ifdef _WIN32
#include <windows.h>
#endif

namespace Home::Restart {

inline const QString After = QStringLiteral("--after"); ///< Then the process that is ending

/// What the program starts itself again with: `raw`, what it was started with, but for what is
/// done once (a game to play, a script, a pairing link), and the process to wait for.
[[nodiscard]] inline QStringList Arguments(const QStringList& raw, qint64 process) {
    QStringList out;
    for (qsizetype i = 0; i < raw.size(); ++i) {
        const QString& arg = raw[i];
        if (arg == QStringLiteral("--play") || arg == QStringLiteral("--lines") || arg == After ||
#ifndef READER_NO_SAVE_SYNC
            arg == QStringLiteral("--pair") ||
#endif
            arg == QStringLiteral("--script")) {
            ++i;
            continue;
        }
#ifndef READER_NO_SAVE_SYNC
        if (arg.trimmed().startsWith(QStringLiteral("readersync:"), Qt::CaseInsensitive)) {
            continue;
        }
#endif
        out.append(arg);
    }
    out << After << QString::number(process);
    return out;
}

/// Waits until the process that `arguments` say this one follows has ended, 10 seconds at most.
/// Only on Windows: elsewhere a file in use can be replaced and removed.
inline void WaitForFormer(const QStringList& arguments) {
#ifdef _WIN32
    const qsizetype at = arguments.indexOf(After);
    const DWORD process = at >= 0 ? arguments.value(at + 1).toULong() : 0;
    if (process == 0) {
        return;
    }
    if (const HANDLE former = OpenProcess(SYNCHRONIZE, FALSE, process)) {
        if (WaitForSingleObject(former, 10000) != WAIT_OBJECT_0) {
            qWarning("restart: the former Furoshiki (process %lu) is still there after 10 s", process);
        }
        CloseHandle(former);
    }
#else
    Q_UNUSED(arguments);
#endif
}

} // namespace Home::Restart
