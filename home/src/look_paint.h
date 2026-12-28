// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Painting that Qt does not do by itself: a background of CSS gradient layers (look.h), a
// Gaussian blur of an image, and text cut to a width.

#include <QFont>
#include <QImage>
#include <QPainter>
#include "look.h"

namespace Home::Paint {

/// A Gaussian blur of an image in place (three box blurs), `sigma` in its pixels.
void Blur(QImage& image, double sigma);

/// A background in a box.
void PaintFill(QPainter& p, const QRectF& box, const Fill& fill);

/// The text cut to a width with "…".
[[nodiscard]] QString Fit(const QString& text, const QFont& font, double width);

} // namespace Home::Paint
