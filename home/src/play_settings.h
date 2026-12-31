// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The one program's settings for playing: one file in Reader
// Home's folder, every setting looked up in layers, the first that has it winning:
//   1. this game          (optional)
//   2. this console       ("only for the PS2")
//   3. all consoles
//   4. the core's own default
// A setting every console has (picture.resolution, sound.volume: cores/reader_core.h,
// READER_CORE_SETTING_*) can be set for all consoles and changed for one; a console's own
// (ps1.true_color) only for that console. The cores say which they understand; none writes
// settings of its own. The file is program/settings.json:
//   { "format": 1, "all": { "sound.volume": "80" },
//     "consoles": { "ps1": { "picture.resolution": "3" } },
//     "games": { "ps1": { "SLPS-01645": { "ps1.true_color": "1" } } } }

#include <functional>
#include <optional>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace Home {

/// `now` moved by `steps` whole steps within its ends. From between two steps it goes to the next
/// one on that side, so that neither is passed over.
[[nodiscard]] double Stepped(double now, int steps, double step, double low, double high);

/// A setting a core understands, as the pages show it (cores/reader_core.h,
/// reader_core_setting, copied out of the core).
struct PlaySetting {
    enum Kind { Switch = 0, Number = 1, Choice = 2, Text = 3, Folder = 4,
                // Not a core's: the row of a group on a console's page, which opens and closes
                // (its name the label, how many settings it has `high`).
                Group = 100 };
    QString key;
    QString label;
    int kind{Switch};
    QString default_value;
    double low{}, high{}, step{};
    QStringList choices;
    /// The core's name for each choice, in the same order ("OpenGL" for "opengl"); an empty one,
    /// or none, and the choice is said by its value.
    QStringList choice_labels;
    /// Its group on a console's page ("Graphics": cores/setting_groups.json), or empty.
    QString group;
    /// The smallest number above `low` that does anything (the popup's width: 0 is the style's own,
    /// then 280 and up); 0: every step does.
    double least{};
    /// The core takes it when a game starts, not while one runs (READER_CORE_SETTING_AT_START).
    bool at_start{};

    /// One every console has (a key without its console's name in front).
    [[nodiscard]] bool Common() const;
    /// Not on the pages: the reader's CRT picture has its own page, the speed is for writing
    /// profiles.
    [[nodiscard]] bool Hidden() const;
    /// A value moved by so many steps: a switch flipped, a choice the next or the one before,
    /// a number by its step within its ends.
    [[nodiscard]] QString Moved(const QString& value, int steps) const;
    /// A typed number as it is kept: the nearest one allowed.
    [[nodiscard]] double Nearest(double typed) const;
    /// The value as a page shows it ("ON", "3×", "4:3").
    [[nodiscard]] QString Shown(const QString& value) const;
    /// The same in its own case, for a window ("Yomitan dark", "Count and first seen",
    /// "Default" for the number that leaves a popup's theme as it is).
    [[nodiscard]] QString Said(const QString& value) const;
};

/// A console the program has a core for, and what that core understands.
/// A core that plays a PC game engine's games (xsystem4's System 4, OpenBGI's BGI, Lucifen, KiriKiri, NScripter, CatSystem2, Siglus), not a
/// console's: its games are PC games, shown under PC; the engine is a detail of the core and of
/// each game.
[[nodiscard]] inline bool IsPcEngine(const QString& key) {
    return key == QLatin1String("system4") || key == QLatin1String("bgi") || key == QLatin1String("lucifen") ||
           key == QLatin1String("kirikiri") || key == QLatin1String("nscripter") ||
           key == QLatin1String("catsystem2") || key == QLatin1String("siglus");
}

/// Whether the console's games are played with a mouse: a click on one of a choice's answers is the game's.
[[nodiscard]] inline bool PlayedWithMouse(const QString& key) {
    return IsPcEngine(key) || key == QLatin1String("pc98");
}

/// Whether a game on several discs starts next time with the disc that was in. A PC-98 always
/// starts from the first floppy disk; the others go in its second drive.
[[nodiscard]] inline bool StartsWithKeptDisc(const QString& key) {
    return key != QLatin1String("pc98");
}

/// Whether the right mouse button is the game's own in this engine's games. NScripter and
/// SiglusEngine games save from their own menu, which the right button opens, and the cores have no savestates.
[[nodiscard]] inline bool RightButtonIsGames(const QString& key) {
    return key == QLatin1String("nscripter") || key == QLatin1String("siglus");
}

/// The system a PC engine core's games are listed under: each engine has its own place in the
/// game lists ("System 4", "BGI"); empty for a console.
[[nodiscard]] inline QString PcEngineSystem(const QString& key) {
    return key == QLatin1String("system4") ? QStringLiteral("System 4")
           : key == QLatin1String("bgi")   ? QStringLiteral("BGI")
           : key == QLatin1String("lucifen") ? QStringLiteral("Lucifen")
           : key == QLatin1String("kirikiri") ? QStringLiteral("KiriKiri")
           : key == QLatin1String("nscripter") ? QStringLiteral("NScripter")
           : key == QLatin1String("catsystem2") ? QStringLiteral("CatSystem2")
           : key == QLatin1String("siglus") ? QStringLiteral("Siglus")
                                           : QString();
}

/// A system whose games are PC games, for box art and the case's shape: "PC" or an engine's.
[[nodiscard]] inline bool IsPcSystem(const QString& system) {
    return system == QLatin1String("PC") || system == QLatin1String("System 4") || system == QLatin1String("BGI") ||
           system == QLatin1String("Lucifen") || system == QLatin1String("KiriKiri") ||
           system == QLatin1String("NScripter") || system == QLatin1String("CatSystem2") ||
           system == QLatin1String("Siglus");
}

struct PlayConsole {
    QString key;   ///< "ps1"
    QString name;  ///< Its label on the line: "PS1"
    QString app;   ///< The reader app whose games it plays ("station-reader")
    QList<PlaySetting> settings;
};

/// The group a setting is in on a console's page (cores/setting_groups.json), or empty.
[[nodiscard]] QString GroupOf(const QString& key);
/// Every group, in the pages' order.
[[nodiscard]] const QStringList& GroupOrder();

/// A console's settings as its page lays them out: those in no group first, then each group in
/// GroupOrder with its settings. A group with only one of the console's settings is no group.
struct GroupedSettings {
    QList<PlaySetting> loose;
    QList<QPair<QString, QList<PlaySetting>>> groups;
};
[[nodiscard]] GroupedSettings Grouped(const QList<PlaySetting>& settings);

/// The program's own settings of a console's or a game's cards: its deck, the tags added to Anki
/// setup's, and whether its cards get scene links while Anki setup has those on. On every console's page
/// and every game's, the last only where Scenes::Suits; no core is handed them.
[[nodiscard]] const QList<PlaySetting>& AnkiSettings();

/// What the common settings are called on the pages, where a core gives no label.
[[nodiscard]] QString CommonLabel(const QString& key);

class PlaySettings {
public:
    enum class Layer { Game, Console, All, Default };
    struct Resolved {
        QString value;
        Layer from{Layer::Default};
    };

    PlaySettings() = default;
    /// How the file was found when it was read.
    enum class Found {
        Missing,    ///< no file, or an empty one: nothing set
        Read,       ///< read as settings
        Unreadable, ///< there, but it could not be opened or read
        Damaged,    ///< read, but its text is not a settings object
    };

    /// Read from (and written to) `file`; nothing there is the same as nothing set. A file that
    /// is there and could not be read is never replaced by what this object holds: see Save.
    explicit PlaySettings(QString file);
    [[nodiscard]] Found FileFound() const {
        return found;
    }

    /// The value for `setting` on `console` (and `game`, where given), and the layer it came
    /// from. A console's own setting is never taken from all consoles' layer.
    [[nodiscard]] Resolved Value(const PlaySetting& setting, const QString& console, const QString& game = {}) const;
    /// Whether the layer has the setting: all consoles' (console empty), a console's, a game's.
    [[nodiscard]] bool IsSet(const QString& key, const QString& console = {}, const QString& game = {}) const;
    /// Sets it in that layer, or (an empty value) takes it out so the next layer shows.
    void Set(const QString& key, const QString& value, const QString& console = {}, const QString& game = {});
    void Clear(const QString& key, const QString& console = {}, const QString& game = {}) {
        Set(key, {}, console, game);
    }
    /// Everything a console's core is to be handed, by key, for a game (or none).
    [[nodiscard]] QList<QPair<QString, QString>> ValuesFor(const PlayConsole& console, const QString& game = {}) const;
    /// The folders the program looks for a console's games in, besides those of the games the
    /// reader apps' files name ("folders": { "ps1": [ ... ] }; written by hand so far).
    [[nodiscard]] QStringList Folders(const QString& console) const;
    void SetFolders(const QString& console, const QStringList& folders);
    /// A layer's own value of a key, whatever setting it is (the cheats a game has, a port's
    /// controller), or empty.
    [[nodiscard]] QString Raw(const QString& key, const QString& console = {}, const QString& game = {}) const {
        return LayerOf(console, game).value(key).toString();
    }
    /// Whether any setting is set for this game in particular.
    [[nodiscard]] bool HasGame(const QString& console, const QString& game) const;
    /// Whether the old reader apps' own settings were read in (old_settings.h; once only).
    [[nodiscard]] bool OldAppsRead() const;
    void SetOldAppsRead();

    /// Every game with settings of its own, as (console, game).
    [[nodiscard]] QList<QPair<QString, QString>> GamesKept() const;
    /// Every layer that has `key` of its own, as (console, game): all consoles' is ("", "").
    [[nodiscard]] QList<QPair<QString, QString>> LayersWith(const QString& key) const;

    /**
     * Writes the settings to the file. False when they were not written.
     * - A file that could not be read at first is read again here. When that works, the changes
     *   made since are applied to what it holds and the result is written. While it does not,
     *   nothing is written and the changes last only as long as the program runs.
     * - A file whose text is not a settings object is first copied to `<file>.damaged`, and is
     *   replaced only once that copy exists.
     */
    bool Save();
    /// Hears the end of every Save: true when the file was written.
    void SetSaved(std::function<void(bool written)> heard) {
        saved = std::move(heard);
    }
    [[nodiscard]] const QString& File() const {
        return file;
    }

private:
    bool Write();
    std::function<void(bool)> saved;
    /// A change made while the file's own settings are unknown, to be made again on them.
    struct Change {
        enum class Kind { Set, Folders, OldAppsRead } kind = Kind::Set;
        QString key;
        QString value;
        QString console;
        QString game;
        QStringList folders;
    };

    [[nodiscard]] QJsonObject LayerOf(const QString& console, const QString& game) const;
    void Apply(const Change& change);
    /// Applies a change, and keeps it for Save while the file's own settings are unknown.
    void Make(const Change& change);
    /// Reads the file into `root` and says how it was found.
    Found ReadFile();

    QString file;
    QJsonObject root;
    Found found = Found::Missing;
    QList<Change> unsaved; ///< the changes since a read that failed (Found::Unreadable)
};

} // namespace Home
