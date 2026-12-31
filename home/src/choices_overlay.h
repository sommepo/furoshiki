// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <optional>
#include <vector>
#include <QElapsedTimer>
#include <QFont>
#include <QPixmap>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QWidget>
#include "backlog/choice_map.h"
#include "choice_picker.h"
#include "scene_store.h"

namespace Home {

/// What the program gives the choices of the game that is running: going back to one.
struct ChoicesHost {
    QString states; ///< Where the states kept at choices are; empty: this game cannot go back to one
    QString places; ///< Where the places kept before going back are
    bool on{};      ///< Whether states are being kept (ReaderSettings::ChoiceStates)
    std::function<void()> turn_on;
    /// Loads the state `state` that was kept at the choice `visit`; the place the game is at is kept first.
    std::function<void(qint64 visit, const QString& state)> back;
    /// Loads a place kept so.
    std::function<void(const Scenes::Scene& place)> to_place;
};

/**
 * Every choice a game gave, as a map from top to bottom (shared/backlog/choice_map.h), over the
 * backlog and on its card: the line before each choice, its answers, and the way that was taken.
 */
class ChoicesOverlay : public QWidget {
public:
    /// Over the backlog `over`, on its `card`, with its Japanese font and the game's picture behind it.
    static ChoicesOverlay* Open(QWidget* over, const QRectF& card, const ChoicePicker::Colours& colours, const QFont& japanese, const QPixmap& behind,
                                const QString& game, const QString& title, ChoicesHost host);

    bool Key(int key);
    void Notify(const QString& text);
    [[nodiscard]] bool Leaving() const {
        return leaving;
    }
    /// The game's picture came, or the window has another size.
    void Place(const QRectF& card, const QPixmap& behind);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    ChoicesOverlay(QWidget* over, const QRectF& card, const ChoicePicker::Colours& colours, const QFont& japanese, const QPixmap& behind,
                   const QString& game, const QString& title, ChoicesHost host);
    /// Reads the game's choices on a worker thread, and draws them.
    void Load();
    void LayoutRows();
    [[nodiscard]] QRectF ListRect() const;
    [[nodiscard]] double Unit() const {
        return colours.scale > 0 ? colours.scale : 1.0;
    }
    [[nodiscard]] double LaneX(int lane) const;
    [[nodiscard]] double TextLeft() const;
    [[nodiscard]] int StopAt(const QPointF& at) const;
    void PaintMap(QPainter& p) const;
    void Choose(int index);
    void Leave();
    void Animate();
    /// The chosen stop has a state to go back to.
    [[nodiscard]] bool CanGoBack() const;
    void AskBack();
    void AskPlace();
    /// `accept` or Cancel, over the page.
    void Ask(const QString& question, const QString& note, const QString& accept, std::function<void()> then);

    QRectF card;
    ChoicePicker::Colours colours;
    QFont answer_font, before_font, speaker_font, meta_font;
    QPixmap behind;
    QString game, title;
    ChoicesHost host;
    ChoiceMap::Map map;
    std::optional<Scenes::Scene> place;
    bool read{};
    std::vector<double> tops; ///< Each stop's, with the end of the last one behind them
    int chosen{};
    int hover{-1};
    double scroll_y{}, scroll_target{};
    QString notice;
    qint64 notice_until{};
    struct Hit {
        QRectF rect;
        int key{};
    };
    std::vector<Hit> hits;
    QPointer<ChoicePicker> question;
    QElapsedTimer clock;
    QTimer frames;
    qint64 ticked_at{}; ///< When the frame before was drawn
    bool leaving{};
    qint64 left_at{};
};

} // namespace Home
