// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The small drawing helpers every page of the program uses.

#include <algorithm>
#include <cmath>
#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPointF>
#include <QRectF>
#include <QString>

namespace Home {

/// `colour` with its opacity multiplied by `share` (0 to 1).
[[nodiscard]] inline QColor Faded(QColor colour, double share) {
    colour.setAlphaF(static_cast<float>(colour.alphaF() * std::clamp(share, 0.0, 1.0)));
    return colour;
}

/// Between two colours: 0 the first, 1 the second.
[[nodiscard]] inline QColor Mix(const QColor& from, const QColor& to, double share) {
    const double t = std::clamp(share, 0.0, 1.0);
    return QColor::fromRgbF(from.redF() + (to.redF() - from.redF()) * t, from.greenF() + (to.greenF() - from.greenF()) * t,
                            from.blueF() + (to.blueF() - from.blueF()) * t, from.alphaF() + (to.alphaF() - from.alphaF()) * t);
}

/// A move that starts fast and slows down: 0 to 1.
[[nodiscard]] inline double EaseOut(double t) {
    return 1 - std::pow(1 - std::clamp(t, 0.0, 1.0), 3);
}

/// Whether any of `area` can be seen: false only for what is outside the painter's clip, so that a
/// part of a page drawn again does not lay out the text of the rest.
[[nodiscard]] inline bool InClip(const QPainter& p, const QRectF& area) {
    return !p.hasClipping() || p.clipBoundingRect().intersects(area);
}

/// Where a line of text can have ink, with room for a glow round it.
[[nodiscard]] inline QRectF LineArea(const QFont& font, double left, double baseline, double width) {
    const double size = font.pixelSize() > 0 ? font.pixelSize() : font.pointSizeF() * 2;
    return {left - size - 6, baseline - size * 1.6 - 6, width + size * 2 + 12, size * 2.4 + 12};
}

/// Text on a baseline; `align` 0 from x, 1 ending at x, 2 centred on x. Returns its width.
inline double Put(QPainter& p, const QFont& font, double x, double baseline, const QString& text, const QColor& colour, int align = 0) {
    p.setFont(font);
    p.setPen(colour);
    const double width = QFontMetricsF(font).horizontalAdvance(text);
    const double left = align == 1 ? x - width : align == 2 ? x - width / 2 : x;
    if (InClip(p, LineArea(font, left, baseline, width))) {
        p.drawText(QPointF(left, baseline), text);
    }
    return width;
}

/// The text cut to a width with "…".
[[nodiscard]] inline QString Fit(const QString& text, const QFont& font, double width) {
    return QFontMetricsF(font).elidedText(text, Qt::ElideRight, std::max(0.0, width));
}

} // namespace Home
