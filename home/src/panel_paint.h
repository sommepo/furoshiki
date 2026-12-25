// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What the settings' tables and cards draw alike: a switch, a mark, the bar of the row in hand,
// and the theme's colours as small type can be read in them.

#include <algorithm>
#include <cmath>
#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QRectF>
#include "menu_text.h"
#include "page_theme.h"
#include "paint_util.h"

namespace Home {

/// How much larger a table's measures are for the menu text chosen: less than the text itself, which
/// has room to spare at the normal size.
[[nodiscard]] inline double Grown() {
    return 1 + (MenuText::Sizes[MenuText::chosen] - 1) * 0.72;
}

/// One of a table's measures, grown so.
[[nodiscard]] inline double U(double px) {
    return px * Grown();
}

/// A face at `px` of the sheet, as large as the chosen menu text makes it.
[[nodiscard]] inline QFont GrownFont(QFont font, double px, double spacing) {
    const double size = MenuText::Px(px);
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(size))));
    font.setLetterSpacing(QFont::AbsoluteSpacing, size * spacing);
    return font;
}

/// The baseline that puts a line of capitals in the middle of a row.
[[nodiscard]] inline double Middle(const QFont& font, double centre) {
    return centre + QFontMetricsF(font).capHeight() / 2;
}

/// How far two colours are apart in lightness, 1 (the same) to 21 (black and white): WCAG's measure.
[[nodiscard]] inline double Contrast(const QColor& a, const QColor& b) {
    const auto lightness = [](const QColor& colour) {
        const auto part = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
        return 0.2126 * part(colour.redF()) + 0.7152 * part(colour.greenF()) + 0.0722 * part(colour.blueF());
    };
    const double one = lightness(a), other = lightness(b);
    return (std::max(one, other) + 0.05) / (std::min(one, other) + 0.05);
}

/// The least that small type is read well at.
constexpr double ReadableContrast = 4.5;

/// The accent for small type: as it is where it stands out from the ground, else the nearest tint
/// of it towards the ink that does.
[[nodiscard]] inline QColor SmallAccent(const ThemeColours& theme) {
    for (double by = 0; by < 1; by += 0.05) {
        const QColor tint = Mix(theme.accent, theme.ink, by);
        if (Contrast(tint, theme.ground) >= ReadableContrast) {
            return tint;
        }
    }
    return theme.ink;
}

/// The ink of what is less than the rest (a row that is not installed): fainter, still readable.
[[nodiscard]] inline QColor SoftInk(const ThemeColours& theme) {
    for (double share = 0.62; share < 1; share += 0.03) {
        if (Contrast(Mix(theme.ground, theme.ink, share), theme.ground) >= ReadableContrast) {
            return Faded(theme.ink, share);
        }
    }
    return theme.ink;
}

/// The words on a button filled with the accent: the ground or the ink, whichever is read better.
[[nodiscard]] inline QColor OnAccent(const ThemeColours& theme) {
    return Contrast(theme.ground, theme.accent) >= Contrast(theme.ink, theme.accent) ? theme.ground : theme.ink;
}

/// The size of a switch, in the sheet's units.
constexpr double SwitchWide = 28, SwitchTall = 13;

/// A switch, on or off: the one look every page has for it.
inline void PaintSwitch(QPainter& p, const QRectF& pill, bool on, const ThemeColours& theme, bool enabled = true) {
    const double round = pill.height() / 2, knob = round - 2;
    p.setPen(Qt::NoPen);
    p.setBrush(on ? (enabled ? theme.accent : Faded(theme.accent, 0.5)) : Faded(theme.muted, 0.35));
    p.drawRoundedRect(pill, round, round);
    p.setBrush(on ? theme.ground : enabled ? theme.ink : Faded(theme.ink, 0.5));
    p.drawEllipse(QPointF(on ? pill.right() - round : pill.left() + round, pill.center().y()), knob, knob);
}

/// The box that marks a row of a table, for something done to several at once.
inline void PaintMark(QPainter& p, const QRectF& box, bool on, const QColor& rest, const ThemeColours& theme) {
    p.setPen(QPen(on ? theme.accent : rest, 1.2));
    p.setBrush(on ? QBrush(theme.accent) : QBrush(Qt::NoBrush));
    p.drawRect(box);
    if (on) {
        QPainterPath tick;
        tick.moveTo(box.left() + 2.5, box.center().y());
        tick.lineTo(box.left() + 4.8, box.bottom() - 2.5);
        tick.lineTo(box.right() - 2, box.top() + 2.5);
        p.setPen(QPen(theme.ground, 1.6));
        p.setBrush(Qt::NoBrush);
        p.drawPath(tick);
    }
}

/// The bar at the left of a table's row in hand; fainter while the keys are elsewhere.
inline void PaintRowBar(QPainter& p, double top, double tall, bool active, const ThemeColours& theme) {
    p.fillRect(QRectF(0, top, 3, tall), active ? theme.accent : Faded(theme.accent, 0.35));
}

} // namespace Home
