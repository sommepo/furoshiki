// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <utility>
#include <vector>
#include <QByteArray>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <QList>
#include <QString>
#include "choice_picker.h"

namespace Home {

class VnGuides;

/// Where a playthrough guide stands: a section or a route of it, with its steps. Furochibi's
/// service says it (GET /api/guide), or VnGuides does.
struct GuidePlace {
    struct Step {
        QString id;
        QString text;
        QString note;
        QString group;
        bool done{};
        QString where; ///< The place in the game it is done (a room, a shop); empty: none given
    };
    QString slug;
    QString title;
    QString section;
    QString sub;
    QList<Step> steps; ///< The section's, in order
    struct Section {
        QString id;
        QString title;
        QList<Step> steps;
    };
    QList<Section> sections; ///< The whole guide, where it was asked for; else the section alone
    QString section_id;
    int done{};
    int total{};

    /// The service's answer read; an empty slug when it is none.
    [[nodiscard]] static GuidePlace Read(const QByteArray& json);
    /// A step as a row says it: its text on one line, its note after it.
    [[nodiscard]] static QString Line(const Step& step);
};

/**
 * Every step of the game's guide, over the game on the menus' card: a press checks a step or
 * unchecks it, and the list stays. A route of VN Guide's is done in order, so there a press goes to
 * that step: those before it are checked, it and those after it are not. The guides' service keeps
 * each step by itself, for the guides' page and Furochibi too.
 */
class GuideList : public ChoicePicker {
public:
    /// VN Guide's guide, which is open in `guides`.
    static GuideList* Open(QWidget* over, const Colours& colours, VnGuides* guides);
    /// The guide of `game_id` at `service`; `changed` is called when a step was kept there.
    static GuideList* Open(QWidget* over, const Colours& colours, const QString& service, const QString& game_id, std::function<void()> changed);

    /// VN Guide's guide has changed.
    void Refresh();
    bool Key(int key) override;
    /// The step in hand and how many there are, for the tests.
    [[nodiscard]] QString Said() const;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct Row {
        QString text;
        QString note;
        QString id; ///< Empty: a section's title
        bool done{};
        double y{};
        double height{};
    };
    using ChoicePicker::ChoicePicker;
    void Start();
    void Ask();
    void Fill(const GuidePlace& place);
    void Say(const QString& text);
    void Layout();
    void Choose(int index);
    /// The next step `by` rows on, past the titles; `from` itself where there is none.
    [[nodiscard]] int StepFrom(int from, int by) const;
    void Press(int index);
    void Send();
    [[nodiscard]] QRectF Card() const;
    [[nodiscard]] QRectF ListArea() const;
    [[nodiscard]] double Tall() const;
    [[nodiscard]] int RowAt(const QPointF& at) const;
    [[nodiscard]] QFont NoteFont() const;

    std::vector<Row> rows;
    QString said; ///< Said in place of the steps, or at the foot when one was not kept
    bool filled{};
    QPointer<VnGuides> own;
    QString service;
    QString game_id;
    QString slug;
    std::function<void()> changed;
    QList<std::pair<QString, bool>> unsent; ///< Sent one after another, in the order they were pressed
    bool sending{};
};

/**
 * The guide's next step over the game, small, in a corner: the first step of the section the
 * checklist stands at that is not ticked yet, with its note and how far the section is. Shown and
 * hidden by a key (Ctrl+Shift+G, or Select and L1); Ctrl+Shift+N (Select and R1) ticks the step
 * shown and the next one comes. Furochibi's service is asked again every half minute while shown, so a tick on
 * the phone or the guide's page is seen here. Without that service the guide is VnGuides'. Takes no pointer and no keyboard: the game keeps both.
 */
class GuideOverlay : public QWidget {
public:
    GuideOverlay();

    /// Shows the guide of `game_id` over `over` (the game's widget), or hides it if shown.
    void Toggle(QWidget* over, const QString& service, const QString& game_id);
    /// The same with VN Guide's guide, which is open in `guides`.
    void Toggle(QWidget* over, VnGuides* guides);
    /// The guide has changed: shows where it stands now.
    void Refresh();
    /// Ticks the step shown, if one is.
    void Done();
    void Close();
    [[nodiscard]] bool Shown() const {
        return isVisible();
    }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void Ask();
    void Place();
    [[nodiscard]] int NextStep() const;

    QPointer<QWidget> over;
    QString service;
    QString game_id;
    QPointer<VnGuides> own; ///< VN Guide's guide; none: the service's
    GuidePlace place;
    QString said; ///< While nothing is known: what to say instead
    bool asking{};
    QTimer* again{};
    QTimer* follow{};
};

} // namespace Home
