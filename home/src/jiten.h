// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// A title's figures on Jiten (jiten.moe), as its record keeps them (docs/titles.md, "jiten"):
// the shelf's difficulty badge and word count. The figures are fetched by `tools/titles.py
// jiten fetch` into the record, for a deck chosen by hand; nothing is asked of Jiten here.

#pragma once

#include <QColor>
#include <QJsonObject>
#include <QString>

namespace Home::Jiten {

struct Figures {
    double difficulty{-1}; ///< Jiten's difficulty, 0 to 5; below 0 when the record has none
    qint64 words{};        ///< its words (a collection's games added up)
    bool none{};           ///< looked for by hand, and Jiten has no deck of this title
    [[nodiscard]] bool Known() const { return difficulty >= 0 && words > 0; }
};

/// What a title record (titles/<key>.json) says of the title on Jiten.
[[nodiscard]] Figures Of(const QJsonObject& record);

/// The band Jiten's site names a difficulty by: Beginner, Easy, Average, Hard, Expert, Insane
/// (the whole part of the figure, as Jiten.Web's DifficultyDisplay takes it).
[[nodiscard]] int Band(double difficulty);
[[nodiscard]] QString BandName(double difficulty);

/// The badge's words, "Average 2.9", as Jiten's site says it ("Average (2.9/5)").
[[nodiscard]] QString BadgeText(double difficulty);

/// The badge's colour for a band: green for the easy ones, cyan, yellow, orange and red as they
/// get harder (Jiten's own order of colours, in the Solarized accents). Android's front.js has the same.
[[nodiscard]] QColor BandColour(double difficulty);

/// The words, "281,963 words".
[[nodiscard]] QString WordsText(qint64 words);

} // namespace Home::Jiten
