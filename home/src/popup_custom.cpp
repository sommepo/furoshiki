// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "popup_custom.h"

#include <QHash>
#include "popup_rules/popup_custom.h"

namespace Home::PopupCustom {

namespace {

namespace Rules = ::PopupCustom;

QColor ToQt(const Rules::Colour& colour) {
    return colour.Valid() ? QColor(colour.red, colour.green, colour.blue) : QColor();
}

Rules::Colour FromQt(const QColor& colour) {
    return colour.isValid() ? Rules::Colour{colour.red(), colour.green(), colour.blue()} : Rules::Colour{};
}

QList<Swatch> ToQt(const std::vector<Rules::Swatch>& swatches) {
    QList<Swatch> out;
    for (const Rules::Swatch& one : swatches) {
        out.append({QString::fromStdString(one.name), ToQt(one.colour)});
    }
    return out;
}

Rules::Own FromQt(const Own& own) {
    return {FromQt(own.ground), FromQt(own.text), FromQt(own.accent), own.top, own.corners};
}

Rules::Values FromQt(const QJsonObject& values) {
    const auto colour = [&](const QString& key) { return FromQt(QColor::fromString(values.value(key).toString())); };
    return {values.value(Font).toString().toStdString(), colour(Ground), colour(Text), colour(Highlight)};
}

} // namespace

const QList<Swatch>& Grounds() {
    static const QList<Swatch> all = ToQt(Rules::Grounds());
    return all;
}

const QList<Swatch>& Texts() {
    static const QList<Swatch> all = ToQt(Rules::Texts());
    return all;
}

const QList<Swatch>& Highlights() {
    static const QList<Swatch> all = ToQt(Rules::Highlights());
    return all;
}

QList<Swatch> TextsOn(const QColor& ground) {
    return ToQt(Rules::TextsOn(FromQt(ground)));
}

const QList<FontChoice>& FontChoices() {
    static const QList<FontChoice> all = [] {
        QList<FontChoice> out;
        for (const Rules::FontChoice& one : Rules::FontChoices()) {
            out.append({QString::fromStdString(one.id), QString::fromStdString(one.name), QString::fromStdString(one.stack)});
        }
        return out;
    }();
    return all;
}

Own OwnOf(const QString& css) {
    // Read again for every popup otherwise; there are as many as styles, and the console's colours.
    static QHash<QString, Own> read;
    if (const auto found = read.constFind(css); found != read.cend()) {
        return *found;
    }
    const Rules::Own own = Rules::OwnOf(css.toStdString());
    if (read.size() > 64) {
        read.clear();
    }
    return *read.insert(css, {ToQt(own.ground), ToQt(own.text), ToQt(own.accent), own.top, own.corners});
}

std::function<QString(const QString&)>& StyleSheet() {
    static std::function<QString(const QString&)> held = [](const QString&) { return QString(); };
    return held;
}

Drawn DrawnWith(const QJsonObject& values, const Own& own) {
    const Rules::Drawn drawn = Rules::DrawnWith(FromQt(values), FromQt(own));
    return {ToQt(drawn.ground), ToQt(drawn.text), ToQt(drawn.accent)};
}

QString Css(const QJsonObject& values, const Own& own) {
    return QString::fromStdString(Rules::Css(FromQt(values), FromQt(own)));
}

bool TextFits(const QJsonObject& values, const Own& own) {
    return Rules::TextFits(FromQt(values), FromQt(own));
}

Offered OfferedFor(const QJsonObject& values, const Own& own) {
    const Rules::Offered offered = Rules::OfferedFor(FromQt(values), FromQt(own));
    return {ToQt(offered.grounds), ToQt(offered.texts), ToQt(offered.highlights)};
}

bool Any(const QJsonObject& values) {
    return values.contains(Font) || values.contains(Ground) || values.contains(Text) || values.contains(Highlight);
}

void Clear(QJsonObject& values) {
    for (const QString& key : {Font, Ground, Text, Highlight}) {
        values.remove(key);
    }
}

double Contrast(const QColor& a, const QColor& b) {
    return Rules::Contrast(FromQt(a), FromQt(b));
}

} // namespace Home::PopupCustom
