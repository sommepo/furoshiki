// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The strip over a game whose text hook is tested (wizard_wall.inc): what to do in the game, how
// many of the lines were seen, the text the hook gets, and the ways out. It stands at the top of the game's window, above it, and
// never takes the keyboard from the game.

#include <QColor>
#include <QFont>
#include <QRect>
#include <QWidget>

namespace Home {

class AddStrip : public QWidget {
    Q_OBJECT
public:
    struct Look {
        QFont heading, link, text;
        QColor ground, ink, muted, rule;
    };
    explicit AddStrip(const Look& look);
    /// What it says: the heading, `seen` of `wanted` lines (`wanted` 0: no lines yet), the hook
    /// engine's name and the text it got last.
    void Say(const QString& heading, int seen, int wanted, const QString& tool, const QString& got);
    /// Shows it at the top of the game's window (Qt's screen coordinates), and keeps it there.
    void PlaceOver(const QRect& game);

signals:
    void Cancelled();
    void OcrChosen();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void Lay();
    Look look;
    QString heading, tool, got;
    int seen{}, wanted{};
    QRect over, ocr, cancel;
    int lit{}; ///< The link under the pointer: 1 OCR, 2 Cancel
};

} // namespace Home
