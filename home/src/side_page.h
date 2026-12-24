// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QColor>
#include <QList>
#include <QRectF>
#include <QString>
#include <QWidget>
#include "dictionary_panel.h"

namespace Home {

/**
 * A page of settings over the whole window: what the settings change is shown live over most of
 * it, and a panel of rows stands at the right (the CRT filter's page, the popup's editor). This
 * class has the panel: where it stands, its rows as they are drawn, the keys and the mouse. The
 * page itself says what its rows are and draws the preview.
 */
class SidePage : public QWidget {
public:
    SidePage(QWidget* parent, QString title);

    virtual void SetStyle(const DictionaryPanel::Style& style);
    [[nodiscard]] bool IsOpen() const {
        return isVisible();
    }
    /// A key while it is up, the keyboard's or a controller's. Every key is its own.
    bool Key(int key);
    /// Where the preview stands in the window.
    [[nodiscard]] QRect PreviewArea() const;
    /// For page scripts: a click in the window's own units (1280 by 720).
    void ClickAt(const QPointF& sheet);

    std::function<void(int sound)> sound; ///< 0 a move, 1 a choice taken, 2 back, 3 refused
    std::function<void()> closed;

protected:
    /// A row as the panel draws it.
    struct Line {
        enum Kind {
            Steps,  ///< A value between two arrows
            Slider, ///< The same, and a line along the row that can be dragged
            Opens,  ///< Rows stand under it once it is taken
            Button, ///< Something Enter does; its value is a state at the right, if any
            Tick,   ///< On or off, a box
        };
        Kind kind{Button};
        QString label, value;
        double along{};   ///< A slider's place, 0 to 1
        bool on{};        ///< Opened, or ticked
        bool inner{};     ///< Under the row that opened it
        QList<QColor> colours; ///< A strip of colours along the row, each to be taken by a click
        int colour{-1};   ///< The one in use
    };
    [[nodiscard]] virtual int Count() const = 0;
    [[nodiscard]] virtual Line LineOf(int row) const = 0;
    virtual void Move(int step) = 0;                 ///< The row in hand, a step
    virtual void Take() = 0;                         ///< Enter on the row in hand
    virtual void Slide(int row, double along) = 0;   ///< A slider dragged to a place, 0 to 1
    virtual void TakeColour(int row, int colour);
    virtual void PaintPreview(QPainter& p) = 0;      ///< In the window's pixels, over black
    virtual void PointPreview(const QPointF& at);    ///< The pointer over the preview
    virtual void PaintPanel(QPainter&) {}            ///< Over the panel once drawn, in the window's pixels
    virtual void Resized() {}                        ///< The window has another size
    virtual void Left() {}                           ///< The page was closed

    [[nodiscard]] bool Dressed() const;              ///< Whether it knows the window's look yet
    void ShowPage();
    void Leave();
    void Play(int which) const;
    [[nodiscard]] double Scale() const;              ///< The window's pixels for one of the panel's units
    [[nodiscard]] QRectF PanelArea() const;          ///< In the window's pixels

    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

    DictionaryPanel::Style style;
    int at{1}; ///< The row in hand

private:
    void Place();
    [[nodiscard]] QRectF RowArea(int row) const;     ///< In the panel's units
    [[nodiscard]] QRectF ColourArea(int row, int colour, int count) const;
    [[nodiscard]] int RowAt(const QPointF& panel) const;
    [[nodiscard]] QPointF Panel(const QPointF& at) const;
    void DragTo(int row, double x);

    QString title;
    int hover{-1};
    int hover_arrow{};
    int dragging{-1};
};

} // namespace Home
