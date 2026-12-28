// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Colours and backgrounds written as CSS writes them, for the shelf's themes and the
// consoles' gradients.
//
// What is read of CSS: colours (#rgb, #rrggbb, rgb(), rgba(), transparent); linear-gradient and
// radial-gradient (an ellipse at a point, to its farthest corner), one layer or several after
// one another (the first on top), their stops in px or %.

#include <QColor>
#include <QList>
#include <QPointF>
#include <QSize>
#include <QString>

namespace Home {

/// One stop of a gradient: a colour and where it stands, in px or as a share of the
/// gradient's length (`percent`); a stop without a place has `place` < 0 (spread between its
/// neighbours, as CSS does).
struct Stop {
    QColor colour;
    double place{-1};
    bool percent{true};
};

/// One layer of a background.
struct Layer {
    enum Kind { Colour, Linear, Radial } kind{Colour};
    QColor colour;           ///< Colour
    double angle{180};       ///< Linear: in degrees, CSS's (0 up, 90 right)
    QPointF at{0.5, 0.5};    ///< Radial: the centre as shares of the box
    QList<Stop> stops;
};

/// A background: layers, the first on top.
struct Fill {
    QList<Layer> layers;
};

[[nodiscard]] QColor ParseColour(const QString& text, bool* ok = nullptr);
[[nodiscard]] Fill ParseFill(const QString& text);

/// The library fits inside 90% of the desktop's usable width and height.
[[nodiscard]] QSize FirstWindowSize(QSize room);

} // namespace Home
