// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <exception>
#include <utility>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QPointer>
#include <QThreadPool>
#include "reader/qt/host.h"
#include "reader/qt/new_word_lines.h"
#include "reader/qt/reader_session.h"

namespace ReaderUi::NewWordLines {

namespace {

/// How many lines are judged before what was found is handed over.
constexpr qsizetype LinesAtOnce = 50;

} // namespace

bool CanBeFound(LookupFlow& lookups, const QString& game) {
    return lookups.DeckCheckFor(game).SetUp(); // the dictionaries are asked for by the search: they may have to be waited for
}

Stop Find(QObject* owner, LookupFlow& lookups, const QString& game,
          std::function<QList<ReaderApp::BacklogEntry>()> lines, std::function<void(const Batch&)> callback) {
    auto& session = ReaderSession::Instance();
    const Stop stop = std::make_shared<std::atomic<bool>>(false);
    QObject::connect(owner, &QObject::destroyed, [stop] { *stop = true; });
    QThreadPool::globalInstance()->start([stop, owner = QPointer<QObject>(owner), check = lookups.DeckCheckFor(game),
                                          rule = LookupFlow::NewWordRule::Now(), lookup = &session.Lookup(),
                                          names = session.NamesKeyOf(game), lines = std::move(lines),
                                          callback = std::move(callback)] {
        const auto hand_over = [&](const Batch& batch) {
            QMetaObject::invokeMethod(
                qApp,
                [stop, owner, callback, batch] {
                    if (owner && !*stop) {
                        callback(batch);
                    }
                },
                Qt::QueuedConnection);
        };
        Batch batch;
        batch.judged = check.Ready();
        QElapsedTimer took;
        took.start();
        qsizetype words = 0;
        QList<ReaderApp::BacklogEntry> entries;
        try {
            if (batch.judged) {
                entries = lines();
            }
            for (qsizetype i = 0; i < entries.size() && !*stop; ++i) {
                const ReaderApp::BacklogEntry& entry = entries.at(i);
                if (!entry.line.IsChoice() && !entry.line.IsMenu()) {
                    ReaderApp::PresentedLine presented;
                    presented.line = entry.line;
                    presented.backlog_id = entry.id;
                    presented.game = entry.game;
                    NewWords::Line line{entry.id, {}};
                    for (const ReaderApp::LineWord& word : lookup->LineWords(entry.line.text, 0, names)) {
                        ++words;
                        if (LookupFlow::Judge(presented, word.head, word.first, word.last, rule, check).is_new) {
                            line.words.push_back({word.first, word.last,
                                                  ReaderApp::ReaderSettings::IgnoredWord(word.head.expression, word.head.reading).toStdString()});
                        }
                    }
                    if (!line.words.empty()) {
                        batch.entries.append(entry);
                        batch.words.push_back(std::move(line));
                    }
                }
                if ((i + 1) % LinesAtOnce == 0 && i + 1 < entries.size() && !batch.entries.isEmpty()) {
                    hand_over(batch);
                    batch.entries.clear();
                    batch.words.clear();
                }
            }
        } catch (const std::exception& error) {
            LOG_WARNING(Frontend, "[Reader] Lines with a new word: {}", error.what());
        }
        if (entries.size() > 1) {
            LOG_INFO(Frontend, "[Reader] New words: {} lines, {} words judged in {} ms", entries.size(), words, took.elapsed());
        }
        batch.last = true;
        hand_over(batch);
    });
    return stop;
}

QString WordOf(const std::string& key) {
    return QString::fromStdString(key).section(u'\t', 0, 0);
}

void Ignore(const std::string& key) {
    const QString word = QString::fromStdString(key);
    ReaderSession::Instance().Settings().SetIgnored(word.section(u'\t', 0, 0), word.section(u'\t', 1), true);
}

} // namespace ReaderUi::NewWordLines
