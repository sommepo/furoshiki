// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include "reader/desktop/scan_text.h"

namespace ReaderApp::ScanText {

namespace {

QString Expand(const QString& replacement, const QRegularExpressionMatch& match) {
    if (!replacement.contains(QLatin1Char('$'))) {
        return replacement;
    }
    QString out;
    for (qsizetype i = 0; i < replacement.size(); ++i) {
        const QChar c = replacement.at(i);
        if (c == QLatin1Char('$') && i + 1 < replacement.size()) {
            const QChar n = replacement.at(i + 1);
            if (n == QLatin1Char('$')) {
                out.append(QLatin1Char('$'));
                ++i;
                continue;
            }
            if (n.isDigit()) {
                out.append(match.captured(n.digitValue()));
                ++i;
                continue;
            }
        }
        out.append(c);
    }
    return out;
}

} // namespace

int Replaced::SourceLength(int length) const {
    if (length <= 0 || ends.isEmpty()) {
        return 0;
    }
    return ends.at(std::min(length, static_cast<int>(ends.size())) - 1);
}

QList<Rule> Parse(const QString& setting) {
    QList<Rule> out;
    for (const QString& line : setting.split(QLatin1Char('\n'))) {
        if (line.trimmed().isEmpty() || line.trimmed().startsWith(QLatin1Char('#'))) {
            continue;
        }
        const qsizetype arrow = line.indexOf(QStringLiteral("=>"));
        if (arrow < 0) {
            continue;
        }
        const QString pattern = line.left(arrow).trimmed();
        if (pattern.isEmpty()) {
            continue;
        }
        QRegularExpression expression(pattern, QRegularExpression::UseUnicodePropertiesOption);
        if (expression.isValid()) {
            out.append(Rule{expression, line.mid(arrow + 2).trimmed()});
        }
    }
    return out;
}

Replaced Apply(const QString& text, const QList<Rule>& rules) {
    Replaced current;
    current.text = text;
    current.ends.reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        current.ends.append(i + 1);
    }
    for (const Rule& rule : rules) {
        QString out;
        QList<int> next;
        qsizetype at = 0;
        QRegularExpressionMatchIterator matches = rule.pattern.globalMatch(current.text);
        while (matches.hasNext()) {
            const QRegularExpressionMatch match = matches.next();
            if (match.capturedLength() <= 0) {
                continue; // a pattern that matches nothing changes nothing
            }
            for (qsizetype i = at; i < match.capturedStart(); ++i) {
                out.append(current.text.at(i));
                next.append(current.ends.at(i));
            }
            // What takes a match's place stands for all of the match.
            const QString put = Expand(rule.replacement, match);
            out.append(put);
            for (qsizetype i = 0; i < put.size(); ++i) {
                next.append(current.ends.at(match.capturedEnd() - 1));
            }
            at = match.capturedEnd();
        }
        for (qsizetype i = at; i < current.text.size(); ++i) {
            out.append(current.text.at(i));
            next.append(current.ends.at(i));
        }
        current.text = out;
        current.ends = next;
    }
    return current;
}

Replaced ForLookup(const QString& text, const QList<Rule>& rules) {
    static const Rule breaks{QRegularExpression(QStringLiteral("\\r?\\n")), QString()};
    QList<Rule> all;
    all.reserve(rules.size() + 1);
    all.append(breaks);
    all.append(rules);
    return Apply(text, all);
}

int LookupEnd(const TextLine& line, int offset) {
    const int size = static_cast<int>(line.text.size());
    if (line.IsChoice()) {
        for (int i = std::max(offset, 0); i < size; ++i) {
            if (line.text.at(i) == u'\n' || line.text.at(i) == u'\r') {
                return i;
            }
        }
    }
    return size;
}

Replaced ForLookup(const TextLine& line, int offset, const QList<Rule>& rules, int longest) {
    const int length = LookupEnd(line, offset) - offset;
    return ForLookup(line.text.mid(offset, longest > 0 ? std::min(length, longest) : length), rules);
}

} // namespace ReaderApp::ScanText
