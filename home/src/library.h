// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What the reader apps say of themselves. Each reader app (Eden Reader, Azahar Reader, PPSSPP
// Reader, PCSX2 Reader, Flycast Reader, Station Reader, and any added later) writes one file,
// <shared folder>/apps/<app>.json,
// when it starts, when it knows its games and when a game stops: where its program is, how
// a game is started with it, the games it found whose text it can read, and its reading
// statistics. Furoshiki reads those files and nothing else of the apps: it has no list of
// its own of what can be read, and it never looks into a game's file.

#include <QDate>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace Home {

struct Game {
    QString app;      ///< The app that reads it ("flycast-reader")
    QString system;   ///< That app's console, as the app names it ("Dreamcast")
    QString id;       ///< The game's ID as that app knows it
    QString title;
    QString path;     ///< The game's file; may be empty for an app that starts a game by its ID
    QString cover;    ///< A picture's file, or empty
    qint64 chars{};   ///< Characters read, all days
    qint64 active_ms{};
    QString last_day; ///< ISO date of the last reading session ("YYYY-MM-DD"), or empty
    /// False for a game the program found that no game script reads ("script": false in its
    /// file): shown all the same, with a mark, unless it is read by OCR.
    bool script{true};
    QString core;     ///< The core that plays it, where its console has several ("core" in its file)
};

struct Day {
    QString day;
    qint64 chars{};
    qint64 active_ms{};
};

struct GameDay {
    QString day;
    QString game;
    QString title;
    QString system;
    qint64 chars{};
    qint64 active_ms{};
};

struct App {
    QString app;
    QString name;        ///< "Flycast Reader"
    QString system;      ///< "Dreamcast"
    QString program;     ///< The program's file
    QStringList game_args; ///< Its arguments for a game; "%ROM%" stands for the game's file,
                           ///< "%ID%" for its ID (an app whose games are installed titles)
    QStringList menu_args; ///< Its arguments for its own menu
    /// Its arguments for full screen, added for a game unless games start in a window (and
    /// taken out when they do). Optional ("fullscreen_args").
    QStringList fullscreen_args;
    QString short_name;  ///< Its console's label on the line ("PS2"); optional ("short")
    /// Where its console goes on the line; optional ("order"), -1: by Furoshiki's list, where
    /// the consoles it knows are 10 apart (Switch 10, 3DS 20, PlayStation 30, PSP 40, Vita 50,
    /// PS2 60, Dreamcast 70) and one it does not know is at 80.
    int order{-1};
    bool program_found{};
    qint64 written{};    ///< When the file was written (ms since 1970)
    QList<Game> games;
    qint64 chars{};
    qint64 active_ms{};
};

struct Library {
    QList<App> apps;       ///< In a fixed order of consoles, then by name
    QList<Game> games;     ///< Every app's games: the last read first, then by title
    QList<Day> days;       ///< Every app's reading by day, oldest first
    QList<GameDay> game_days; ///< Per-game reading by day across all apps
    qint64 chars{};
    qint64 active_ms{};
    QStringList problems;  ///< Files that could not be read, for the Readers page
};

/// Returns the total characters read on `day` (ISO date "YYYY-MM-DD").
[[nodiscard]] qint64 CharsOn(const QList<Day>& days, const QString& day);
/// How many days in a row were read, up to `today`; a day not read yet today does not end it.
[[nodiscard]] int Streak(const QList<Day>& days, const QString& today);

/// The newest format of an app's file this Furoshiki reads. A file of a newer one is left
/// out with a problem rather than misread.
inline constexpr int AppFileFormat = 1;

/// The program's own folder where a file `portable.txt` stands beside it, else empty: such a copy
/// keeps its data (`data`) and its settings (`settings`) in that folder, apart from any other
/// Furoshiki on the computer.
[[nodiscard]] QString PortableFolder();
/// Returns the shared data directory for Furoshiki and reader apps: READER_HOME_DIR when set
/// (for tests), the portable folder's `data`, otherwise "Furoshiki" under the local application
/// data directory.
[[nodiscard]] QString SharedFolder();
/// Once: the folder of the program's former name (reader-home) becomes Furoshiki's, all of it
/// (settings, dictionaries, statistics, the consoles' folders). Not while the old one is in use
/// elsewhere (a rename then fails, and SharedFolder goes on with the old one). True if moved.
bool MoveOldFolder();

/// Reads every file in <folder>/apps, leaving out the games the user removed (Removed).
[[nodiscard]] Library Load(const QString& folder);

/// A game the user removed from the library: found in a game folder, so its files stay, and
/// it is left off the shelf. Kept in <folder>/program/removed.json.
struct RemovedGame {
    QString id;
    QString path;
};
[[nodiscard]] QList<RemovedGame> Removed(const QString& folder);
/// Leaves the game off the shelf from now on. False if the list could not be written.
bool Remove(const QString& folder, const QString& id, const QString& path);
/// Puts back the removed games whose files are `path` or are inside it (a game or a game folder
/// added again). Returns how many came back.
int PutBack(const QString& folder, const QString& path);

/// The settings every reader app takes from Furoshiki: <folder>/settings.json. The apps
/// read it when they start and when it changes.
[[nodiscard]] QJsonObject LoadShared(const QString& folder);
bool SaveShared(const QString& folder, const QJsonObject& settings);

/// The arguments for a game with "%ROM%" (its file) and "%ID%" filled in; with the app's
/// full-screen arguments added (`windowed` false) or every known word for full screen taken
/// out (`windowed` true).
[[nodiscard]] QStringList GameArguments(const App& app, const Game& game, bool windowed);
/// The arguments without the app's words for full screen (its own and the ones the apps have
/// used: -f, --fullscreen, -fullscreen).
[[nodiscard]] QStringList WithoutFullScreen(const App& app, QStringList arguments);
/// Whether the app's games are started from their file (its arguments name "%ROM%").
[[nodiscard]] bool NeedsFile(const App& app);

/// The console's label on the line: the short name an app of it gives, else Furoshiki's own
/// for the consoles it knows, else the name in capitals.
[[nodiscard]] QString ShortSystem(const Library& library, const QString& system);
/// A console's name in a sentence or a statistics row: in full ("PlayStation 2"), but for the
/// two known by their short names ("PSP", "PS Vita").
[[nodiscard]] QString SystemFull(const QString& system);
/// The same for a console the program plays, by its key ("ps2"): "PlayStation 2"; `otherwise`
/// for a key it does not know.
[[nodiscard]] QString ConsoleFull(const QString& key, const QString& otherwise);

/// The games with every ID once (a game's discs, two copies of it, share their figures).
[[nodiscard]] QList<Game> DistinctGames(const QList<Game>& games);

/// "3h 20m", "45m", "under a minute".
[[nodiscard]] QString TimeText(qint64 active_ms);
/// "12,345".
[[nodiscard]] QString CountText(qint64 count);

} // namespace Home
