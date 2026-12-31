// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <vector>
#include <QElapsedTimer>
#include <QHash>
#include "reader/desktop/earlier_search.h"
#include "reader/lookup/earlier_lines.h"

namespace ReaderApp {

namespace {
std::u16string_view View(const QString& text) {
    return {reinterpret_cast<const char16_t*>(text.utf16()), static_cast<std::size_t>(text.size())};
}
} // namespace

qint64 FindEarlierLines(ReaderDatabase& database, DictionaryLookup& lookup, const EarlierSearch& search) {
    using ReaderLookup::EarlierLines;
    QElapsedTimer since;
    since.start();
    const auto over = [&] { return since.elapsed() >= EarlierLines::TimeLimitMs || (search.stopped && search.stopped()); };
    EarlierLines wanted(View(search.expression), View(search.reading), View(search.shown));
    QStringList parts;
    for (const std::u16string& stem : wanted.Stems()) {
        parts.append(QString::fromStdU16String(stem));
    }
    const ReaderLookup::Tokenizer* tokenizer = ReaderLookup::Tokenizer::BuiltIn();
    QHash<QString, QString> titles;
    qint64 read = 0;
    for (qint64 before = -1; !wanted.Full() && !over();) {
        const ReaderDatabase::LinesPage page = database.LinesWithAny(parts, before, EarlierLines::PageLines);
        read += EarlierLines::PageLines;
        for (const BacklogEntry& entry : page.lines) {
            if (wanted.Full() || over()) {
                return read;
            }
            const QString& text = entry.line.text;
            if (!wanted.Worth(View(text)) || (tokenizer != nullptr && !wanted.Begins(View(text), tokenizer->Read(View(text))))) {
                continue;
            }
            std::vector<ReaderLookup::LinePlace> words;
            for (const LineWord& word : lookup.LineWords(text, 0, search.names_of ? search.names_of(entry.game) : entry.game)) {
                words.push_back({word.first, word.last, word.head.expression.toStdU16String()});
            }
            const auto place = wanted.Take(View(text), words);
            if (!place) {
                continue;
            }
            auto title = titles.constFind(entry.game);
            if (title == titles.constEnd()) {
                const QString name = database.GameTitle(entry.game);
                title = titles.insert(entry.game, name.isEmpty() ? entry.game : name);
            }
            const ReaderLookup::LineExcerpt cut = ReaderLookup::Excerpt(View(text), place->first, place->last);
            search.found({entry.id, entry.game, *title, entry.line.speaker, entry.line.timestamp, QString::fromStdU16String(cut.before),
                          QString::fromStdU16String(cut.word), QString::fromStdU16String(cut.after)});
        }
        if (page.next < 0) {
            break;
        }
        before = page.next;
    }
    return read;
}

} // namespace ReaderApp
