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
 * Settings › Anki › Anki setup overlay rendered in Furoshiki's native UI style (replaces the
 * fallback ReaderUi::RunAnkiSetupDialog once the page theme is initialized). Queries AnkiConnect
 * automatically on open to pre-select a deck, note type, and field mappings; less common options
 * (URL, API key, tags, duplicate handling) live under More. Field values can be edited inline or
 * chosen from a list of template markers with descriptions.
 *
 * Changes are persisted only on Save. AnkiConnect requests run on a background thread so the UI
 * stays responsive.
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
    /// Queries AnkiConnect for decks, note types, and field names. When `quiet` is true (initial
    /// auto-connect on open), a missing Anki connection is shown as a soft hint rather than an error.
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
    /// The waiting cards that need an answer (Anki refused one, or its picture or sound is
    /// gone): the list of them, one card's choices, and a choice carried out.
    void AskPending();
    void AskPendingAnswer(int index);
    void AnswerPending(const QString& id, int answer);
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

    /// One waiting card that needs an answer, as ReaderUi::Miner::PendingCards gives it.
    struct PendingCard {
        QString id, title, deck, refused;
        bool missing_picture{}, missing_clip{};
    };
    QList<PendingCard> pending;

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
