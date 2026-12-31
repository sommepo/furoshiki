// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reading_log.h"

#include <limits>
#include <string>
#include <vector>
#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QThreadPool>
#include "backlog/backlog_export.h"
#include "backlog/picture_scroll.h"
#include "downloads.h"
#include "saved_pages.h"

namespace Home::ReadingLog {
namespace {

using ReaderApp::ReaderSettings;

/// The colours chosen; paper until they were.
PictureScroll::Colours Look() {
    return ReaderUi::ReaderSession::Instance().Settings().ScrollColours() == QStringLiteral("dark") ? PictureScroll::DarkColours()
                                                                                                   : PictureScroll::PaperColours();
}

std::string Bytes(const QString& name) {
    QFile file(name);
    return !name.isEmpty() && file.open(QIODevice::ReadOnly) ? file.readAll().toStdString() : std::string();
}

/// Reads every line, picture and voice of the session.
Saved Write(ReaderApp::ReaderDatabase& database, const Session& session, const PictureScroll::Colours& look) {
    std::vector<PictureScroll::Line> lines;
    for (const ReaderApp::BacklogEntry& entry : database.LinesAfter(session.game, session.first - 1, std::numeric_limits<int>::max())) {
        PictureScroll::Line line{entry.line.source_id.toStdString(), entry.line.speaker.toStdString(), entry.line.text.toStdU16String(),
                                 entry.line.IsChoice(), {}, Bytes(session.kept.scenes.value(entry.id)), Bytes(session.kept.voices.value(entry.id))};
        for (const auto& word : session.looked_up.value(entry.id)) {
            line.words.push_back({word.first, word.last, word.expression.toStdString(), word.reading.toStdString()});
        }
        lines.push_back(std::move(line));
    }
    if (lines.empty()) {
        return {{}, true};
    }
    const QDate today = QDate::currentDate();
    const std::string name = (session.title.isEmpty() ? session.game : session.title).toStdString();
    const std::string out = PictureScroll::Html(name, {today.year(), today.month(), today.day()}, look, std::move(lines),
                                                Bytes(QStringLiteral(":/fonts/ZenOldMincho-Regular.ttf")));
    return {SaveIn(SavedPages::LogFolder(),
                   QString::fromStdString(BacklogExport::FileName(name)) + QStringLiteral(" reading log ") + today.toString(Qt::ISODate),
                   {{QStringLiteral(".html"), QByteArray::fromStdString(out)}}),
            false};
}

} // namespace

Session OfRun() {
    const auto& session = ReaderUi::ReaderSession::Instance();
    Session out{session.RunOf(), session.GameTitle(), session.FirstLineOfRun(), {}, session.LookedUpWords()};
    if (const ReaderUi::MediaCapture* const media = session.KeptMedia()) {
        out.kept = media->KeptFiles();
    }
    return out;
}

QString Said(const Saved& saved) {
    return saved.no_lines         ? QStringLiteral("No lines in this session")
           : saved.path.isEmpty() ? QStringLiteral("Couldn't save reading log. Check that the Furoshiki folder is writable")
                                  : QStringLiteral("Reading log saved to the Furoshiki folder");
}

void WithColours(const Asker& ask, std::function<void()> then) {
    if (ReaderUi::ReaderSession::Instance().Settings().ScrollColours() != QStringLiteral("ask")) {
        then();
        return;
    }
    ask(QStringLiteral("Reading log background"), {QStringLiteral("Light"), QStringLiteral("Dark")}, [then = std::move(then)](int index) {
        if (index >= 0) {
            ReaderUi::ReaderSession::Instance().Settings().SetValue(ReaderSettings::KeyScrollColours,
                                                                    index == 0 ? QStringLiteral("paper") : QStringLiteral("dark"));
            then();
        }
    });
}

void Save(QObject* owner, Session session, std::function<void(const Saved&)> callback) {
    QThreadPool::globalInstance()->start([owner = QPointer(owner), database = &ReaderUi::ReaderSession::Instance().Database(), look = Look(),
                                          session = std::move(session), callback = std::move(callback)] {
        Saved saved;
        try {
            saved = Write(*database, session, look);
        } catch (...) {
        }
        QMetaObject::invokeMethod(
            qApp,
            [owner, callback, saved] {
                if (owner) {
                    callback(saved);
                }
            },
            Qt::QueuedConnection);
    });
}

bool Any() {
    return !QDir(SavedPages::LogFolder()).isEmpty(QDir::Files);
}

bool OpenList() {
    const PictureScroll::Colours look = Look();
    return SavedPages::OpenLogs(
        {QString::fromStdString(look.paper), QString::fromStdString(look.ink), QString::fromStdString(look.dim), QString::fromStdString(look.accent)});
}

} // namespace Home::ReadingLog
