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
    /// The files of the library's games that have a resume state on the disk, whether or not the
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
    /// The library's game a state or save is named after (its ID, or for a state of a core made
    /// from a libretro build its file's name); an empty title when the library has none.
    std::function<GameRef(const QString& console, const QString& name)> game_of;
    /// Starts the game and loads the slot once it runs. False when it cannot be started.
    std::function<bool(const GameRef& game, const QString& console, int slot)> play;
    /// Shows a file or folder in the system's file manager.
    std::function<void(const QString& path)> reveal;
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
        QString key; ///< unique in its tab: console|game
        QString console, game, title, app_id, path, app;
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

    DictionaryPanel::Style style;
    QLineEdit* search;
    bool active{};
    int tab{States};
    QList<Row> states, saves, synced;
    QList<int> shown;
    QSet<QString> marked;
    QString current;
    QString anchor;
    QString console; ///< the console filter's key, empty for all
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
