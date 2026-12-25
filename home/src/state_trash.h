// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QFile>
#include <QList>
#include <QString>

namespace Home {

/// A save state and what belongs to it alone. A game's own saves are never among them.
struct StateFiles {
    QString state;
    QString picture;
    QString note; ///< The resume state's note, which marks the game as resuming; empty for a slot
};

/// Where a deleted file goes, as the system calls it.
[[nodiscard]] inline QString TrashName() {
#ifdef _WIN32
    return QStringLiteral("Recycle Bin");
#else
    return QStringLiteral("trash");
#endif
}

/// Puts one file in the system's trash; false where there is none for its drive, and the file stays.
[[nodiscard]] inline bool MoveToTrash(const QString& file) {
    return QFile::moveToTrash(file);
}

/// Removes each state with `remove`, its picture with it. A state that could not be removed keeps
/// its picture and its note, as both are still true of it, and is returned.
[[nodiscard]] inline QList<StateFiles> RemoveStates(const QList<StateFiles>& states,
                                                    const std::function<bool(const QString&)>& remove) {
    QList<StateFiles> kept;
    for (const StateFiles& one : states) {
        if (QFile::exists(one.state) && (!remove(one.state) || QFile::exists(one.state))) {
            kept.append(one);
            continue;
        }
        if (!one.picture.isEmpty() && QFile::exists(one.picture) && !remove(one.picture)) {
            QFile::remove(one.picture); // of no use without its state
        }
        if (!one.note.isEmpty() && QFile::exists(one.note) && !remove(one.note)) {
            QFile::remove(one.note);
        }
    }
    return kept;
}

} // namespace Home
