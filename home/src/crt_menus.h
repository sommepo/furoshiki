// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QGraphicsEffect>
#include <QPointer>
#include <QRect>
#include "reader/core/crt.h"

class QWidget;

namespace Home {

/**
 * The CRT filter over the program's own pages (Settings, Display, CRT filter, Show in menus): a
 * page and whatever stands on it is painted as always, and the graphics card draws the filter
 * over the result, each time the page is painted and never otherwise. The glass bends the page a
 * little, so a pointer's place is brought back to what is seen there.
 */
class CrtMenus : public QGraphicsEffect {
public:
    /// For `page`, which takes the effect (QWidget::setGraphicsEffect) and keeps it.
    explicit CrtMenus(QWidget* page);

    /// The screen to show the pages on; off (ScreenOff) costs nothing.
    void SetValues(const Reader::Crt::Values& values);

    /// Where the page holds a picture that is filtered already, in its own measure, or nothing:
    /// left as it is, and the glass flat meanwhile so that its edge fits.
    std::function<QRect()> clear;

    /// What the filter took of the last frame, in milliseconds; 0 while it is off.
    [[nodiscard]] double FrameMs() const { return isEnabled() ? frame_ms : 0; }

protected:
    void draw(QPainter* painter) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    [[nodiscard]] Reader::Crt::Values Shown() const;
    [[nodiscard]] QPointF OnPage(const QPointF& at) const; ///< A place in the window as the page has it

    QWidget* page;
    Reader::Crt::Values values{};
    QPointer<QObject> window;
    double frame_ms{};
    const QEvent* own{}; ///< The event being handed on in another's place
};

} // namespace Home
