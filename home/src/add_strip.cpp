// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "add_strip.h"

#include <algorithm>
#include <cmath>
#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>

namespace Home {

namespace {
constexpr int Row = 52, Second = 44, Edge = 24, Gap = 26, Tick = 26, TickGap = 6, FromTop = 22;
constexpr int Most = 900; ///< No wider than this, however long the text
const QString OcrLabel = QStringLiteral("START WITH OCR"), CancelLabel = QStringLiteral("CANCEL");

int Width(const QFont& face, const QString& text) {
    return static_cast<int>(std::ceil(QFontMetricsF(face).horizontalAdvance(text)));
}
} // namespace

AddStrip::AddStrip(const Look& look_)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus), look(look_) {
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    setMouseTracking(true);
    setWindowTitle(QStringLiteral("Furoshiki"));
}

void AddStrip::Say(const QString& heading_, int seen_, int wanted_, const QString& tool_, const QString& got_) {
    const QString line = QString(got_).replace(QLatin1Char('\n'), QLatin1Char(' '));
    if (heading == heading_ && seen == seen_ && wanted == wanted_ && tool == tool_ && got == line) {
        return;
    }
    heading = heading_;
    seen = seen_;
    wanted = wanted_;
    tool = tool_;
    got = line;
    Lay();
    update();
}

void AddStrip::Lay() {
    const int start = Width(look.link, OcrLabel), out = Width(look.link, CancelLabel);
    const int ticks = wanted > 0 ? wanted * Tick + (wanted - 1) * TickGap + Gap : 0;
    const int first = Edge + Width(look.heading, heading) + Gap + ticks + start + Gap + out + Edge;
    const int second = wanted > 0 ? Edge + Width(look.link, tool) + 16 + Width(look.text, got) + Edge : 0;
    // It grows with the text, and does not shrink back with each short line.
    const int room = std::max(320, std::min(Most, over.width() - 40));
    const int wide = std::max({std::min(first, room), std::min(second, room), wanted > 0 ? std::min(width(), room) : 0});
    const int tall = Row + (wanted > 0 ? Second : 0);
    cancel = QRect(wide - Edge - out - 8, 0, out + 8 + Edge, Row);
    ocr = QRect(cancel.left() - Gap - start, 0, start + 16, Row);
    const QRect place(over.center().x() - wide / 2, over.top() + FromTop, wide, tall);
    if (geometry() != place) {
        setGeometry(place);
    }
}

void AddStrip::PlaceOver(const QRect& game) {
    if (game.isEmpty()) {
        hide(); // the window is minimised, or is nowhere on this screen
        return;
    }
    over = game;
    Lay();
    if (!isVisible()) {
        show();
        raise();
    }
}

void AddStrip::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.fillRect(rect(), look.ink);
    p.fillRect(rect().adjusted(1, 1, -1, -1), look.ground);
    const auto put = [&](const QFont& face, double x, double middle, const QString& text, const QColor& colour) {
        const QFontMetricsF metrics(face);
        p.setFont(face);
        p.setPen(colour);
        p.drawText(QPointF(x, middle + metrics.capHeight() / 2), text);
        return metrics.horizontalAdvance(text);
    };
    double x = Edge;
    x += put(look.heading, x, Row / 2.0, heading, look.ink) + Gap;
    for (int i = 0; i < wanted; ++i) {
        p.fillRect(QRectF(x, Row / 2 - 2, Tick, 4), i < seen ? look.ink : look.rule);
        x += Tick + TickGap;
    }
    const auto link = [&](const QRect& area, const QString& text, bool on) {
        const double left = area.left() + 8, wide = put(look.link, left, Row / 2.0, text, look.ink);
        p.fillRect(QRectF(left, Row / 2 + 12, wide, 1), on ? look.ink : look.muted);
    };
    link(ocr, OcrLabel, lit == 1);
    link(cancel, CancelLabel, lit == 2);
    if (wanted > 0) {
        p.fillRect(QRectF(Edge, Row, width() - 2 * Edge, 1), look.rule);
        const double middle = Row + Second / 2.0;
        const double after = Edge + put(look.link, Edge, middle, tool, look.muted) + 16;
        if (got.isEmpty()) {
            put(look.link, after, middle, QStringLiteral("WAITING FOR TEXT"), look.muted);
        } else {
            put(look.text, after, middle, QFontMetricsF(look.text).elidedText(got, Qt::ElideRight, width() - Edge - after), look.ink);
        }
    }
}

void AddStrip::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (cancel.contains(event->position().toPoint())) {
        emit Cancelled();
    } else if (ocr.contains(event->position().toPoint())) {
        emit OcrChosen();
    }
}

void AddStrip::mouseMoveEvent(QMouseEvent* event) {
    const QPoint at = event->position().toPoint();
    const int on = ocr.contains(at) ? 1 : cancel.contains(at) ? 2 : 0;
    if (on != lit) {
        lit = on;
        setCursor(on != 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
}

void AddStrip::leaveEvent(QEvent* event) {
    lit = 0;
    update();
    QWidget::leaveEvent(event);
}

} // namespace Home
