// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "side_page.h"
#include "paint_util.h"
#include "menu_text.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

namespace Home {

namespace {

// The panel, in the window's own units (a sheet 720 high).
constexpr double PanelLeast = 320, PanelMost = 400;
constexpr double EdgeLeft = 22, EdgeRight = 18;
constexpr double HeadLine = 44, FirstRow = 64, RowHeight = 42;
constexpr double ArrowWidth = 22, ValueWidth = 112;
constexpr double FootLine = 696;
/// A row's strip of colours: how high it can be clicked, and the colours' own heights.
constexpr double StripHeight = 16, ColourHeight = 7, ColourTaken = 13;

QFont Sized(QFont font, double px) {
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(MenuText::Px(px)))));
    return font;
}

/// Which arrow of a row is at x: -1, 1 or 0.
int ArrowAt(double x, double wide) {
    const double right = wide - EdgeRight;
    if (x >= right - ArrowWidth && x <= right) {
        return 1;
    }
    const double left = right - 2 * ArrowWidth - ValueWidth;
    return x >= left - 4 && x <= left + ArrowWidth + 4 ? -1 : 0;
}

} // namespace

SidePage::SidePage(QWidget* parent, QString title_) : QWidget(parent), title(std::move(title_)) {
    hide();
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus); // the page under it keeps the keys and hands them on (Key)
    setAttribute(Qt::WA_OpaquePaintEvent);
    parent->installEventFilter(this); // its size: the page covers the whole window
}

void SidePage::SetStyle(const DictionaryPanel::Style& style_) {
    style = style_;
    Place();
    update();
}

void SidePage::TakeColour(int, int) {}
void SidePage::PointPreview(const QPointF&) {}

bool SidePage::Dressed() const {
    return style.scale > 0 && style.ink.isValid();
}

void SidePage::ShowPage() {
    hover = dragging = -1;
    Place();
    show();
    raise();
}

void SidePage::Leave() {
    hide();
    Left();
    if (closed) {
        closed();
    }
}

void SidePage::Play(int which) const {
    if (sound) {
        sound(which);
    }
}

bool SidePage::Key(int key) {
    const int count = Count();
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down:
        at = (at + (key == Qt::Key_Up ? count - 1 : 1)) % std::max(1, count);
        hover = -1;
        Play(0);
        update();
        return true;
    case Qt::Key_Left:
        Move(-1);
        return true;
    case Qt::Key_Right:
        Move(1);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        Take();
        return true;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        Play(2);
        Leave();
        return true;
    default:
        return true;
    }
}

// ---- Where things are ----

double SidePage::Scale() const {
    return std::max(0.01, height() / 720.0);
}

QRectF SidePage::PanelArea() const {
    // The rest of the window beside a 4:3 picture as high as it; a quarter of a 16:9 one.
    const double s = Scale();
    const double wide = std::clamp(width() - height() * 4.0 / 3.0, PanelLeast * s, PanelMost * s);
    return QRectF(width() - wide, 0, wide, height());
}

QRect SidePage::PreviewArea() const {
    return QRectF(0, 0, PanelArea().left(), height()).toAlignedRect();
}

QRectF SidePage::RowArea(int row) const {
    // With many rows they stand closer, to stay clear of Back.
    const double height = std::min(RowHeight, (FootLine - 26 - FirstRow) / std::max(1.0, static_cast<double>(Count())));
    return QRectF(0, FirstRow + row * height, PanelArea().width() / Scale(), height);
}

QRectF SidePage::ColourArea(int row, int colour, int count) const {
    const QRectF area = RowArea(row).adjusted(EdgeLeft + 20, 0, -EdgeRight, 0);
    const double step = area.width() / std::max(1, count);
    return QRectF(area.left() + colour * step, area.bottom() - StripHeight, step, StripHeight);
}

QPointF SidePage::Panel(const QPointF& at_point) const {
    return QPointF((at_point.x() - PanelArea().left()) / Scale(), at_point.y() / Scale());
}

int SidePage::RowAt(const QPointF& panel) const {
    if (panel.x() < 0) {
        return -1;
    }
    for (int i = 0; i < Count(); ++i) {
        if (RowArea(i).contains(panel)) {
            return i;
        }
    }
    return -1;
}

void SidePage::Place() {
    if (parentWidget() != nullptr && geometry() != parentWidget()->rect()) {
        setGeometry(parentWidget()->rect());
        Resized();
    }
}

bool SidePage::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        Place();
    }
    return QWidget::eventFilter(watched, event);
}

// ---- Drawing ----

void SidePage::paintEvent(QPaintEvent* event) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const QRect preview = PreviewArea();
    p.fillRect(preview, Qt::black);
    p.save();
    PaintPreview(p);
    p.restore();
    if (preview.contains(event->rect())) {
        return;
    }

    const QRectF panel = PanelArea();
    const double s = Scale();
    p.setClipRect(panel);
    p.fillRect(panel, style.ground);
    p.translate(panel.topLeft());
    p.scale(s, s);
    p.fillRect(QRectF(0, 0, 1 / s, 720), style.rule);

    p.setPen(style.ink);
    p.setFont(style.heading.pixelSize() > 0 ? Sized(style.heading, 17) : Sized(style.mono, 17));
    p.drawText(QPointF(EdgeLeft + 8, HeadLine), title);

    const QFont value_face = Sized(style.mono, 12);
    for (int i = 0; i < Count(); ++i) {
        const Line line = LineOf(i);
        const QRectF area = RowArea(i).adjusted(EdgeLeft, 0, -EdgeRight, 0);
        const bool held = i == at;
        if (held) {
            QLinearGradient lit(area.left(), 0, area.left() + area.width() * 0.85, 0);
            lit.setColorAt(0, Faded(style.accent, 0.30));
            lit.setColorAt(1, Faded(style.accent, 0));
            p.fillRect(area, lit);
        } else if (i == hover) {
            p.fillRect(area, Faded(style.ink, 0.05));
        }
        p.fillRect(QRectF(area.left(), area.bottom() - 1, area.width(), 1), Faded(style.rule, 0.6));
        if (line.kind == Line::Slider) {
            p.fillRect(QRectF(area.left(), area.bottom() - 2, area.width() * line.along, 2), style.accent);
        }
        // A strip of colours takes the row's foot, and its words the room above it.
        const int colours = static_cast<int>(line.colours.size());
        const double middle_y = colours > 0 ? area.top() + (area.height() - StripHeight + 4) / 2 : area.center().y();
        for (int c = 0; c < colours; ++c) {
            const QRectF room = ColourArea(i, c, colours);
            const bool taken = c == line.colour;
            const double tall = taken ? ColourTaken : ColourHeight;
            const QRectF box(room.left() + 1, room.bottom() - 3 - tall, room.width() - 2, tall);
            p.fillRect(box, line.colours[c]);
            p.setPen(QPen(taken ? style.ink : Faded(style.ink, 0.35), 1));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        const QColor ink = held || i == hover ? style.ink : style.muted;
        const double left = area.left() + (line.inner ? 20 : 8);
        const QFont name_face = Sized(style.row, 14.5);
        p.setFont(name_face);
        p.setPen(ink);
        p.drawText(QPointF(left, middle_y + 5), line.label);

        if (line.kind == Line::Opens) {
            // An arrow that points down while the rows under it are open.
            const QPointF middle(area.right() - ArrowWidth / 2, area.center().y());
            QPainterPath arrow;
            if (line.on) {
                arrow.moveTo(middle + QPointF(-5, -2.5));
                arrow.lineTo(middle + QPointF(0, 2.5));
                arrow.lineTo(middle + QPointF(5, -2.5));
            } else {
                arrow.moveTo(middle + QPointF(-2.5, -5));
                arrow.lineTo(middle + QPointF(2.5, 0));
                arrow.lineTo(middle + QPointF(-2.5, 5));
            }
            p.strokePath(arrow, QPen(ink, 1.6));
            continue;
        }
        if (line.kind == Line::Button) {
            p.setFont(value_face);
            p.drawText(QRectF(left, area.top(), area.right() - 8 - left, area.height()), Qt::AlignRight | Qt::AlignVCenter, line.value.toUpper());
            continue;
        }
        if (line.kind == Line::Tick) {
            const QRectF box(area.right() - 8 - 14, area.center().y() - 7, 14, 14);
            if (line.on) {
                p.fillRect(box, style.accent);
                QPainterPath tick;
                tick.moveTo(box.left() + 3, box.center().y());
                tick.lineTo(box.left() + 6, box.bottom() - 3.5);
                tick.lineTo(box.right() - 2.5, box.top() + 3.5);
                p.strokePath(tick, QPen(style.ground, 1.8));
            } else {
                p.setPen(QPen(ink, 1.2));
                p.drawRect(box.adjusted(0.6, 0.6, -0.6, -0.6));
            }
            continue;
        }
        const double name_right = left + QFontMetricsF(name_face).horizontalAdvance(line.label) + 8;
        const double value_right = area.right() - ArrowWidth;
        const double value_left = std::max(name_right + ArrowWidth, value_right - ValueWidth);
        // A long value is set smaller before it is cut.
        QFont face = value_face;
        QString said = line.value.toUpper();
        for (double size = 11.5; size >= 9 && QFontMetricsF(face).horizontalAdvance(said) > value_right - value_left; size -= 0.5) {
            face = Sized(style.mono, size);
        }
        p.setFont(face);
        // A long name with something said after it ("Solarized dark · custom") keeps its end.
        said = QFontMetricsF(face).elidedText(said, said.contains(QStringLiteral(" · ")) ? Qt::ElideMiddle : Qt::ElideRight,
                                              value_right - value_left);
        p.drawText(QRectF(value_left, middle_y - 12, value_right - value_left, 24), Qt::AlignCenter, said);
        for (const int side : {-1, 1}) {
            const QPointF middle(side < 0 ? value_left - ArrowWidth / 2 : area.right() - ArrowWidth / 2, middle_y);
            QPainterPath arrow;
            arrow.moveTo(middle + QPointF(side * -2.5, -4.5));
            arrow.lineTo(middle + QPointF(side * 2.5, 0));
            arrow.lineTo(middle + QPointF(side * -2.5, 4.5));
            p.strokePath(arrow, QPen(i == hover && hover_arrow == side ? style.accent : ink, 1.5));
        }
    }

    p.setFont(Sized(style.mono, 12));
    p.setPen(hover == -2 ? style.ink : style.muted);
    p.drawText(QPointF(EdgeLeft + 8, FootLine), QStringLiteral("‹ BACK"));
    p.resetTransform();
    PaintPanel(p);
}

// ---- The mouse ----

void SidePage::DragTo(int row, double x) {
    const QRectF area = RowArea(row).adjusted(EdgeLeft, 0, -EdgeRight, 0);
    Slide(row, std::clamp((x - area.left()) / area.width(), 0.0, 1.0));
}

void SidePage::mousePressEvent(QMouseEvent* event) {
    event->accept();
    if (event->button() == Qt::BackButton || event->button() == Qt::RightButton) {
        Key(Qt::Key_Escape);
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF place = Panel(event->position());
    if (place.x() < 0) {
        PointPreview(event->position());
        return;
    }
    if (place.y() > FootLine - 22) {
        Key(Qt::Key_Escape);
        return;
    }
    const int row = RowAt(place);
    if (row < 0) {
        return;
    }
    at = row;
    const Line line = LineOf(row);
    const int arrow = ArrowAt(place.x(), PanelArea().width() / Scale());
    for (int c = 0; c < line.colours.size(); ++c) {
        if (ColourArea(row, c, static_cast<int>(line.colours.size())).contains(place)) {
            TakeColour(row, c);
            update();
            return;
        }
    }
    if (line.kind == Line::Slider && (arrow == 0 || place.y() > RowArea(row).bottom() - 10)) {
        dragging = row;
        DragTo(row, place.x());
    } else if (line.kind == Line::Slider || line.kind == Line::Steps) {
        Move(arrow < 0 ? -1 : 1);
    } else {
        Take();
    }
    update();
}

void SidePage::mouseMoveEvent(QMouseEvent* event) {
    event->accept();
    const QPointF place = Panel(event->position());
    if (dragging >= 0 && dragging < Count()) {
        DragTo(dragging, place.x());
        return;
    }
    const int before = hover, before_arrow = hover_arrow;
    hover = place.x() >= 0 && place.y() > FootLine - 22 ? -2 : RowAt(place);
    hover_arrow = hover >= 0 ? ArrowAt(place.x(), PanelArea().width() / Scale()) : 0;
    setCursor(hover == -1 ? Qt::ArrowCursor : Qt::PointingHandCursor);
    if (hover != before || hover_arrow != before_arrow) {
        update(PanelArea().toAlignedRect());
    }
    if (place.x() < 0) {
        PointPreview(event->position());
    }
}

void SidePage::mouseReleaseEvent(QMouseEvent* event) {
    event->accept();
    dragging = -1;
}

void SidePage::wheelEvent(QWheelEvent* event) {
    event->accept();
    const int row = RowAt(Panel(event->position()));
    const int turn = event->angleDelta().y() + event->angleDelta().x();
    if (row < 0 || turn == 0) {
        return;
    }
    if (const Line::Kind kind = LineOf(row).kind; kind != Line::Steps && kind != Line::Slider) {
        return;
    }
    at = row;
    Move(turn > 0 ? 1 : -1);
}

void SidePage::ClickAt(const QPointF& sheet) {
    const QPointF place(sheet.x() * width() / 1280.0, sheet.y() * height() / 720.0);
    QMouseEvent press(QEvent::MouseButtonPress, place, mapToGlobal(place), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    mousePressEvent(&press);
    QMouseEvent release(QEvent::MouseButtonRelease, place, mapToGlobal(place), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    mouseReleaseEvent(&release);
}

} // namespace Home
