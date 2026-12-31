// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QHash>
#include <QList>
#include <QPointF>
#include <QSet>
#include <QStringList>
#include <QWidget>
#include "dictionary_panel.h"
#include "filter_menu.h"
#include "script_shelf.h"

class QLineEdit;

namespace Home {

/**
 * Settings › Game scripts page, styled to match DictionaryPanel. Lists all games across consoles
 * with their script status (built-in, installed, update available, not installed, or custom),
 * VNDB names dictionary status, and box/spine art status, supporting selection and batch actions.
 */
class ScriptsPanel : public QWidget {
public:
    ScriptsPanel(QWidget* parent, ScriptShelf* shelf);

    void SetStyle(const DictionaryPanel::Style& style);
    void SetActive(bool active);
    void Reload();
    void RefreshArt();
    bool Key(int key);
    [[nodiscard]] QList<QPair<QString, int>> KeyHints() const;
    /// Filters to a single console key, or shows all consoles when empty.
    void ChooseConsole(const QString& key);
    void Search(const QString& text);
    void ClickAt(const QPointF& sheet, const QString& modifiers);

    std::function<void(const QString& title, const QStringList& said, int now, std::function<void(int)> take)> ask;
    std::function<void(int sound)> sound;
    std::function<void()> entered;
    std::function<void(const QString&)> say;
    /// Returns whether a game has cover and spine art (built-in or fetched).
    std::function<std::pair<bool, bool>(const QString& id)> art;
    /// Queues sequential box art lookups for the given games.
    std::function<void(const QList<ScriptGame>& games)> fetch_art;
    /// Cancels queued box art lookups.
    std::function<void()> cancel_art;
    /// Returns box art lookup progress as (done, total).
    std::function<std::pair<int, int>()> art_work;
    /// Returns a game's English title from its title record for search matching.
    std::function<QString(const QString& id)> english;
    /// Opens a file chooser to install local script files.
    std::function<void()> files_ask;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    enum State { AnyState, InLibrary, NotInLibrary, NoScript, NoNames, NoArt, Updates };
    struct Hit {
        QRectF area;
        std::function<void()> act;
    };

    void Filter();
    [[nodiscard]] std::pair<bool, bool> ArtOf(const QString& id) const;
    [[nodiscard]] QStringList Target() const;
    [[nodiscard]] QList<ScriptGame> TargetGames() const;
    [[nodiscard]] const ScriptGame* GameOf(const QString& id) const;
    [[nodiscard]] const ScriptGame* DiscOf(const QString& id) const;
    void SetCurrent(int shown_index, bool extend);
    void ToggleMark(const QString& id);
    void MarkAll(bool on);
    void Install(const QStringList& ids);
    void Names(const QStringList& ids);
    void Art(const QList<ScriptGame>& games);
    void AskRemove(const QStringList& ids);
    void Actions();
    void Play(int which) const;
    void Keep();
    [[nodiscard]] int Rows() const;
    [[nodiscard]] int RowAt(double y) const;
    [[nodiscard]] QPointF Sheet(const QPointF& at) const;
    void PlaceSearch();
    [[nodiscard]] double Width() const;
    [[nodiscard]] double Height() const;

    ScriptShelf* shelf;
    DictionaryPanel::Style style;
    QLineEdit* search;
    bool active{};
    QList<ScriptGame> all; ///< A row a game: a game of several discs once (its disc in the library, else its first)
    QHash<QString, ScriptGame> by_id; ///< Every individual disc's metadata (so multi-disc actions don't drop Disc 2+)
    QHash<QString, QStringList> discs; ///< A row's game ID -> every disc's ID
    mutable QHash<QString, std::pair<bool, bool>> art_cache;
    QList<int> shown;
    QSet<QString> marked;
    QString current;
    QString anchor;
    QString console; ///< The console filter's key, empty for all
    FilterMenu menu; ///< Chooses it
    State state{AnyState};
    int first{};
    QList<Hit> hits;
    int hover_hit{-1};
    int hover_row{-1};
    bool problems_open{};
    bool asked_lists{};
};

} // namespace Home
