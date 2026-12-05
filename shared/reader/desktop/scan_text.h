// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QList>
#include <QRegularExpression>
#include <QString>

/**
 * Text replacements made before a lookup (the setting "Text replacements", 2026-12-05): a line a
 * rule, `pattern => replacement`, the pattern a regular expression and the replacement what its
 * matches become ($1...$9 its groups, $0 the match, $$ a dollar sign; nothing after the arrow
 * takes the match out). For text a game hands over with something in the way of its words: a
 * space or a line break inside them, furigana written into the line, a letter said twice.
 *
 * The line itself is not changed: what is looked up is, and Replaced::SourceLength says how much
 * of the line a match of the changed text stands for, so the word marked in the line and the
 * word put on a card are the line's own. The same on Android (ScanText.kt).
 */
namespace ReaderApp::ScanText {

struct Rule {
    QRegularExpression pattern;
    QString replacement;
};

/// The text after the rules, and for each character of it where what it stands for ends in
/// the text before them.
struct Replaced {
    QString text;
    QList<int> ends;
    /// How many characters of the text before the rules the first `length` of `text` stand for.
    [[nodiscard]] int SourceLength(int length) const;
};

/// The rules of the setting's lines; a line that is no rule, or whose pattern is not one, is passed over.
[[nodiscard]] QList<Rule> Parse(const QString& setting);

[[nodiscard]] Replaced Apply(const QString& text, const QList<Rule>& rules);

} // namespace ReaderApp::ScanText
