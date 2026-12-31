// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Saves what was read in one session as a reading log, the page that shared/backlog/picture_scroll.h
// writes: from the backlog while the game runs, and from the game's page after it was quit.

#include <functional>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include "reader/qt/reader_media.h"
#include "reader/qt/reader_session.h"

namespace Home::ReadingLog {

/// One run of a game: its lines are read from the database, its pictures and voices from the files
/// kept until the next game starts.
struct Session {
    QString game; ///< Its key in the reading database
    QString title;
    qint64 first{-1}; ///< The first line read in it
    ReaderUi::MediaCapture::Kept kept;
    QHash<qint64, QList<ReaderUi::ReaderSession::LookedUp>> looked_up;
};
/// The run of the game that is playing, or of the one quit last until another starts; `first` is -1
/// where nothing was read in it.
[[nodiscard]] Session OfRun();

struct Saved {
    QString path;     ///< Empty where nothing was saved
    bool no_lines{};
};
/// What a message says of it.
[[nodiscard]] QString Said(const Saved& saved);

/// Shows a list of choices and tells which was picked, -1 for none.
using Asker = std::function<void(const QString& title, const QStringList& choices, std::function<void(int)> picked)>;
/// Goes on with `then` once the colours are chosen: at once where they were before. Closing the
/// question ends it there.
void WithColours(const Asker& ask, std::function<void()> then);

/// Saves the page on a thread of its own, in the colours chosen. The callback comes on the main
/// thread, and not at all once `owner` is gone.
void Save(QObject* owner, Session session, std::function<void(const Saved&)> callback);

/// Whether any were saved, and their list opened in the browser (saved_pages.h).
[[nodiscard]] bool Any();
bool OpenList();

} // namespace Home::ReadingLog
