// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// An edition: the same program set up for one use by a file beside it, edition.json. Without the
// file nothing here changes anything. The file's fields, each optional:
//   { "name": "Furoshiki Home",
//     "reading": false,                               what Reading mode is until it is set
//     "music": { "label": "KYOKU", "command": ["/path/to/start"] },   shortcut program (X / M); also a tab if "tabs" is omitted
//     "tabs": [ { "label": "KYOKU", "button": "Open Kyoku", "command": ["/path/to/start"] } ],  top-bar launcher tabs
//     "power": [ { "label": "Turn off", "command": ["shutdown", "-h", "now"],
//                  "question": "Turn off?" } ],        rows in Quit, each asked about when it has a question
//     "before_game": ["/path/to/script"],             run before each game (console, game ID, file)
//     "reading_changed": ["/path/to/script"],         run with "on" or "off" at the start and at each change
//     "playing": "/path/to/file",                     there while a game or the music plays: its file's path
//     "gamelists": true }                              titles and pictures from gamelist.xml files

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace Home {

struct Edition {
    struct Command {
        QString label;
        QStringList command; ///< The program and its arguments
        QString question;    ///< Asked first, where there is one
        QString button;      ///< Button label on a launcher tab (optional)
    };
    bool present{false};
    QString name{QStringLiteral("Furoshiki")};
    bool reading{true};
    Command music;
    QList<Command> tabs;
    QList<Command> power;
    QStringList before_game;
    QStringList reading_changed;
    QString playing;
    bool gamelists{false};
};

[[nodiscard]] Edition ParseEdition(const QJsonObject& root);
/// The edition of this program: edition.json beside it (FUROSHIKI_EDITION names another file).
/// Read once.
[[nodiscard]] const Edition& TheEdition();

/// Reading mode: the popup, game scripts, hooks, OCR, Anki, dictionaries and reading statistics.
/// Always on without an edition. Off, the program plays games and nothing of these is shown,
/// asked about, downloaded or run.
[[nodiscard]] bool ReadingMode();
void SetReadingMode(bool on);
/// Tells the edition's own script whether Reading mode is on; nothing without one.
void TellReadingMode();

/// What plays now, for the system's own scripts (the edition's "playing"); empty when nothing does.
void TellPlaying(const QString& path);

/// A game as a front end's gamelist.xml has it (EmulationStation's format).
struct ListedGame {
    QString name;
    QString cover; ///< The box's front: its thumbnail, else its image
};

/// The gamelist.xml files of the game folders, read as they are asked for.
class GameLists {
public:
    /// What the list of the folder above `path` says of it. A game that is a folder is found by
    /// a file inside it. Empty when no list names it.
    [[nodiscard]] ListedGame Of(const QString& path);

private:
    const QHash<QString, ListedGame>& List(const QString& folder);
    QHash<QString, QHash<QString, ListedGame>> lists;
};

/// When each game was last started here (ms since 1970), by its file: kept for every game, so
/// that the library can be ordered by it with Reading mode off.
void NotePlayed(const QString& path);
[[nodiscard]] qint64 LastPlayed(const QString& path);
/// How long it was played here, in ms.
void AddPlayTime(const QString& path, qint64 ms);
[[nodiscard]] qint64 PlayTime(const QString& path);
/// A game's file has moved: when it was last started and how long it was played go with it.
void MovePlayed(const QString& from, const QString& to);

} // namespace Home
