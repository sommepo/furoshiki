// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// How the word being looked up is marked, wherever it is drawn on a computer: over the game's
// picture (ReaderOverlay), over a PC game's window (Furoshiki's OcrOverlay) and in Furoshiki's
// text panel (TextStrip). The style and colour are the settings' (ReaderSettings::WordMark,
// WordMarkColour); Android draws the same styles in ui/WordMarkLook.kt.

#include <algorithm>
#include <QColor>
#include <QList>
#include <QPainter>
#include <QRectF>
#include <QString>

namespace ReaderUi::WordMark {

/// The styles as the settings keep them; "outline" is the first and the default.
inline const QString Outline = QStringLiteral("outline");
inline const QString Underline = QStringLiteral("underline");
inline const QString Highlight = QStringLiteral("highlight");
inline const QString Marker = QStringLiteral("marker");
inline const QString None = QStringLiteral("none");

/// The colour named in the settings; "default" (or a name not known) is `fallback`, the colour
/// that surface had before there was a choice.
inline QColor ColourOf(const QString& name, const QColor& fallback) {
    struct Named {
        const char* name;
        QRgb rgb;
    };
    // The same names and values as Android's WordMarkLook.COLOURS.
    static constexpr Named Colours[] = {
        {"yellow", 0xFFFFD54F}, {"orange", 0xFFFF8A3D}, {"red", 0xFFFF5252},  {"pink", 0xFFFF6FB5},
        {"violet", 0xFFA58BFF}, {"blue", 0xFF4FA3FF},   {"cyan", 0xFF35D0E0}, {"green", 0xFF7BD86A},
        {"white", 0xFFF4F4F2},
    };
    for (const Named& colour : Colours) {
        if (name == QLatin1String(colour.name)) {
            return QColor::fromRgb(colour.rgb);
        }
    }
    QColor out = fallback;
    out.setAlpha(0xFF);
    return out;
}

/// Draws the marks (one rectangle a row of the word) in `style` and `colour`. `vertical`: the
/// text runs in columns, so a line or a marker stroke goes down the right of the characters.
/// `gap`: how far below (or right of) the characters an underline stands.
inline void Draw(QPainter& p, const QList<QRectF>& rows, const QString& style, const QColor& colour, bool vertical,
                 qreal gap = 2) {
    if (rows.isEmpty() || style == None) {
        return;
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QColor ink = colour;
    if (style == Outline) {
        ink.setAlpha(0xE6);
        p.setPen(QPen(ink, 2.0));
        p.setBrush(Qt::NoBrush);
        for (const QRectF& row : rows) {
            p.drawRoundedRect(row.adjusted(-1, -1, 1, 1), 3, 3);
        }
    } else if (style == Underline) {
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        for (const QRectF& row : rows) {
            // A little thicker for big characters, so that it is seen on a large screen.
            const qreal across = vertical ? row.width() : row.height();
            const qreal thick = std::clamp(across * 0.07, 2.5, 6.0);
            const QRectF line = vertical ? QRectF(row.right() + gap, row.top() + 0.5, thick, row.height() - 1)
                                         : QRectF(row.left() + 0.5, row.bottom() + gap, row.width() - 1, thick);
            p.drawRoundedRect(line, thick / 2, thick / 2);
        }
    } else if (style == Marker) {
        // A highlighter pen's stroke over the lower part of the characters.
        ink.setAlpha(0x80);
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        for (const QRectF& row : rows) {
            const QRectF stroke = vertical ? QRectF(row.left() + row.width() * 0.55, row.top(), row.width() * 0.5, row.height())
                                           : QRectF(row.left(), row.top() + row.height() * 0.55, row.width(), row.height() * 0.5);
            p.drawRoundedRect(stroke, 2, 2);
        }
    } else {
        // Highlight: a box over the whole word, the game's text seen through it.
        ink.setAlpha(0x66);
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        for (const QRectF& row : rows) {
            p.drawRoundedRect(row, 3, 3);
        }
    }
    p.restore();
}

} // namespace ReaderUi::WordMark
