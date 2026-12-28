// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QStringList>
#include <QWidget>
#include "anki/card_template.h"
#include "dictionary_panel.h"
#include "reader/qt/card_sample.h"

class QLineEdit;

namespace Home {

class CardPreview;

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

    /// Whether a console's cards get scene links, and that changed (as Save is pressed).
    std::function<bool(const QString& console)> scenes_on;
    std::function<void(const QString& console, bool on)> set_scenes_on;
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
        bool in_edit{}; ///< The line being typed in stays open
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
    /// Turning scene links on: what they are and the room they take, then the field for the link.
    void AskScenes();
    /// The field that gets the link, from the note type's; not the first, which Anki tells notes apart by.
    void AskSceneField();
    /// A switch for each console that can have scenes.
    void AskSceneConsoles(int now);
    [[nodiscard]] QString SceneField() const;
    /// Whether the text of `field` can be styled: not the first field, which Anki tells notes apart by.
    [[nodiscard]] bool Styled(const QString& field) const;
    /// Whether `field` has a looked-up word that can be styled apart from the rest.
    [[nodiscard]] bool HasWord(const QString& field) const;
    void ToggleStyle(const QString& field, bool word, const char* mark);
    /// The highlight's colours in a list; `then` runs when one was taken.
    void AskHighlight(const QString& field, bool word, std::function<void()> then);
    /// Every style in a list, for the keys and a controller.
    void AskStyle(const QString& field, bool word, int now);
    /// The waiting cards that need an answer (Anki refused one, or its picture or sound is
    /// gone): the list of them, one card's choices, and a choice carried out.
    void AskPending();
    void AskPendingAnswer(int index);
    void AnswerPending(const QString& id, int answer);
    [[nodiscard]] int MenuRows() const;
    /// The card that the setup shown here makes of a line (ReaderUi::FindCardSample), saved or not.
    void OpenPreview();
    void ClosePreview();
    /// The note type's templates are asked for with `templates`; the sample is an older line than `before`.
    void LoadPreview(bool templates, qint64 before);
    void ShowPreview();
    void PlacePreview();

    DictionaryPanel::Style style;
    QLineEdit* edit;
    QString editing; ///< What the line is for, empty: nothing is being typed
    QRectF edit_at;

    // What is shown, saved by Save alone.
    bool enabled{};
    QString url, key, deck, model, tags;
    bool duplicates{}, anywhere{}, update_existing{}, scenes{};
    QStringList scenes_off; ///< The consoles whose cards get no scene link
    bool scene_help{};      ///< The explanation of scene links stays up: its question mark was pressed
    QMap<QString, QString> mapping;
    QMap<QString, QString> styles; ///< Each field's style (Anki::FieldStyle), of those that have one
    QStringList field_order; ///< The note type's fields as Anki has them; empty: not asked yet
    QStringList decks, models;
    QList<std::pair<QString, QString>> dictionary_markers;
    QHash<QString, QStringList> of_category;

    QString status;
    bool trouble{};
    bool busy{};
    bool more{};
    bool style_word{true}; ///< The style buttons are for the looked-up word, not the whole field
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

    CardPreview* preview{}; ///< While the preview is open
    std::optional<ReaderUi::CardSample> sample;
    QList<Anki::CardType> card_types;
    std::string card_css;
    int card_type{};
};

} // namespace Home
