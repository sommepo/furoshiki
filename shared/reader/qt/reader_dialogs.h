// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>

class QWidget;

namespace ReaderUi {

/// The reader's own windows, each run until it is closed. The game is paused by the caller.

/// The lines read so far, newest first: words in them can be looked up and cards made.
void RunBacklogDialog(QWidget* parent);
/// The line being read in English with its grammar (reader/desktop/explain.h).
void RunExplainDialog(QWidget* parent);
/// A line's English, where it was explained before; empty otherwise.
QString ExplainedTranslation(const QString& line);
/// What the game's script offers to mark by hand (reader.progress): its routes, say.
void RunProgressDialog(QWidget* parent);
/// Whether the running game's script offers anything to mark.
bool ProgressOffered();
/// Reading statistics: today, the games, the reading days and the sessions.
void RunStatisticsDialog(QWidget* parent);
/// Where cards go: the address of AnkiConnect, the deck, the note type and what each field
/// gets.
void RunAnkiSetupDialog(QWidget* parent);
/// Where a line is explained instead of by Claude Code on this computer: a service of the
/// user's (Furoshiki names Furochibi's, where the device knows it); none or empty: here.
std::function<QString()>& ExplainService();
/// An Anki on another computer of the user's (its AnkiConnect address), asked when the one the
/// setup names does not answer; none or empty: only the setup's.
std::function<QString()>& AnkiElsewhere();
/// Where a game's cards go, where that is not as Anki setup has it. `game` is a line's own game
/// (PresentedLine::game), or empty for the one playing.
struct AnkiPlace {
    QString deck; ///< The game's or its console's own deck, or empty
    QString tags; ///< Tags its cards get beside the setup's, or empty
    QString console; ///< The game's console by name, where `game` was given
};
std::function<AnkiPlace(const QString& game)>& AnkiPlaceOfGame();
/// Every deck set for a console or a game; none in an app without such settings.
std::function<QStringList()>& AnkiDecksOfGames();
/// The states that cards link to ({scene}), where the program keeps them (Furoshiki's scene_store.h).
struct CardScenes {
    /// Keeps the game as it is now for a card of `line`; the link to it, empty when there is none. Main thread.
    std::function<QString(const QString& line)> keep;
    /// The card was not made after all.
    std::function<void(const QString& link)> drop;
};
CardScenes& ScenesOfCards();
/// Opens Settings › Dictionaries.
std::function<void()>& DictionaryPages();
/// What shows a program's own in-game backlog overlay in place of the Backlog dialog; none in an app that has none.
std::function<void()>& BacklogPage();
/// Opens the program's own backlog over the running game at one line, of that game or another; none in an
/// app without one.
std::function<void(const QString& game, qint64 line)>& BacklogAtLine();
/// What shows a program's own in-game Explain line overlay in place of the Explain dialog; none in an app that has none.
std::function<void()>& ExplainPage();
/// Opens a web address of a dictionary's definition in the browser (http and https only).
/// While a game runs it asks first, through what AddressAsk holds; false there is the user's no.
/// Returns false where the page could not be opened.
bool OpenAddress(const QString& address);
std::function<bool(const QString& address)>& AddressAsk();

} // namespace ReaderUi
