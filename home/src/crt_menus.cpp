// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "crt_menus.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QPainter>
#include <QPointingDevice>
#include <QWheelEvent>
#include <QWidget>
#include <QWindow>
#include "crt_painter.h"

namespace Home {

namespace Crt = Reader::Crt;

CrtMenus::CrtMenus(QWidget* page_) : QGraphicsEffect(page_), page(page_) {
    setEnabled(false);
}

void CrtMenus::SetValues(const Crt::Values& values_) {
    const bool on = std::lround(values_[Crt::kScreen]) != Crt::ScreenOff && CrtPainter::Instance().Works();
    if (on == isEnabled() && values == values_) {
        return;
    }
    values = values_;
    setEnabled(on);
    if (on && window.isNull() && page->window()->windowHandle() != nullptr) {
        window = page->window()->windowHandle();
        window->installEventFilter(this);
    }
    update();
    page->update();
}

Crt::Values CrtMenus::Shown() const {
    Crt::Values now = values;
    if (clear && !clear().isEmpty()) {
        now[Crt::kCurvature] = 0;
    }
    return now;
}

void CrtMenus::draw(QPainter* painter) {
    QPoint at;
    const QPixmap painted = sourcePixmap(Qt::DeviceCoordinates, &at, QGraphicsEffect::NoPad);
    if (painted.isNull()) {
        return;
    }
    QElapsedTimer took;
    took.start();
    const QImage image = painted.toImage();
    QImage lit = CrtPainter::Instance().Draw(image, Shown(), {0, true}, image.size());
    if (lit.isNull()) {
        drawSource(painter);
        return;
    }
    lit.setDevicePixelRatio(painted.devicePixelRatio());
    painter->save();
    painter->setWorldTransform(QTransform());
    painter->drawImage(at, lit);
    if (const QRect own_picture = clear ? clear() : QRect(); !own_picture.isEmpty()) {
        painter->setClipRect(own_picture.translated(at));
        painter->drawPixmap(at, painted);
    }
    painter->restore();
    frame_ms = static_cast<double>(took.nsecsElapsed()) / 1e6;
}

QPointF CrtMenus::OnPage(const QPointF& at) const {
    const QPointF origin = page->mapTo(page->window(), QPointF(0, 0));
    if (page->width() <= 0 || page->height() <= 0) {
        return at;
    }
    const QPointF place = at - origin;
    float x = static_cast<float>(place.x() / page->width());
    float y = static_cast<float>(place.y() / page->height());
    if (x < 0 || x > 1 || y < 0 || y > 1) {
        return at;
    }
    Crt::FromScreen(Shown(), true, x, y);
    return origin + QPointF(std::clamp(static_cast<double>(x), 0.0, 1.0) * (page->width() - 1),
                            std::clamp(static_cast<double>(y), 0.0, 1.0) * (page->height() - 1));
}

bool CrtMenus::eventFilter(QObject* watched, QEvent* event) {
    if (watched != window || event == own || !isEnabled() || !page->isVisible()) {
        return QGraphicsEffect::eventFilter(watched, event);
    }
    const auto hand_on = [this, watched, event](QEvent& moved) {
        const QEvent* const before = std::exchange(own, &moved);
        QCoreApplication::sendEvent(watched, &moved);
        own = before;
        event->setAccepted(moved.isAccepted());
        return true;
    };
    switch (event->type()) {
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick: {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        const QPointF to = OnPage(mouse->position());
        QMouseEvent moved(mouse->type(), to, to, mouse->globalPosition() + to - mouse->position(), mouse->button(), mouse->buttons(),
                          mouse->modifiers(), mouse->source(), mouse->pointingDevice());
        moved.setTimestamp(mouse->timestamp());
        return hand_on(moved);
    }
    case QEvent::Wheel: {
        const auto* wheel = static_cast<QWheelEvent*>(event);
        const QPointF to = OnPage(wheel->position());
        QWheelEvent moved(to, wheel->globalPosition() + to - wheel->position(), wheel->pixelDelta(), wheel->angleDelta(), wheel->buttons(),
                          wheel->modifiers(), wheel->phase(), wheel->inverted(), wheel->source(), wheel->pointingDevice());
        moved.setTimestamp(wheel->timestamp());
        return hand_on(moved);
    }
    default:
        return QGraphicsEffect::eventFilter(watched, event);
    }
}

} // namespace Home
