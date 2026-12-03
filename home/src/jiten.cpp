// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "jiten.h"

#include <algorithm>
#include <cmath>
#include <QLocale>

namespace Home::Jiten {

Figures Of(const QJsonObject& record) {
#ifdef HOME_PUBLIC
    Q_UNUSED(record);
    return {};
#else
    Figures out;
    const QJsonObject figures = record.value(QStringLiteral("jiten_figures")).toObject();
    if (record.value(QStringLiteral("jiten")).toInteger() != 0 && !figures.isEmpty()) {
        out.difficulty = figures.value(QStringLiteral("difficulty")).toDouble(-1);
        out.words = figures.value(QStringLiteral("words")).toInteger();
    }
    out.none = !out.Known() && !record.value(QStringLiteral("jiten_none")).toString().isEmpty();
    return out;
#endif
}

int Band(double difficulty) {
    return std::clamp(static_cast<int>(std::floor(std::clamp(difficulty, 0.0, 5.0))), 0, 5);
}

QString BandName(double difficulty) {
    static const char* const names[] = {"Beginner", "Easy", "Average", "Hard", "Expert", "Insane"};
    return QString::fromLatin1(names[Band(difficulty)]);
}

QString BadgeText(double difficulty) {
    return QStringLiteral("%1 %2").arg(BandName(difficulty)).arg(std::clamp(difficulty, 0.0, 5.0), 0, 'f', 1);
}

QColor BandColour(double difficulty) {
    static const QRgb colours[] = {0x859900, 0x859900, 0x2aa198, 0xb58900, 0xcb4b16, 0xdc322f};
    return QColor(colours[Band(difficulty)]);
}

QString WordsText(qint64 words) {
    return QStringLiteral("%1 words").arg(QLocale(QLocale::English).toString(words));
}

} // namespace Home::Jiten
