// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QHash>
#include <QList>
#include <QPixmap>
#include <QPointF>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QWidget>
#include "dictionary_panel.h"
#include "filter_menu.h"
#include "state_trash.h"

class QLineEdit;

namespace Home {

/**
 * Settings › Saves, drawn as the Game scripts page is: every console's savestates (Save states),
 * the games' own saves (Game saves) and, on the dev line, what save sync knows of them (Sync),
 * one tab at a time, with the consoles or the sync states as filters. What is on the disk is read
 * by shared/saves (saves_index.h); the games' names, playing and save sync are the page's
 * callbacks, so that this file knows neither the cores nor save sync.
 */
class SavesPanel : public QWidget {
public:
    enum Tab { States, GameSaves, Sync };

    /// A console with a core here, and its folders.
    struct Console {
        QString key;
        QString name; ///< as the list's narrow column says it: "PS2", "PC"
        QString states;
        QString saves; ///< where its games' saves are, as save sync looks at them
    };
    /// A game of the library, as a state or a save names it.
    struct GameRef {
        QString title, id, path, app;
        /// How many of the console's games have a file of the name asked for, when the name
        /// alone says which game it is: above 1 no game is given, as it could be any of them.
        int same_name{};
    };
    /// A game of the library that one of the consoles here plays.
    struct LibraryGame {
        QString console; ///< the console's key ("psp")
        QString title, id, path, app;
    };
    /// What save sync knows of one game (SaveSync::ConsoleHost::Note).
    struct Note {
        QString console, title, disc, name;
        bool here{};
        int base{};
        QStringList backups;
    };
    struct Conflict {
        QString title, disc, name, message;
    };

    explicit SavesPanel(QWidget* parent);

    void SetStyle(const DictionaryPanel::Style& style);
    void SetActive(bool active);
    /// Reads the folders again.
    void Reload();
    /// The files of the library's games that have a resume state on the disk, and the IDs and names
    /// that the states themselves carry (a game's later disc is not in the library), whether or not the
    /// shelf was told of it (a game quit without saving keeps the state of the time before).
    [[nodiscard]] QSet<QString> ResumeStates() const;
    /// Starts the game of that file from its resume state. False when it has none.
    bool PlayResume(const QString& path);
    bool Key(int key);
    [[nodiscard]] QList<QPair<QString, int>> KeyHints() const;
    void ChooseTab(int tab);
    void Search(const QString& text);
    void ClickAt(const QPointF& sheet, const QString& modifiers);

    std::function<void(const QString& title, const QStringList& said, int now, std::function<void(int)> take)> ask;
    std::function<void(int sound)> sound;
    std::function<void()> entered;
    std::function<void(const QString&)> say;

    std::function<QList<Console>()> consoles;
    /// The library's games of the consoles here. A state or save is matched to one of its own
    /// console only: by its ID, or for a state named after a file alone by that file's name
    /// when one game of the console has it.
    std::function<QList<LibraryGame>()> games;
    /// A title for an ID that is not in the library (a title record's), or empty.
    std::function<QString(const QString& id)> title_of;
    /// Starts the game and loads the slot once it runs: `saved` is when the chosen state was
    /// written, so that a state of another disc in the same slot is not loaded in its place.
    /// False when it cannot be started.
    std::function<bool(const GameRef& game, const QString& console, int slot, qint64 saved)> play;
    /// Puts a file in the system's trash; false when it stays. Unset: the system's own (state_trash.h).
    std::function<bool(const QString& file)> to_trash;
    /// Shows a file or folder in the system's file manager.
    std::function<void(const QString& path)> reveal;
    /// What the scenes that cards link to take on the disk, and the most they may. Asked on a worker thread.
    std::function<qint64()> scene_bytes;
    qint64 scene_limit{};
    /// The same for the states kept at a game's choices, and whether they are kept.
    std::function<qint64()> choice_bytes;
    qint64 choice_limit{};
    std::function<bool()> choices_on;
    std::function<void(bool on)> set_choices_on;
    /// Chooses the folder a console's games keep their saves in (the foot's SAVE FOLDER…).
    std::function<void(const QString& console)> choose_folder;

    /// The Sync tab and the save sync columns: only where these are set (the dev line).
    std::function<QList<Note>()> notes;
    std::function<QList<Conflict>()> conflicts;
    std::function<void(const QString& title, bool keep_mine)> resolve;
    std::function<void(const QString& console, const QString& title, const QString& backup)> restore;
    std::function<void()> sync_now;
    std::function<void()> service;
    std::function<QString()> status;
    std::function<quint64()> generation;
    std::function<bool()> sync_on;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Slot {
        QString file, picture;
        int slot{};
        qint64 saved{}, bytes{};
    };
    /// A line of the list: one game, in the tab it is on.
    struct Row {
        QString key; ///< unique in its tab: console|game (a state's with its ID and disc checksum)
        QString console, game, title, app_id, path, app;
        QString edition;  ///< a PS2 state's disc checksum
        QString named_id; ///< the game's ID where a state's file name has it
        int same_name{};  ///< GameRef::same_name: above 1, the row's states could be several games
        // Save states
        QList<Slot> kept; ///< the states, newest first
        // Game saves and Sync
        QString kind;
        QStringList paths;
        int files{};
        qint64 bytes{}, saved{};
        enum SyncState { None = -1, NotSynced, Synced, TwoSaves, Elsewhere } sync{None};
        QString sync_title, message;
        QStringList backups;
    };
    struct Hit {
        QRectF area;
        std::function<void()> act;
    };
    enum SyncFilter { AnySync, TwoSavesOnly, NotSyncedOnly, SyncedOnly };

    [[nodiscard]] bool HasSync() const;
    [[nodiscard]] QList<Row>& Rows(int tab);
    [[nodiscard]] const QList<Row>& Rows(int tab) const;
    [[nodiscard]] const Row* Current() const;
    void Filter();
    void ReadSync();
    [[nodiscard]] QList<const Row*> Target() const;
    void SetCurrent(int shown_index, bool extend);
    void ToggleMark(const QString& key);
    void MarkAll(bool on);
    void Actions();
    void PlayCurrent();
    void AskDelete();
    /// Those states to the system's trash; what it will not take is asked about again.
    void Delete(const QList<StateFiles>& chosen);
    void Resolve(bool keep_mine);
    void AskRestore();
    void Reveal();
    /// The console filter's save folder chosen, or with every console shown one chosen from a list.
    void ChooseFolder();
    void Play(int which) const;
    void Keep();
    [[nodiscard]] int ListRows() const;
    [[nodiscard]] int RowAt(double y) const;
    [[nodiscard]] double DetailTall() const;
    [[nodiscard]] double FootTall() const;
    [[nodiscard]] QPointF Sheet(const QPointF& at) const;
    void PlaceSearch();
    [[nodiscard]] double Width() const;
    [[nodiscard]] double Height() const;
    [[nodiscard]] QPixmap Picture(const QString& file) const;
    /// The library's games by ID and by file name, for one reading of the folders.
    struct GameIndex {
        QHash<QString, QList<LibraryGame>> by_id, by_file;
        std::function<QString(const QString&)> title_of;
        [[nodiscard]] GameRef Of(const QString& console, const QString& name, const QString& id = {}) const;
    };
    [[nodiscard]] GameIndex Index() const;
    /// What the consoles' folders hold: read on a worker thread (Reload), nothing of the page touched.
    struct Read {
        QList<Row> states, saves;
        qint64 scenes{}, choices{};
    };
    [[nodiscard]] static Read ReadFolders(const QList<Console>& known, const GameIndex& index);
    void Apply(Read read);
    quint64 reading{}; ///< counts the readings asked for: only the last one's result is shown

    DictionaryPanel::Style style;
    QLineEdit* search;
    bool active{};
    int tab{States};
    QList<Row> states, saves, synced;
    qint64 scenes{}; ///< what the scenes of cards take, 0 without any
    qint64 choices{}; ///< what the states kept at choices take
    QList<int> shown;
    QSet<QString> marked;
    QString current;
    QString anchor;
    QString console; ///< the console filter's key, empty for all
    FilterMenu menu; ///< chooses it
    SyncFilter sync_filter{AnySync};
    bool sync_filter_chosen{};
    int slot_at{}; ///< the slot in hand of the current row (Save states)
    int first{};
    QList<Hit> hits;
    int hover_hit{-1};
    int hover_row{-1};
    QList<Console> known;
    quint64 seen_generation{};
    QTimer watch;
    mutable QHash<QString, QPixmap> pictures;
};

} // namespace Home
