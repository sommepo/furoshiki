// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <cstring>
#include <QRegularExpression>
#include <QStringList>
#include "look.h"

namespace Home {

QColor ParseColour(const QString& given, bool* ok) {
    const QString text = given.trimmed().toLower();
    QColor colour;
    if (text == QStringLiteral("transparent")) {
        colour = QColor(0, 0, 0, 0);
    } else if (text.startsWith(QStringLiteral("rgb"))) {
        const int open = text.indexOf(QLatin1Char('(')), close = text.lastIndexOf(QLatin1Char(')'));
        QString inside = text.mid(open + 1, close - open - 1);
        inside.replace(QLatin1Char('/'), QLatin1Char(' '));
        const QStringList parts = inside.split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
        if (open > 0 && parts.size() >= 3) {
            const auto channel = [](const QString& part) {
                return part.endsWith(QLatin1Char('%')) ? part.chopped(1).toDouble() * 2.55 : part.toDouble();
            };
            const double alpha = parts.size() > 3 ? (parts[3].endsWith(QLatin1Char('%')) ? parts[3].chopped(1).toDouble() / 100
                                                                                           : parts[3].toDouble())
                                                  : 1.0;
            colour = QColor::fromRgbF(std::clamp(channel(parts[0]) / 255, 0.0, 1.0), std::clamp(channel(parts[1]) / 255, 0.0, 1.0),
                                      std::clamp(channel(parts[2]) / 255, 0.0, 1.0), std::clamp(alpha, 0.0, 1.0));
        }
    } else if (text.startsWith(QLatin1Char('#')) && (text.size() == 4 || text.size() == 5)) {
        // #rgb and #rgba: each digit twice.
        QString full = QStringLiteral("#");
        for (int i = 1; i < text.size(); ++i) {
            full += text[i];
            full += text[i];
        }
        colour = QColor::fromString(text.size() == 5 ? QStringLiteral("#") + full.right(2) + full.mid(1, 6) : full);
    } else if (text.startsWith(QLatin1Char('#')) && text.size() == 9) {
        // CSS puts the alpha last, Qt first.
        colour = QColor::fromString(QStringLiteral("#") + text.right(2) + text.mid(1, 6));
    } else {
        colour = QColor::fromString(text);
    }
    if (ok != nullptr) {
        *ok = colour.isValid();
    }
    return colour.isValid() ? colour : QColor(0, 0, 0, 0);
}

namespace {

/// Splits at the separators that are not inside brackets.
QStringList SplitTop(const QString& text, QChar separator = QLatin1Char(',')) {
    QStringList parts;
    QString part;
    int depth = 0;
    for (const QChar c : text) {
        if (c == QLatin1Char('(')) {
            ++depth;
        } else if (c == QLatin1Char(')')) {
            --depth;
        }
        if (c == separator && depth == 0) {
            if (!part.trimmed().isEmpty() || separator == QLatin1Char(',')) {
                parts.append(part.trimmed());
            }
            part.clear();
        } else {
            part += c;
        }
    }
    if (!part.trimmed().isEmpty()) {
        parts.append(part.trimmed());
    }
    return parts;
}

/// A length in px ("12px", "12", ".5"), or a share for "%" when `percent` is given.
double ParseLength(const QString& given, bool* percent = nullptr) {
    QString text = given.trimmed().toLower();
    if (percent != nullptr) {
        *percent = text.endsWith(QLatin1Char('%'));
    }
    if (text.endsWith(QLatin1Char('%'))) {
        return text.chopped(1).toDouble() / 100;
    }
    for (const char* unit : {"px", "deg"}) {
        if (text.endsWith(QLatin1String(unit))) {
            text.chop(static_cast<int>(std::strlen(unit)));
        }
    }
    return text.toDouble();
}

bool IsLength(const QString& text) {
    static const QRegularExpression length(QStringLiteral("^-?(\\d+\\.?\\d*|\\.\\d+)(px|%|deg)?$"));
    return length.match(text.trimmed().toLower()).hasMatch();
}

/// "colour [place [place]]" as one stop or two.
void AddStops(const QString& text, QList<Stop>& stops) {
    const QStringList parts = SplitTop(text, QLatin1Char(' '));
    if (parts.isEmpty()) {
        return;
    }
    // The colour may come first or last.
    int colour_at = IsLength(parts.first()) ? static_cast<int>(parts.size()) - 1 : 0;
    const QColor colour = ParseColour(parts[colour_at]);
    QList<Stop> made;
    for (int i = 0; i < parts.size(); ++i) {
        if (i == colour_at) {
            continue;
        }
        Stop stop{colour};
        stop.place = ParseLength(parts[i], &stop.percent);
        made.append(stop);
    }
    if (made.isEmpty()) {
        made.append(Stop{colour});
    }
    stops.append(made);
}

Layer ParseLayer(const QString& text) {
    Layer layer;
    const int open = text.indexOf(QLatin1Char('('));
    if (open < 0 || text.startsWith(QStringLiteral("rgb"))) {
        layer.kind = Layer::Colour;
        layer.colour = ParseColour(text);
        return layer;
    }
    // The function, and what is inside its brackets.
    int depth = 0, close = -1;
    for (int i = open; i < text.size(); ++i) {
        depth += text[i] == QLatin1Char('(') ? 1 : text[i] == QLatin1Char(')') ? -1 : 0;
        if (depth == 0) {
            close = i;
            break;
        }
    }
    const QString name = text.left(open).trimmed().toLower();
    const QString inside = text.mid(open + 1, close - open - 1);
    layer.kind = name.endsWith(QStringLiteral("radial-gradient")) ? Layer::Radial : Layer::Linear;
    QStringList parts = SplitTop(inside);
    if (!parts.isEmpty()) {
        const QString first = parts.first().toLower();
        if (layer.kind == Layer::Linear && first.endsWith(QStringLiteral("deg"))) {
            layer.angle = ParseLength(first);
            parts.removeFirst();
        } else if (layer.kind == Layer::Linear && first.startsWith(QStringLiteral("to "))) {
            const QString to = first.mid(3).trimmed();
            layer.angle = to == QStringLiteral("top") ? 0 : to == QStringLiteral("right") ? 90 : to == QStringLiteral("left") ? 270 : 180;
            parts.removeFirst();
        } else if (layer.kind == Layer::Radial &&
                   (first.startsWith(QStringLiteral("ellipse")) || first.startsWith(QStringLiteral("circle")) ||
                    first.startsWith(QStringLiteral("at ")))) {
            const int at = first.indexOf(QStringLiteral("at "));
            if (at >= 0) {
                const QStringList place = first.mid(at + 3).split(QLatin1Char(' '), Qt::SkipEmptyParts);
                const auto share = [](const QString& word) {
                    return word == QStringLiteral("left") || word == QStringLiteral("top")       ? 0.0
                           : word == QStringLiteral("right") || word == QStringLiteral("bottom") ? 1.0
                           : word == QStringLiteral("center")                                    ? 0.5
                                                                                                 : ParseLength(word);
                };
                layer.at = QPointF(place.size() > 0 ? share(place[0]) : 0.5, place.size() > 1 ? share(place[1]) : 0.5);
            }
            parts.removeFirst();
        }
    }
    for (const QString& part : parts) {
        AddStops(part, layer.stops);
    }
    return layer;
}

} // namespace

Fill ParseFill(const QString& text) {
    Fill fill;
    for (const QString& part : SplitTop(text)) {
        if (!part.isEmpty()) {
            fill.layers.append(ParseLayer(part));
        }
    }
    return fill;
}

QSize FirstWindowSize(QSize room) {
    return QSize(16, 9).scaled(room * 0.9, Qt::KeepAspectRatio);
}

} // namespace Home
