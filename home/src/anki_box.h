// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <utility>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QStringList>
#include <QWidget>
#include "dictionary_panel.h"

class QLineEdit;

namespace Home {

/**
 * Settings › Anki › Anki setup, drawn as the program's pages are (the maintainer, 2026-12-04:
 * "we need to make the anki setup screens for handlebars etc in our native look"): a box over the
 * window in the page's colours and type, where a stock window stood (ReaderUi::RunAnkiSetupDialog,
 * which is still what opens before the pages have a look). It asks Anki by itself as it opens, so
 * a first setup is: open it, look at the deck, the note type and the fields it chose, Save. What
 * few users change (the address, the API key, tags, duplicates) is under More. A field's content
 * is typed in place, or taken from a list that says what each marker gives.
 *
 * Nothing is written before Save. Anki is asked on a thread of its own: the page never waits.
 */
class AnkiBox : public QWidget {
public:
    explicit AnkiBox(QWidget* parent);

    /// The page's look (its colours and faces); the box's size follows `scale`.
    void SetStyle(const DictionaryPanel::Style& style);
    /// Shown over the window, with what is saved. False while the pages have no look yet.
    bool Open();
    /// A key while it is shown (the program's keys and a controller's): true when it was its own.
    bool Key(int key);
    /// For page scripts: a click at a place of the box (its own units, from its corner), and a
    /// value given as if typed ("url", "key", "tags", "deck", "model", or "field:NAME").
    void ClickAt(const QPointF& at);
    void Set(const QString& what, const QString& value);

    /// Put away: saved or not.
    std::function<void(bool saved)> closed;
    /// 0 a move, 1 a choice taken, 2 back, 3 refused.
    std::function<void(int sound)> sound;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Hit {
        QRectF area; ///< In the box's units, from its corner
        std::function<void()> act;
        int field{-1}; ///< The field's row this belongs to, for the keys at the list's ends
    };
    struct Choice {
        QString said;
        QString note;
    };

    void Place();
    [[nodiscard]] QRectF Panel() const;
    [[nodiscard]] QPointF Box(const QPointF& at) const;
    [[nodiscard]] int HitAt(const QPointF& box) const;
    void Play(int which) const;
    void Close(bool saved);
    void Save();
    /// `work` on a thread of its own; what it returns is run here when it is done.
    void Run(std::function<std::function<void()>()> work);
    /// Anki asked for its decks, note types and the note type's fields. `quiet`: as the box
    /// opens, where an Anki that does not answer is no fault of the user's.
    void Connect(bool quiet);
    void ChooseModel(const QString& name);
    void TakeFields(const QStringList& names);
    void Suggest();
    [[nodiscard]] QStringList Fields() const;
    [[nodiscard]] QStringList CategoryLines() const;
    /// A value typed in place: the line put over `at` (the box's units).
    void Edit(const QString& what, const QRectF& at);
    void EndEdit(bool keep);
    void PlaceEdit();
    [[nodiscard]] QString ValueOf(const QString& what) const;
    void SetValue(const QString& what, const QString& value);
    /// A list to choose from, over the box.
    void Ask(const QString& title, const QList<Choice>& choices, int now, std::function<void(int)> take);
    void AskMarker(const QString& field, bool more);
    [[nodiscard]] int MenuRows() const;

    DictionaryPanel::Style style;
    QLineEdit* edit;
    QString editing; ///< What the line is for, empty: nothing is being typed
    QRectF edit_at;

    // What is shown, saved by Save alone.
    bool enabled{};
    QString url, key, deck, model, tags;
    bool duplicates{}, anywhere{}, update_existing{};
    QMap<QString, QString> mapping;
    QStringList field_order; ///< The note type's fields as Anki has them; empty: not asked yet
    QStringList decks, models;
    QList<std::pair<QString, QString>> dictionary_markers;
    QHash<QString, QStringList> of_category;

    QString status;
    bool trouble{};
    bool busy{};
    bool more{};
    bool changed{};
    bool leave_asked{};
    int first_field{};
    int field_rows{1}; ///< How many the list showed when last drawn

    QList<Hit> hits;
    int hover_hit{-1};
    int stop{-1}; ///< The hit the keys are on
    bool keys_on{};

    bool menu_on{};
    QString menu_title;
    QList<Choice> menu;
    int menu_now{};
    int menu_first{};
    std::function<void(int)> menu_take;
};

} // namespace Home
