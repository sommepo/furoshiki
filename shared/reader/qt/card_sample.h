// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>
#include "reader/desktop/card_builder.h"

namespace ReaderUi {

/// A line with a word, to show what a card of it looks like.
struct CardSample {
    ReaderApp::CardContext card;
    QString game;    ///< Its ID; empty for the line that is not from a game
    qint64 line{-1}; ///< The line's number in the backlog, or -1
};

/**
 * The newest line of the backlog, of those before the line `before` (-1: any), with a word in it that
 * was looked up; else with any word of the dictionaries. Where there is none, a line of this program's
 * own. Reads the backlog and the dictionaries: off the main thread. CardSample.kt on Android.
 */
[[nodiscard]] CardSample FindCardSample(qint64 before = -1);

} // namespace ReaderUi
