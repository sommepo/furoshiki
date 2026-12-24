// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QList>
#include <QRegularExpression>
#include <QString>
#include "reader/desktop/text_line.h"

/**
 * Text replacements applied before lookup ("Text replacements" setting): one rule per line,
 * `pattern => replacement`, where the pattern is a regular expression and the replacement expands
 * capture groups ($1..$9, $0 for the full match, $$ for a literal dollar sign; an empty replacement
 * strips the match). Used to normalise game text that has extra spaces, line breaks, inline
 * furigana, or repeated letters.
 *
 * The original line is left unchanged; Replaced::SourceLength maps each match length back to the
 * original text so highlights and Anki cards keep the game's own wording. Matches ScanText.kt on
 * Android.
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

/// What a lookup scans from a place in a line: the text without its line breaks, so a word the game
/// wraps onto the next row is found whole, then the rules. The ends map back to the line, breaks
/// included.
[[nodiscard]] Replaced ForLookup(const QString& text, const QList<Rule>& rules);

/// Where a lookup that starts at `offset` in the line has to stop: the end of the answer it is in
/// for a choice or a menu, whose rows are separate texts, and the end of the text for all else.
[[nodiscard]] int LookupEnd(const TextLine& line, int offset);

/// What a lookup scans from `offset` in the line, up to LookupEnd, and no more than `longest`
/// characters of the line where that is above 0.
[[nodiscard]] Replaced ForLookup(const TextLine& line, int offset, const QList<Rule>& rules, int longest = 0);

} // namespace ReaderApp::ScanText
