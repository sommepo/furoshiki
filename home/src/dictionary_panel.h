// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QColor>
#include <QFont>
#include <QHash>
#include <QList>
#include <QPointF>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QWidget>
#include "ask_card.h"
#include "dictionary_shelf.h"
#include "filter_menu.h"
#include "order_history.h"
#include "page_theme.h"

class QLineEdit;
class QPainter;

namespace Home {

/**
 * Settings › Dictionaries panel designed for large collections (100+ dictionaries) with dense
 * mass-editing workflows in Furoshiki's native style. Supports live search, kind and status
 * filters, multi-select (Ctrl/Shift-click) for bulk edits, drag-and-drop reordering, and full
 * keyboard/controller navigation via Key().
 */
class DictionaryPanel : public QWidget {
public:
    /// The page's look: colours, and faces at the sheet's sizes (painted scaled).
    struct Style : ThemeColours {
        QFont row, mono, mono_small, head;
        QFont heading; ///< The look's own face, for a page's name
        double scale{1}; ///< The window's pixels for one of the sheet's
    };

    DictionaryPanel(QWidget* parent, DictionaryShelf* shelf);

    void SetStyle(const Style& style);
    /// Whether the rows have the page's keys (the sections at the left have them otherwise).
    void SetActive(bool active);
    /// Reloads the dictionary list from the shelf while preserving current selection and focus.
    void Reload();
    /// A key the page hands on (a keyboard's or a controller's); false where it is not this list's.
    bool Key(int key);
    /// The line of keys the page's foot shows while the rows have the keys.
    [[nodiscard]] QList<QPair<QString, int>> KeyHints() const;

    /// For page scripts: the search typed, a kind chosen by its name, a click at a place of the
    /// sheet (its modifiers "ctrl" or "shift").
    void Search(const QString& text);
    void ChooseKind(const QString& kind);
    /// Sets the popup type for marked dictionaries (or the focused row):
    /// "words", "grammar", "kanji", "names", or anything else for automatic.
    void SetType(const QString& type);
    /// Sets the Anki card category for marked dictionaries (or the focused row):
    /// "monolingual", "bilingual", "exclude", "none", or anything else for automatic.
    void SetCards(const QString& category);
    void ClickAt(const QPointF& sheet, const QString& modifiers);
    void HoverAt(const QPointF& sheet); ///< The pointer moved there, no button held (a page script's)
    void DragAt(const QPointF& from, const QPointF& to);
    /// A drag taken at `from` and held at `to` (page scripts: a picture of it, a wait while it scrolls).
    void HoldAt(const QPointF& from, const QPointF& to);
    /// The drag held let go where it is.
    void Release();

    /// The page's choices over the window (HomeWindow::OpenChoices).
    std::function<void(const QString& title, const QStringList& said, int now, std::function<void(int)> take)> ask;
    /// 0 a move, 1 a choice taken, 2 back, 3 refused.
    std::function<void(int sound)> sound;
    /// The import's chooser (files or a folder).
    std::function<void()> import_ask;
    /// A file chosen for the setup (`save`: where to write it), handed to `take`; nothing if none is.
    std::function<void(bool save, std::function<void(const QString&)> take)> setup_file;
    /// The dictionaries' setup written to `path`, or read from it and applied (dictionary_setup.h).
    void ExportSetup(const QString& path);
    void ImportSetup(const QString& path);
    /// A click on the list: it has the page's keys now.
    std::function<void()> entered;
    std::function<void(const QString&)> say;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    enum Kind { Words, Grammar, Kanji, Frequency, Pitch, Names, KindCount };
    enum State { AnyState, OnOnly, OffOnly };
    struct Hit {
        QRectF area; ///< In the sheet's units, from the panel's corner
        std::function<void()> act;
        int column{-1};  ///< A row's cell (a Column), or -1
        qint64 id{-1};   ///< That row's dictionary
    };
    /// The cells a click sets, for one row or every marked one.
    enum Column { PopupColumn, LanguageColumn, CollapsibleColumn, SwitchColumn };

    [[nodiscard]] static Kind KindOf(const DictionaryEntry& entry);
    [[nodiscard]] static QString KindName(Kind kind);
    /// Filters `ids` to dictionaries whose popup tab type can be configured.
    [[nodiscard]] QList<qint64> TypeTarget(const QList<qint64>& ids) const;
    /// Asks the type of those: Automatic, Words, Grammar, Kanji, Names.
    void AskType(const QList<qint64>& ids);
    /// Asks how those stand in the popup: Automatic, Always expanded, Always collapsed.
    void AskFold(const QList<qint64>& ids);
    /// CHECK FOR UPDATES with no dictionary that knows where its updates are: import them again.
    void AskReimport();
    /// One dictionary's own name in the popup (css false) or its own CSS, typed in a small window.
    void AskOwn(qint64 id, bool css);
    /// Those of `ids` that have definitions a card could take.
    [[nodiscard]] QList<qint64> CardsTarget(const QList<qint64>& ids) const;
    [[nodiscard]] bool CardsUsed() const;
    /// Asks what those are on Anki cards: Automatic, No category, Monolingual, Bilingual, Never on cards.
    void AskCards(const QList<qint64>& ids);
    void Filter();
    [[nodiscard]] QList<qint64> Target() const;
    [[nodiscard]] QList<qint64> Order() const; ///< The others' order, names dictionaries left out
    [[nodiscard]] const DictionaryEntry* EntryOf(qint64 id) const;
    void SetCurrent(int shown_index, bool extend);
    void ToggleMark(qint64 id);
    void MarkAll(bool on);
    void Switch(const QList<qint64>& ids, bool on);
    void Move(const QList<qint64>& ids, int how, int steps = 1); ///< -1 up, 1 down, -2 to the top, 2 to the bottom
    void DropAt(const QList<qint64>& ids, int gap); ///< Before the shown row `gap` (its count: at the end)
    void AskDelete(const QList<qint64>& ids);
    /// The recommended dictionaries with their sizes, each one to choose, before anything is fetched.
    void AskRecommended();
    /// Files that are other editions of installed dictionaries: which are replaced.
    void AskReplace(const QList<DictionaryReplace>& found, ReplaceAnswer take);
    /// A question on a card over the window.
    void Card(AskCard::Question question, std::function<void()> yes = {});
    void Actions();
    void Play(int which) const;
    void Keep(); ///< Scrolls to keep the focused row visible
    [[nodiscard]] int Rows() const;    ///< How many rows the list shows at once
    /// Nothing installed and nothing coming in: the page says what to do instead of a table.
    [[nodiscard]] bool Empty() const;
    void PaintEmpty(QPainter& p, int names); ///< `names`: how many names dictionaries games installed
    void PressEmpty(int which); ///< Its buttons: 0 downloads, 1 imports
    /// The box over the list while work is going on, or for what an import could not take, and
    /// where the filters, the column heads and the rows stand under it.
    [[nodiscard]] double Banner() const;
    [[nodiscard]] double ChipsTop() const;
    [[nodiscard]] double HeadTop() const;
    [[nodiscard]] double ListTop() const;
    [[nodiscard]] int RowAt(double y) const;
    [[nodiscard]] QPointF Sheet(const QPointF& at) const;
    void PlaceSearch();
    [[nodiscard]] double Width() const;
    [[nodiscard]] double Height() const;

    DictionaryShelf* shelf;
    Style style;
    QLineEdit* search;
    bool active{};
    QList<DictionaryEntry> all;
    QHash<qint64, Kind> kinds;
    QHash<qint64, int> places; ///< Place in the lookup order, from 1 (names dictionaries none)
    QList<int> shown;          ///< Indexes into `all`
    QSet<qint64> marked;
    qint64 current{-1};
    qint64 anchor{-1}; ///< Where a Shift range starts
    int kind{-1};      ///< A Kind, or -1: all but the names dictionaries
    State state{AnyState};
    FilterMenu kind_menu, cards_menu; ///< Choose what kind and which language
    [[nodiscard]] bool MenuOpen() const { return kind_menu.Open() || cards_menu.Open(); }
    QString cards; ///< A card category as a filter ("monolingual", "bilingual", "exclude"), or empty: any
    int first{};       ///< The first row shown
    QList<Hit> hits;
    int hover_hit{-1};
    int hover_row{-1};
    /// The column of the cell under the pointer when that cell's row is one of several marked:
    /// the same cell of every marked row is lit, as a click there sets them all (a Column, or -1).
    int hover_column{-1};
    bool tight{};   ///< The toolbar's words short, so that the search keeps room (PlaceSearch)
    bool wrapped{}; ///< Its switches on a line of their own under the filters, for large text
    int empty_at{}; ///< The empty page's button in hand
    // A drag of rows to another place in the order.
    QPointF press_at;
    qint64 press_id{-1};
    bool dragging{};
    int drop_gap{-1};
    bool drag_said{};
    // Live drag-reordering state: dragged rows track the pointer, remaining rows animate aside to
    // open a drop gap, and the list auto-scrolls near the top and bottom edges.
    QList<qint64> drag_ids;      ///< The rows taken: the marked ones with the one pressed, else that one
    QList<qint64> drag_rest;     ///< The shown rows without them, in order
    int rest_gap{-1};            ///< Where in `drag_rest` they will land
    double drag_y{};             ///< The pointer's height in the sheet
    double drag_grab{};          ///< Where in its row the row pressed was taken
    QHash<qint64, double> slide; ///< Each row's drawn place, in rows, easing to its own
    QTimer drag_tick;            ///< While dragging: the scroll and the rows' places, by the clock
    qint64 drag_last{};          ///< The tick before, in milliseconds
    double scroll_carry{};       ///< Rows of scroll owed, between ticks
    void BeginDrag();
    void DragStep();
    void EndDrag(bool drop); ///< The rows set down where the gap is (drop), or put back
    [[nodiscard]] int DragSlots() const { return static_cast<int>(drag_rest.size()) + 1; }
    bool problems_open{}; ///< The last import's problems, in full, over the list
    bool updates_open{};  ///< Pending dictionary updates previewed before installing
    // Tracks dictionaries present before an import started so newly imported ones appear live with
    // a NEW badge, until the next import or until the page is left.
    bool importing{};
    QSet<qint64> before_import;
    QSet<qint64> arrived;
    // Reordering operations: keyboard/controller move mode, drag-and-drop (including while
    // filtered), sort by kind, undo and redo of each change since the page was opened.
    void Reordered(const QList<qint64>& order); ///< Writes the order, the one before kept for undo
    void BeginMove();
    void EndMove(bool keep);
    bool MoveKey(int key);
    void SortByKind();
    void Undo();
    void Redo();
    /// The list as a column's head sorts it, for looking only: the order a lookup goes in (the
    /// # column) is not changed. A second click on the same head turns it round; while it is
    /// sorted, rows are not moved.
    enum SortColumn { ByPlace, ByTitle, ByKind, ByCards, ByFold, ByEntries, ByPictures, ByOn };
    SortColumn sort_by{ByPlace};
    bool sort_down{};
    void SortBy(SortColumn column);
    bool moving{};
    QList<qint64> moving_ids;  ///< The rows being moved
    QList<qint64> moving_from; ///< The order when the move began, put back by Esc
    OrderHistory history;
};

} // namespace Home
