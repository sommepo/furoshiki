// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/qt/card_sample.h"

#include <exception>
#include <optional>
#include "reader/qt/host.h"
#include "reader/desktop/dictionary.h"
#include "reader/desktop/japanese_text.h"
#include "reader/desktop/reader_database.h"
#include "reader/qt/reader_session.h"

namespace ReaderUi {

namespace {

using ReaderApp::LineWord;
using ReaderApp::LookupResult;

constexpr int LinesRead = 60;  ///< Of the backlog at a time
constexpr int LinesTried = 25; ///< Of those, how many are divided into words

/// The names that the card's files would have. They are only shown, never sent.
void NameFiles(ReaderApp::CardContext& card) {
    card.screenshot_name = QStringLiteral("picture.webp");
    card.audio_name = QStringLiteral("line.ogg");
    card.word_audio_name = QStringLiteral("word.mp3");
}

CardSample OwnLine() {
    CardSample out;
    out.card.line.text = QStringLiteral("明日は雨が降るらしい。");
    out.card.word_first = 5;
    out.card.word_last = 6;
    const QString expression = QStringLiteral("降る");
    try {
        for (const LookupResult& found : ReaderSession::Instance().Lookup().Lookup(expression)) {
            if (found.expression == expression) {
                out.card.word = found;
                break;
            }
        }
    } catch (const std::exception& error) {
        LOG_WARNING(Frontend, "[Reader] The preview's word: {}", error.what());
    }
    if (!out.card.word) {
        LookupResult word;
        word.expression = word.matched_text = expression;
        word.reading = QStringLiteral("ふる");
        ReaderApp::TermEntry entry;
        entry.dictionary = QStringLiteral("Dictionary");
        entry.expression = word.expression;
        entry.reading = word.reading;
        entry.glossary_json = QStringLiteral("[\"to fall (of rain or snow)\"]");
        word.entries.append(entry);
        out.card.word = word;
    }
    return out;
}

bool HasKanji(const QString& text) {
    for (const QChar c : text) {
        if (ReaderApp::JapaneseText::IsKanji(c.unicode())) {
            return true;
        }
    }
    return false;
}

} // namespace

CardSample FindCardSample(qint64 before) {
    ReaderSession& session = ReaderSession::Instance();
    std::optional<CardSample> any;
    try {
        int tried = 0;
        for (const ReaderApp::BacklogEntry& entry : session.Database().LatestLines(LinesRead, before)) {
            if (entry.line.IsChoice() || entry.line.IsMenu() || entry.line.text.size() < 4) {
                continue;
            }
            if (++tried > LinesTried) {
                break;
            }
            for (const LineWord& word : session.Lookup().LineWords(entry.line.text, 0, entry.game)) {
                if (word.head.expression.isEmpty()) {
                    continue;
                }
                const bool looked_up = session.Database().Lookups(word.head.expression, word.head.reading).count > 0;
                if (!looked_up && (any || word.last == word.first || !HasKanji(word.head.expression))) {
                    continue;
                }
                CardSample out;
                out.card.line = entry.line;
                out.card.word = word.head;
                out.card.word_first = word.first;
                out.card.word_last = word.last;
                out.card.game_title = session.Database().GameTitle(entry.game);
                out.game = entry.game;
                out.line = entry.id;
                for (const ReaderApp::BacklogEntry& earlier : session.Database().RecentLines(entry.game, 2, entry.id)) {
                    out.card.before.prepend(earlier.line.text);
                }
                if (looked_up) {
                    NameFiles(out.card);
                    return out;
                }
                any = out;
            }
        }
    } catch (const std::exception& error) {
        LOG_WARNING(Frontend, "[Reader] No line for the card preview: {}", error.what());
    }
    CardSample out = any ? *any : OwnLine();
    NameFiles(out.card);
    return out;
}

} // namespace ReaderUi
