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

/// Text on a baseline; `align` 0 from x, 1 ending at x, 2 centred on x. Returns its width.
inline double Put(QPainter& p, const QFont& font, double x, double baseline, const QString& text, const QColor& colour, int align = 0) {
    p.setFont(font);
    p.setPen(colour);
    const double width = QFontMetricsF(font).horizontalAdvance(text);
    p.drawText(QPointF(align == 1 ? x - width : align == 2 ? x - width / 2 : x, baseline), text);
    return width;
}

/// The text cut to a width with "…".
[[nodiscard]] inline QString Fit(const QString& text, const QFont& font, double width) {
    return QFontMetricsF(font).elidedText(text, Qt::ElideRight, std::max(0.0, width));
}

} // namespace Home
