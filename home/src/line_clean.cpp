// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "line_clean.h"

#include <algorithm>
#include <QJsonArray>
#include <QRegularExpression>
#include "add_check.h"
#include "line_feed.h"

namespace Home::Lines {

namespace {

/// The longest text that rules are used on. A hook may read a block of memory as text.
constexpr qsizetype Longest = 4000;
/// Repeats shorter than this say nothing: はは and だめだめ are words.
constexpr qsizetype FewestRepeated = 4;

struct Kind {
    QString key, name;
    QList<QRegularExpression> finds; ///< Each match is replaced by its first group, or by a space
    bool keeps{};                    ///< The first group stays
};

QRegularExpression Re(const char16_t* pattern) {
    return QRegularExpression(QString::fromUtf16(pattern), QRegularExpression::UseUnicodePropertiesOption | QRegularExpression::DotMatchesEverythingOption);
}

const QList<Kind>& All() {
    static const QList<Kind> all{
        // A first row, or a word before a colon, that has only plain ASCII: "WindowMessage".
        {QStringLiteral("labels"), QStringLiteral("Labels"), {Re(uR"(\A[\x20-\x7e]+[\t\n]+)"), Re(uR"(\A[A-Za-z][A-Za-z0-9_]+[:：][ \t]*)")}, false},
        // [r], [ruby text=…], <color=#fff>, {w}, and \n or \c[3] written out.
        {QStringLiteral("tags"), QStringLiteral("Tags"),
         {Re(uR"(\[[A-Za-z]+[ _A-Za-z0-9]*=[^\[\]\n]{0,80}\])"), Re(uR"(\[/?[A-Za-z][\x20-\x5a\x5c\x5e-\x7e]*\])"), Re(uR"(</?[A-Za-z#][^<>\n]{0,80}>)"), Re(uR"(\{/?[A-Za-z][\x20-\x7a\x7c\x7e]*\})"),
          Re(uR"(\\[A-Za-z](?:\[[\x20-\x5a\x5c\x5e-\x7e]*\])?)")},
         false},
        {QStringLiteral("characters"), QStringLiteral("Repeated characters"), {}, false},
        {QStringLiteral("sentences"), QStringLiteral("Repeated sentences"), {}, false},
        // 【駅員】 before the text, or a first row before a line in quotation marks.
        {QStringLiteral("speaker"), QStringLiteral("Speaker names"), {Re(uR"(\A\s*【([^】\n]{1,20})】\s*(?=\S))"), Re(uR"(\A\s*([^\n「」『』。、！？]{1,12})\n+(?=[「『（]))")}, false},
        {QStringLiteral("furigana"), QStringLiteral("Furigana"),
         {Re(uR"([｜|]?([\p{Han}々〆ヶ]+)《[^》\n]{1,30}》)"), Re(uR"(([\p{Han}々〆ヶ]+)[（(][\p{Hiragana}\p{Katakana}ー]{1,30}[)）])")}, true},
        {QStringLiteral("letters"), QStringLiteral("English letters"), {Re(uR"([A-Za-zＡ-Ｚａ-ｚ]+)")}, false},
        // All but letters, figures and the marks that sentences are written with.
        {QStringLiteral("symbols"), QStringLiteral("Symbols"), {Re(uR"([^\p{L}\p{N}\p{M}\s、。，．,.!！?？「」『』（）()…‥・〜～ー―—–\-%％:：'’"”“&＆]+)")}, false},
    };
    return all;
}

const Kind* Find(const QString& key) {
    const auto at = std::find_if(All().cbegin(), All().cend(), [&](const Kind& kind) { return kind.key == key; });
    return at == All().cend() ? nullptr : &*at;
}

/// How many times over every character of the text comes (おおははよようう is 2); 1: it does not.
int Times(const QList<uint>& all) {
    for (int times = 4; times > 1; --times) {
        bool every = all.size() >= times && all.size() % times == 0;
        for (qsizetype i = 0; every && i < all.size(); ++i) {
            every = all[i] == all[i - i % times];
        }
        if (every) {
            return times;
        }
    }
    return 1;
}

QList<uint> Points(const QString& text) {
    return text.toUcs4();
}

QString WithoutSpaces(const QString& text) {
    static const QRegularExpression spaces = Re(uR"(\s+)");
    return QString(text).remove(spaces);
}

QString Once(const QString& raw) {
    // A line break or a space may come once between characters that come twice.
    const QList<uint> all = Points(WithoutSpaces(raw));
    const int times = Times(all);
    if (times == 1) {
        return raw;
    }
    QList<uint> one;
    for (qsizetype i = 0; i < all.size(); i += times) {
        one.append(all[i]);
    }
    return QString::fromUcs4(reinterpret_cast<const char32_t*>(one.constData()), one.size());
}

/// The text's shortest part that it is made of, over and over.
QString Part(const QString& raw) {
    const QString text = raw.trimmed();
    for (qsizetype size = FewestRepeated; size <= text.size() / 2; ++size) {
        const QString part = text.left(size);
        qsizetype at = 0;
        while (at < text.size()) {
            if (QStringView(text).mid(at, size) != part) {
                break;
            }
            at += size;
            while (at < text.size() && text[at].isSpace()) {
                ++at;
            }
        }
        if (at >= text.size()) {
            return part.trimmed();
        }
    }
    return raw;
}

QString Use(const Kind& kind, const QString& text, QString* speaker) {
    if (kind.key == QStringLiteral("characters")) {
        return Once(text);
    }
    if (kind.key == QStringLiteral("sentences")) {
        return Part(text);
    }
    QString out = text;
    for (const QRegularExpression& find : kind.finds) {
        if (kind.key == QStringLiteral("speaker")) {
            const QRegularExpressionMatch match = find.match(out);
            if (match.hasMatch()) {
                if (speaker != nullptr) {
                    *speaker = match.captured(1).trimmed();
                }
                return out.mid(match.capturedEnd());
            }
            continue;
        }
        // A space where something went: words of English stay apart, and beside Japanese it goes too.
        out.replace(find, kind.keeps ? QStringLiteral("\\1") : QStringLiteral(" "));
    }
    return out;
}

/// The text as the rules before `kind` leave it: 【【駅駅員員】】 has a name once it is said once.
QString Before(const QString& kind, const QString& raw) {
    QString text = raw;
    for (const Kind& each : All()) {
        if (each.key == kind || each.key == QStringLiteral("speaker")) {
            break;
        }
        text = Use(each, text, nullptr);
    }
    return text;
}

bool Changes(const Kind& kind, const QString& text) {
    if (kind.key == QStringLiteral("characters") && WithoutSpaces(text).size() < FewestRepeated) {
        return false;
    }
    return Use(kind, text, nullptr) != text;
}

QRegularExpression PatternOf(const Replacement& replacement) {
    // The limit ends a pattern that would try for seconds; the line then stays as it is.
    return QRegularExpression(QStringLiteral("(*LIMIT_MATCH=200000)") + replacement.find, QRegularExpression::UseUnicodePropertiesOption);
}

QString Replaced(const Replacement& replacement, const QString& text) {
    if (!replacement.regex) {
        return QString(text).replace(replacement.find, replacement.with);
    }
    const QRegularExpression pattern = PatternOf(replacement);
    if (!pattern.isValid()) {
        return text;
    }
    QString out;
    qsizetype from = 0;
    for (auto all = pattern.globalMatch(text); all.hasNext();) {
        const QRegularExpressionMatch match = all.next();
        out += QStringView(text).mid(from, match.capturedStart() - from);
        for (qsizetype i = 0; i < replacement.with.size(); ++i) {
            const QChar c = replacement.with[i], next = i + 1 < replacement.with.size() ? replacement.with[i + 1] : QChar();
            if (c != QLatin1Char('$') || !(next == QLatin1Char('$') || next == QLatin1Char('&') || (next >= QLatin1Char('0') && next <= QLatin1Char('9')))) {
                out += c;
                continue;
            }
            out += next == QLatin1Char('$') ? QStringLiteral("$") : match.captured(next == QLatin1Char('&') ? 0 : next.digitValue());
            ++i;
        }
        from = match.capturedEnd();
    }
    return out + QStringView(text).mid(from);
}

} // namespace

void Cleaning::Turn(const QString& kind) {
    if (kinds.removeAll(kind) == 0) {
        kinds.append(kind);
    }
}

const QStringList& Kinds() {
    static const QStringList keys = [] {
        QStringList out;
        for (const Kind& kind : All()) {
            out.append(kind.key);
        }
        return out;
    }();
    return keys;
}

QString KindName(const QString& kind) {
    const Kind* found = Find(kind);
    return found != nullptr ? found->name : QString();
}

QString Cleaned(const Cleaning& cleaning, const QString& raw, QString* speaker) {
    if (cleaning.Empty() || raw.size() > Longest) {
        return raw;
    }
    QString text = raw;
    for (const Kind& kind : All()) {
        if (cleaning.Has(kind.key)) {
            text = Use(kind, text, speaker);
        }
    }
    // The user's own work on the line as it is shown, without spaces and line breaks.
    text = Normalise(text);
    for (const Replacement& own : cleaning.own) {
        if (own.on && !own.find.isEmpty()) {
            text = Replaced(own, text);
        }
    }
    return Normalise(text);
}

QStringList Offered(const QStringList& raws) {
    QStringList out;
    for (const Kind& kind : All()) {
        if (std::any_of(raws.cbegin(), raws.cend(), [&](const QString& raw) { return raw.size() <= Longest && (Changes(kind, raw) || Changes(kind, Before(kind.key, raw))); })) {
            out.append(kind.key);
        }
    }
    return out;
}

QString Example(const QString& key, const QStringList& raws) {
    const Kind* kind = Find(key);
    if (kind == nullptr) {
        return {};
    }
    QStringList found;
    // The newest line first, whose text is the one shown.
    for (qsizetype i = raws.size() - 1; i >= 0 && found.size() < 6; --i) {
        const QString text = Changes(*kind, raws[i]) ? raws[i] : Before(key, raws[i]);
        if (raws[i].size() > Longest || !Changes(*kind, text)) {
            continue;
        }
        if (key == QStringLiteral("characters")) {
            const QList<uint> all = Points(WithoutSpaces(text));
            const QString one = QString::fromUcs4(reinterpret_cast<const char32_t*>(all.constData()), 1);
            return one.repeated(Times(all)) + QStringLiteral(" → ") + one;
        }
        if (key == QStringLiteral("sentences")) {
            return Part(text);
        }
        for (const QRegularExpression& find : kind->finds) {
            for (auto all = find.globalMatch(text); all.hasNext();) {
                const QString one = all.next().captured().simplified();
                if (!one.isEmpty() && !found.contains(one) && found.size() < 6) {
                    found.append(one);
                }
            }
        }
    }
    return found.join(QLatin1Char(' '));
}

QStringList Suggested(const QList<QPair<QString, QString>>& pairs) {
    Cleaning use;
    for (const auto& [raw, screen] : pairs) {
        for (const Kind& kind : All()) {
            if (kind.key == QStringLiteral("letters") || kind.key == QStringLiteral("symbols") || use.Has(kind.key)) {
                continue;
            }
            Cleaning with = use;
            with.kinds.append(kind.key);
            const QString before = Cleaned(use, raw), after = Cleaned(with, raw);
            if (WithoutSpaces(before) == WithoutSpaces(after)) {
                continue;
            }
            // A name in brackets is a name wherever it stands: the backlog has a place for it.
            if (kind.key == QStringLiteral("speaker") || AddCheck::Likeness(after, screen) > AddCheck::Likeness(before, screen) + 1e-9) {
                use = with;
            }
        }
    }
    QStringList out;
    for (const QString& key : Kinds()) {
        if (use.Has(key)) {
            out.append(key);
        }
    }
    return out;
}

bool CanUse(const Replacement& replacement, QString* mistake) {
    const auto no = [&](const QString& why) {
        if (mistake != nullptr) {
            *mistake = why;
        }
        return false;
    };
    if (replacement.find.isEmpty()) {
        return no(QStringLiteral("Enter text to find"));
    }
    if (replacement.regex && !PatternOf(replacement).isValid()) {
        return no(QStringLiteral("Invalid regular expression"));
    }
    return true;
}

QJsonObject CleaningJson(const Cleaning& cleaning) {
    QJsonObject out;
    if (!cleaning.kinds.isEmpty()) {
        out.insert(QStringLiteral("kinds"), QJsonArray::fromStringList(cleaning.kinds));
    }
    QJsonArray own;
    for (const Replacement& each : cleaning.own) {
        own.append(QJsonObject{{QStringLiteral("find"), each.find}, {QStringLiteral("with"), each.with}, {QStringLiteral("regex"), each.regex}, {QStringLiteral("on"), each.on}});
    }
    if (!own.isEmpty()) {
        out.insert(QStringLiteral("replace"), own);
    }
    return out;
}

Cleaning CleaningOf(const QJsonObject& json) {
    Cleaning out;
    for (const QJsonValue& kind : json.value(QStringLiteral("kinds")).toArray()) {
        // A key of a newer version is kept: it does nothing here, and is not lost when this one saves.
        if (const QString key = kind.toString(); !key.isEmpty() && !out.kinds.contains(key)) {
            out.kinds.append(key);
        }
    }
    for (const QJsonValue& value : json.value(QStringLiteral("replace")).toArray()) {
        const QJsonObject each = value.toObject();
        const Replacement own{each.value(QStringLiteral("find")).toString(), each.value(QStringLiteral("with")).toString(), each.value(QStringLiteral("regex")).toBool(),
                              each.value(QStringLiteral("on")).toBool(true)};
        if (!own.find.isEmpty()) {
            out.own.append(own);
        }
    }
    return out;
}

} // namespace Home::Lines
