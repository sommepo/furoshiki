// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <QHash>
#include "pad_shortcuts.h"

namespace Home::PadShortcuts {

QStringList Rows() {
    return {QStringLiteral("furoshiki_read"),       QStringLiteral("reader_backlog"),      QStringLiteral("reader_pause_stats"),
            QStringLiteral("reader_pause_game"),    QStringLiteral("furoshiki_text_panel"), QStringLiteral("reader_menu"),
            QStringLiteral("reader_sentence_card"), QStringLiteral("furoshiki_ocr_read")};
}

QString Conflict(const QString& input) {
    // As PollPads has them while reading with the d-pad and in the popup (main_window.cpp).
    static const QHash<QString, QString> uses{
        {QStringLiteral("up"), QStringLiteral("moves between words in Lookup mode")},
        {QStringLiteral("down"), QStringLiteral("moves between words in Lookup mode")},
        {QStringLiteral("left"), QStringLiteral("moves between words in Lookup mode")},
        {QStringLiteral("right"), QStringLiteral("moves between words in Lookup mode")},
        {QStringLiteral("l1"), QStringLiteral("jumps to the next new word in Lookup mode")},
        {QStringLiteral("r1"), QStringLiteral("jumps to the next new word in Lookup mode")},
        {QStringLiteral("north"), QStringLiteral("creates a card in Lookup mode")},
        {QStringLiteral("west"), QStringLiteral("creates a card with audio in Lookup mode")},
        {QStringLiteral("east"), QStringLiteral("expands or collapses \"more\" in Lookup mode")},
        {QStringLiteral("south"), QStringLiteral("advances the game in Lookup mode")},
        {QStringLiteral("start"), QStringLiteral("is the game's Start button")},
    };
    return input.contains(QLatin1Char('+')) ? QString() : uses.value(input);
}

QString ReadStartOf(const QString& input) {
    QStringList parts = input.split(QLatin1Char('+'));
    std::sort(parts.begin(), parts.end());
    const QString sorted = parts.join(QLatin1Char('+'));
    static const QHash<QString, QString> starts{
        {QStringLiteral("select"), QStringLiteral("select")},       {QStringLiteral("l3"), QStringLiteral("l3")},
        {QStringLiteral("r3"), QStringLiteral("r3")},               {QStringLiteral("select+south"), QStringLiteral("select+a")},
        {QStringLiteral("l3+r3"), QStringLiteral("l3+r3")},         {QStringLiteral("l1+r1"), QStringLiteral("lb+rb")},
    };
    return starts.value(sorted);
}

bool Assign(const ControllerMap::Store& store, const QString& action, const QString& input,
            const std::function<void(const QString&)>& set_read_start) {
    const ControllerMap::Action* found = nullptr;
    for (const ControllerMap::Action& one : ControllerMap::Load().actions) {
        if (one.id == action) {
            found = &one;
        }
    }
    if (found == nullptr) {
        return false;
    }
    if (action == QStringLiteral("furoshiki_read")) {
        if (const QString start = ReadStartOf(input); !start.isEmpty()) {
            ControllerMap::Clear(store, *found, {});
            if (store.save) {
                store.save();
            }
            if (set_read_start) {
                set_read_start(start);
            }
            return true;
        }
    }
    return ControllerMap::Assign(store, *found, input, {});
}

} // namespace Home::PadShortcuts
