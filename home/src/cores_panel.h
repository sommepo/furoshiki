// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QList>
#include <QPointF>
#include <QSet>
#include <QWidget>
#include "ask_card.h"
#include "core_shelf.h"
#include "dictionary_panel.h"
#include "script_shelf.h"

class QLineEdit;

namespace Home {

/**
 * Settings › Cores, drawn as the Dictionaries and Game
 * scripts pages are: every core installed or offered, one row a core, filtered by kind and
 * state; a core's own page with its install, update, roll back and removal, and its games.
 */
class CoresPanel : public QWidget {
public:
    CoresPanel(QWidget* parent, CoreShelf* shelf);

    void SetStyle(const DictionaryPanel::Style& style);
    void SetActive(bool active);
    void Reload();
    bool Key(int key);
    [[nodiscard]] QList<QPair<QString, int>> KeyHints() const;
    void Search(const QString& text);
    /// A core's page, by its id; the list with none. A core that the program has loaded opens on
    /// its options (`options`), the rest on this page.
    void Open(const QString& id);
    /// This page of a core even when it has options: its install, update, licences and games.
    /// Back from it goes to the core's options again.
    void OpenDetails(const QString& id);
    /// Cached row and library game count for a console key (updated on Reload, safe to read during paint).
    [[nodiscard]] const CoreRow* RowForConsole(const QString& console) const;
    [[nodiscard]] int LibraryCount(const QString& console) const;
    void ClickAt(const QPointF& sheet);
    /// A zip the user chose to install: asked about first, as it did not come from the index.
    void AskFile(const QString& zip);

    std::function<void(const QString& title, const QStringList& said, int now, std::function<void(int)> take, const QString& note)> ask;
    std::function<void(int sound)> sound;
    std::function<void()> entered;
    std::function<void()> files_ask;
    /// Every game the Game scripts page knows (its console, in the library, with a script).
    std::function<QList<ScriptGame>()> games;
    /// The systems that the library's games are for, by their consoles' keys.
    std::function<QSet<QString>()> needed;
    /// The program's own licences (Settings › About › Open-source licences).
    std::function<void()> program_licences;
    /// A loaded core's options page, by its console's key: false when it has none here.
    std::function<bool(const QString& console)> options;
    /// Whether the first steps opened this page: Escape then goes back to them at once, whatever is
    /// marked, and lets an install go on.
    std::function<bool()> from_setup;
    /// Opens the Library filtered to this core's system.
    std::function<void(const QString& console, const QString& system)> open_library;
    /// Opens Settings › Game scripts filtered to this core's console.
    std::function<void(const QString& console)> open_scripts;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    enum Kind { AnyKind, Consoles, PcEngines };
    enum State { AnyState, Installed, NotInstalled, Updates };
    enum SortColumn { ByDefault, BySystem, ByCore, ByVersion, BySize, ByLibrary, BySupported, ByState };
    struct Hit {
        QRectF area;
        std::function<void()> act;
    };
    /// A game's row on a core's page: a game of several discs once.
    struct GameLine {
        QString title, id;
        bool in_library{}, supported{};
    };
    struct Counts {
        int in_library{}, supported{};
    };

    void Filter();
    void SortBy(SortColumn column);
    [[nodiscard]] static QString CheckWord(bool short_words);
    void CountGames();
    [[nodiscard]] const CoreRow* RowOf(const QString& id) const;
    [[nodiscard]] QString StateSaid(const CoreRow& row) const;
    void Primary(const CoreRow& row);
    void AskRemove(const CoreRow& row);
    void AskRemoveMany(const QStringList& ids);
    void InstallMany(const QStringList& ids);
    void ToggleMark(const QString& id);
    void MarkAll(bool on);
    /// Ticks the missing cores of the library's games, and no other.
    void SelectMissing();
    void MarksChanged();
    [[nodiscard]] QStringList Target() const;
    [[nodiscard]] QStringList RemovableOf(const QStringList& ids) const;
    [[nodiscard]] QStringList InstallableOf(const QStringList& ids) const;
    void AskRollBack(const CoreRow& row);
    /// A question on a card over the window.
    void Card(AskCard::Question question, std::function<void()> yes);
    void OpenLicences(const CoreRow& row);
    void OpenSource(const CoreRow& row);
    void Play(int which) const;
    void PaintList(QPainter& p);
    void PaintCore(QPainter& p, const CoreRow& row);
    /// Where the list's columns stand: as they were drawn, or by what is in them for large text.
    struct Columns {
        double core{}, version{}, size{}, library{}, supported{}, state{}; ///< Left edges; right ones from `size` to `supported`
        bool versions{true}; ///< There is room for the versions
    };
    [[nodiscard]] Columns LayColumns(double right) const;
    [[nodiscard]] int Rows() const;
    [[nodiscard]] double ListTop() const;
    [[nodiscard]] int RowAt(double y) const;
    [[nodiscard]] QPointF Sheet(const QPointF& at) const;
    [[nodiscard]] double Width() const;
    [[nodiscard]] double Height() const;
    void PlaceSearch();

    CoreShelf* shelf;
    DictionaryPanel::Style style;
    QLineEdit* search;
    bool active{};
    bool asked{};
    QList<CoreRow> all;
    QList<int> shown;          ///< Indexes into `all`, filtered
    QHash<QString, Counts> counts; ///< By console
    QHash<QString, QList<GameLine>> game_lines; ///< By console, library games first
    bool any_supported{};      ///< The scripts' lists are there to say what is supported
    Kind kind{AnyKind};
    State state{AnyState};
    SortColumn sort_by{ByDefault};
    bool sort_down{};
    bool tight{};
    QString current; ///< The list's chosen core
    QSet<QString> marked; ///< Cores ticked in the list
    CoreSpace marked_space; ///< What installing the ticked cores takes
    QStringList missing;    ///< The cores that the library's games have not got
    QString open;    ///< The core whose page is shown; empty for the list
    bool from_options{}; ///< `open` was opened from the core's options: back goes there
    void Back();
    int first{};
    int game_first{};
    QList<Hit> hits;
    int hover_hit{-1};
    int press_hit{-1};
    int hover_row{-1};
};

} // namespace Home
