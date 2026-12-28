// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What is taken out of a text hook's lines before they are kept: a hook reads a game's own text,
// which may hold what the game never shows (tags, the name of a function, each character twice).
// Each title has its own choice (line_titles.h, Title::clean): kinds of these rules, and
// replacements that the user wrote.
//
// Qt Core only: tested by reader-home-tests.

#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace Home::Lines {

struct Replacement {
    QString find;
    QString with; ///< With `regex`: $1 is the first group, $& the whole match, $$ a dollar sign
    bool regex{};
    bool on{true};
    bool operator==(const Replacement&) const = default;
};

struct Cleaning {
    QStringList kinds;       ///< Keys of Kinds()
    QList<Replacement> own;  ///< In the order they are made, on the line as it is shown
    [[nodiscard]] bool Empty() const {
        return kinds.isEmpty() && own.isEmpty();
    }
    [[nodiscard]] bool Has(const QString& kind) const {
        return kinds.contains(kind);
    }
    /// Takes the kind in where it is not in use, else out.
    void Turn(const QString& kind);
    bool operator==(const Cleaning&) const = default;
};

/// The kinds of rules by key, in the order they work: "labels", "tags", "characters",
/// "sentences", "speaker", "furigana", "letters", "symbols".
[[nodiscard]] const QStringList& Kinds();
/// "Repeated characters".
[[nodiscard]] QString KindName(const QString& kind);

/// The line without what `cleaning` takes out. With nothing to take out, `raw` as it is.
/// `speaker` gets the name that the "speaker" rule took off, where there was one.
[[nodiscard]] QString Cleaned(const Cleaning& cleaning, const QString& raw, QString* speaker = nullptr);
/// The kinds that would take something out of these lines.
[[nodiscard]] QStringList Offered(const QStringList& raws);
/// What a kind takes out of these lines, for its row: "[r] [l]", "おお → お". Empty: nothing.
[[nodiscard]] QString Example(const QString& kind, const QStringList& raws);
/// The kinds that bring a hook's lines nearer to what stood on the screen, from pairs of the two.
/// English letters and symbols are never among them: a later line may need them.
[[nodiscard]] QStringList Suggested(const QList<QPair<QString, QString>>& pairs);
/// Whether a replacement can be used; `mistake` gets why not.
[[nodiscard]] bool CanUse(const Replacement& replacement, QString* mistake = nullptr);

[[nodiscard]] QJsonObject CleaningJson(const Cleaning& cleaning);
[[nodiscard]] Cleaning CleaningOf(const QJsonObject& json);

} // namespace Home::Lines
