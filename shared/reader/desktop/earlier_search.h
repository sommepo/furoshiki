// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QString>
#include "reader/desktop/dictionary.h"
#include "reader/desktop/reader_database.h"

namespace ReaderApp {

/// A line read before that has the word looked up, as the popup lists it.
struct EarlierLine {
    qint64 id{};
    QString game;
    /// The game's name as the games table has it, else its ID.
    QString title;
    QString speaker;
    qint64 timestamp{};
    /// The line in one row, cut to what is near the word (ReaderLookup::Excerpt).
    QString before, word, after;
};

struct EarlierSearch {
    QString expression;
    QString reading;
    /// The line the popup stands over.
    QString shown;
    /// Whose names dictionaries a game's lines are divided with (ReaderSession::NamesKeyOf).
    std::function<QString(const QString& game)> names_of;
    /// Asked between lines: true ends the search.
    std::function<bool()> stopped;
    /// Called with each line as it is found, newest first.
    std::function<void(const EarlierLine&)> found;
};

/**
 * Looks through the lines of every game, newest first, for those that have the word
 * (ReaderLookup::EarlierLines says which and how many). It takes from a few milliseconds to
 * EarlierLines::TimeLimitMs: for a thread of its own. The database is read a page at a time, so
 * that others who ask it something meanwhile wait for one page at most. Returns how many lines
 * were read.
 */
qint64 FindEarlierLines(ReaderDatabase& database, DictionaryLookup& lookup, const EarlierSearch& search);

} // namespace ReaderApp
