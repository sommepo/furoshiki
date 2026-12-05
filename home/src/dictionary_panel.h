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
#include "dictionary_shelf.h"

class QLineEdit;

namespace Home {

/**
 * Settings › Dictionaries (the maintainer, 2026-11-23: built for a hundred dictionaries and more,
 * "a hybrid approach between something winui feeling and furoshiki feeling which allows for
 * powerful mass edits"). A dense list in the page's colours and type, over the page's place for
 * rows: a search that filters as it is typed, the kinds and on or off as filters, a row a
 * dictionary (marked or not, its place in the lookup order, title, kind, entries, pictures, on
 * or off), and what can be done to the marked ones at once. The mouse works it as a list on a
 * computer does (Ctrl and Shift with a click, dragging to change the order); the page hands it its
 * keys, so a keyboard and a controller work it too (Key).
 */
class DictionaryPanel : public QWidget {
public:
    /// The page's look: colours, and faces at the sheet's sizes (painted scaled).
    struct Style {
        QColor ground, raised, ink, muted, accent, rule;
        QFont row, mono, mono_small, head;
        double scale{1}; ///< The window's pixels for one of the sheet's
    };

    DictionaryPanel(QWidget* parent, DictionaryShelf* shelf);

    void SetStyle(const Style& style);
    /// Whether the rows have the page's keys (the sections at the left have them otherwise).
    void SetActive(bool active);
    /// The shelf's list changed: read again, the marks and the row in hand kept where they still are.
    void Reload();
    /// A key the page hands on (a keyboard's or a controller's); false where it is not this list's.
    bool Key(int key);
    /// The line of keys the page's foot shows while the rows have the keys.
    [[nodiscard]] QList<QPair<QString, int>> KeyHints() const;

    /// For page scripts: the search typed, a kind chosen by its name, a click at a place of the
    /// sheet (its modifiers "ctrl" or "shift").
    void Search(const QString& text);
    void ChooseKind(const QString& kind);
    /// The type given to what is marked (else the row in hand), as the actions' Type… does:
    /// "words", "grammar", "kanji", "names", or anything else for automatic.
    void SetType(const QString& type);
    /// What the marked (else the row in hand) are on Anki cards, as the actions' Anki cards… does:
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
    /// Those of `ids` whose type the user may choose (the popup's tab for their entries).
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
    void Actions();
    void Play(int which) const;
    void Keep(); ///< The row in hand inside the rows shown
    [[nodiscard]] int Rows() const;    ///< How many rows the list shows at once
    /// The import box over the list (an import running, or its result not yet put away), and
    /// where the column heads and the rows stand under it.
    [[nodiscard]] double Banner() const;
    [[nodiscard]] double HeadTop() const;
    [[nodiscard]] double ListTop() const;
    [[nodiscard]] int RowAt(double y) const;
    [[nodiscard]] QPointF Sheet(const QPointF& at) const;
    void PlaceSearch();
    /// The toolbar's two widest buttons' words, short where the room is tight (`tight`).
    [[nodiscard]] static QString UpdatesWord(bool short_words);
    [[nodiscard]] static QString RecommendedWord(bool short_words);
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
    QString cards; ///< A card category as a filter ("monolingual", "bilingual", "exclude"), or empty: any
    int first{};       ///< The first row shown
    QList<Hit> hits;
    int hover_hit{-1};
    int hover_row{-1};
    /// The column of the cell under the pointer when that cell's row is one of several marked:
    /// the same cell of every marked row is lit, as a click there sets them all (a Column, or -1).
    int hover_column{-1};
    bool tight{}; ///< The toolbar's words short, so that the search keeps room (PlaceSearch)
    // A drag of rows to another place in the order.
    QPointF press_at;
    qint64 press_id{-1};
    bool dragging{};
    int drop_gap{-1};
    bool drag_said{};
    // The drag drawn live (the maintainer, 2026-12-05: "dragging dict order on android is easier
    // than on windows"): the rows taken follow the pointer, the others slide aside to show where
    // they will land, and the list scrolls by itself while the pointer is held at either end.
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
    QTimer converting_check;
    bool problems_open{}; ///< The last import's problems, in full, over the list
    bool updates_open{};  ///< Pending dictionary updates previewed before installing
    // Each dictionary shown as it comes in (the maintainer's recording, 2026-11-23): what was there
    // when the import began, and what came since, marked NEW until the result is put away.
    bool importing{};
    QSet<qint64> before_import;
    QSet<qint64> arrived;
    // Changing the order (the maintainer, 2026-11-23: "a brilliant way of reordering dictionaries
    // on all platforms"): a move mode for keys and a controller, dragging (with a filter too), a
    // sort by kind, and undo.
    void Reordered(const QList<qint64>& order); ///< Writes the order, the one before kept for undo
    void BeginMove();
    void EndMove(bool keep);
    bool MoveKey(int key);
    void SortByKind();
    void Undo();
    bool moving{};
    QList<qint64> moving_ids;  ///< The rows being moved
    QList<qint64> moving_from; ///< The order when the move began, put back by Esc
    QList<qint64> undo_order;  ///< The order before the last change; empty: nothing to undo
    bool undone{};             ///< The last change was undone: the link puts it back
};

/**
 * The old dictionary file's dictionaries moved into the dictionary engine, as a strip pinned at
 * the foot of the program's window while it lasts (the maintainer, 2026-11-23: "a converting
 * dictionaries progress bar pinned at the bottom while this happens"): how many of all, the one
 * being moved, a rule that fills. It looks every half second and goes when the move is done.
 */
class DictionaryConversionStrip : public QWidget {
public:
    DictionaryConversionStrip(QWidget* parent, DictionaryShelf* shelf);
    /// The page's look (its colours, and faces at the sheet's sizes); its height follows `scale`.
    void SetStyle(const DictionaryPanel::Style& style);
    /// Starts looking, and shows itself while dictionaries are being moved.
    void Watch();
    /// Hidden while the modal conversion box is up so the strip never raises over it.
    void SetSuppressed(bool suppressed);
    /// Its place at the foot of its parent.
    void Place();
    /// A click on it (the box that says the move brought back).
    std::function<void()> clicked;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    DictionaryShelf* shelf;
    DictionaryPanel::Style style;
    DictionaryConversion now;
    QTimer ticks;
    bool suppressed{};
};

} // namespace Home
