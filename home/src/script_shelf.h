// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace Home {

/// A game entry shown on the Game scripts page: from a published console index, a local or
/// built-in script, or the game library.
struct ScriptGame {
    QString id;
    QString title;
    QString console;      ///< Console key (e.g., "ps2"), or empty if unknown
    enum class Script {
        None,         ///< No script available in any index, local folder, or built-in resources
        NotInstalled, ///< Available in the published index, not installed locally
        Installed,    ///< Installed locally and matches the published index
        BuiltIn,      ///< Bundled with the application, matching the index or unlisted
        Update,       ///< Published index has a different version than the installed or built-in one
        Own,          ///< Custom local script differing from the published index
        TooNew,       ///< Published script requires a newer application version
    } script{Script::None};
    enum class Names {
        None,      ///< No names dictionary exists for this title
        Available, ///< Available in the published index; not downloaded yet
        Ready,     ///< Downloaded or built-in; loaded into dictionaries when the game starts
        Installed, ///< Installed in the active dictionaries
    } names{Names::None};
    bool in_list{};    ///< Present in a published console index
    bool in_library{}; ///< Present in the local game library
    QString reads;     ///< Description of the text this script captures, from the index
};

/// A game's title without a disc's suffix ("(Disc 2)", "ディスク2"): the discs of one game share
/// a row on the Game scripts and Cores pages.
[[nodiscard]] inline QString DiscRowTitle(const QString& title) {
    static const QRegularExpression disc_end(QStringLiteral("\\s*[(（\\[]?\\s*(?:disc|disk|ディスク)\\s*\\d+\\s*[)）\\]]?\\s*$"),
                                             QRegularExpression::CaseInsensitiveOption);
    return QString(title).remove(disc_end).trimmed();
}

/// A game from the local library passed into the scripts shelf.
struct ScriptLibraryGame {
    QString id, title, console;
};

/// Current background task status displayed on the page.
struct ScriptWork {
    bool busy{};
    QString doing; ///< Current status label (e.g., "Fetching the lists", "Installing 428")
    int done{};
    int total{};
};

/**
 * Backend for Settings › Game scripts: manages each console's published script index, local and
 * built-in scripts, and per-game names dictionaries, including batch install, update, and removal.
 * Network operations run asynchronously one file at a time. Implemented in script_shelf.cpp when
 * the reader is built in.
 */
class ScriptShelf {
public:
    virtual ~ScriptShelf() = default;

    /// Returns all games sorted by console and title; re-read after each change.
    [[nodiscard]] virtual QList<ScriptGame> Games() = 0;
    /// Console keys and display names in page order.
    [[nodiscard]] virtual QList<std::pair<QString, QString>> Consoles() const = 0;
    /// Refreshes all console script indexes (called automatically when the page first opens).
    virtual void FetchLists() = 0;
    /// The games of the published lists (id, title and console), from the lists as they were last
    /// fetched, in this run or an earlier one; empty when none has ever been.
    [[nodiscard]] virtual QList<ScriptLibraryGame> Published() = 0;
    /// Fetches the lists where the kept ones are older than a day, without a word when it fails.
    virtual void RefreshPublished() = 0;
    [[nodiscard]] virtual bool ListsFetched() const = 0;
    [[nodiscard]] virtual ScriptWork Work() const = 0;
    /// Summary of the last completed action (e.g., "Installed 12 scripts · 2 couldn't be installed")
    /// and detailed error messages; empty if none.
    [[nodiscard]] virtual QString LastAction() const = 0;
    [[nodiscard]] virtual QStringList Problems() const = 0;
    virtual void ClearProblems() = 0;

    /// Installs or updates published scripts for the given game IDs along with their data files
    /// and names dictionaries; IDs absent from the index are skipped.
    virtual void Install(const QStringList& ids) = 0;
    /// Auto-installs published scripts for newly discovered library games that have no script yet,
    /// fetching indexes first if needed. Each game ID is auto-installed at most once so manually
    /// removed scripts stay removed, and the same set of unscripted games is not re-checked for
    /// 7 days. Returns true if a lookup was started.
    virtual bool InstallFound(const QStringList& ids) = 0;
    /// Downloads any missing names dictionaries for the given game IDs and installs them.
    virtual void InstallNames(const QStringList& ids) = 0;
    /// Removes locally installed scripts for the given game IDs (built-in and indexed entries remain).
    virtual void Remove(const QStringList& ids) = 0;
    /// Installs manually selected script and data files ("<ID>.lua", "<ID>.<name>").
    virtual void InstallFiles(const QStringList& paths) = 0;
    virtual void Cancel() = 0;

    /// Callback returning the current library games (provided by HomeWindow).
    std::function<QList<ScriptLibraryGame>()> library;
    /// Invoked on the UI thread whenever displayed state changes.
    std::function<void()> changed;
    std::function<void(const QString&)> say;
    /// Invoked after scripts are installed or removed so the library can rescan games.
    std::function<void()> scripts_changed;
    /// Invoked after names dictionaries are installed so the Dictionaries page reloads.
    std::function<void()> dictionaries_changed;
};

/// Creates the reader-backed ScriptShelf, or returns null when the reader is not built in.
std::unique_ptr<ScriptShelf> MakeReaderScriptShelf();

} // namespace Home
