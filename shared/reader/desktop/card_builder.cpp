// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <initializer_list>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include "reader/desktop/card_builder.h"
#include "reader/desktop/glossary.h"
#include "reader/desktop/japanese_text.h"
#include "reader/desktop/popup_model.h"

namespace ReaderApp::CardBuilder {

namespace {

const QRegularExpression& MarkerPattern() {
    // A marker's name is lower-case letters and hyphens; a dictionary's own marker
    // ({single-glossary-...}) also has the letters and digits of its title.
    static const QRegularExpression pattern(QStringLiteral("\\{([a-z\\-]+|single-(?:glossary|frequency)-[^{}\\s]+)\\}"));
    return pattern;
}

QString Breaks(QString text) {
    text.replace(u'\n', QStringLiteral("<br>"));
    return text;
}

/// The line as HTML with [first, last] in bold.
QString SentenceHtml(const QString& text, int first, int last) {
    if (first < 0 || last < first || last >= text.size()) {
        return Breaks(EscapeHtml(text));
    }
    return Breaks(EscapeHtml(text.left(first)) + QStringLiteral("<b>") +
                  EscapeHtml(text.mid(first, last - first + 1)) + QStringLiteral("</b>") +
                  EscapeHtml(text.mid(last + 1)));
}

QStringList Tags(const QString& tags) {
    return tags.split(u' ', Qt::SkipEmptyParts);
}

/// What stands before an entry's definitions: its tags and dictionary, its tags, or nothing.
enum class Label { Full, NoDictionary, Brief };

/**
 * Definitions grouped by dictionary, in the list structure Yomitan's cards use, so existing
 * card styling for ".yomitan-glossary" keeps working.
 */
QString GlossaryHtml(const QList<TermEntry>& entries, Label label = Label::Full) {
    QString items;
    for (const TermEntry& entry : entries) {
        const QString body = Glossary::ToHtml(entry.glossary_json, Glossary::Mode::Full);
        if (body.isEmpty()) {
            continue;
        }
        items += QStringLiteral("<li data-dictionary=\"") + EscapeHtml(entry.dictionary) + QStringLiteral("\">");
        QStringList said = label == Label::Brief ? QStringList() : Tags(entry.definition_tags);
        if (label == Label::Full) {
            said.append(entry.dictionary);
        }
        if (!said.isEmpty()) {
            items += QStringLiteral("<i>(") + EscapeHtml(said.join(QStringLiteral(", "))) + QStringLiteral(")</i> ");
        }
        items += body + QStringLiteral("</li>");
    }
    if (items.isEmpty()) {
        return {};
    }
    return QStringLiteral("<div style=\"text-align: left;\" class=\"yomitan-glossary\"><ol>") + items + QStringLiteral("</ol></div>");
}

/// The word's entries that may go on a card: not those of a dictionary the user keeps off cards
/// (CardContext::dictionary_categories, "exclude").
QList<TermEntry> CardEntries(const LookupResult& word, const CardContext& c) {
    QList<TermEntry> entries = word.entries;
    entries.removeIf([&c](const TermEntry& entry) {
        return CategoryOf(entry.dictionary, c.dictionary_categories) == QStringLiteral("exclude");
    });
    return entries;
}

QString GlossaryHtml(const LookupResult& word, const CardContext& c, bool first_only) {
    QList<TermEntry> entries = CardEntries(word, c);
    if (first_only && !entries.isEmpty()) {
        const QString first = entries.first().dictionary;
        entries.removeIf([&first](const TermEntry& entry) { return entry.dictionary != first; });
    }
    return GlossaryHtml(entries);
}

/// A dictionary's title as its marker has it (SingleGlossaryMarker).
QString KebabCase(QString text) {
    static const QRegularExpression spaces(QStringLiteral("[\\s_\\x{3000}]"), QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression others(QStringLiteral("[^\\p{L}\\p{N}\\-]"), QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression hyphens(QStringLiteral("-{2,}"));
    static const QRegularExpression ends(QStringLiteral("^-|-$"));
    text.replace(spaces, QStringLiteral("-"));
    text.remove(others);
    text.replace(hyphens, QStringLiteral("-"));
    text.remove(ends);
    return text.toLower();
}

/// {single-glossary-NAME}, {single-glossary-NAME-brief}, {single-glossary-NAME-no-dictionary}:
/// `wanted` is what follows "single-glossary-". A dictionary of that whole name comes first.
QString SingleGlossary(const LookupResult& word, const QString& wanted) {
    static const std::pair<const char*, Label> forms[] = {
        {"", Label::Full}, {"-brief", Label::Brief}, {"-no-dictionary", Label::NoDictionary}};
    for (const auto& [suffix, label] : forms) {
        const QLatin1String ending(suffix);
        if (!wanted.endsWith(ending) || wanted.size() == ending.size()) {
            continue;
        }
        const QString name = wanted.chopped(ending.size());
        QList<TermEntry> entries;
        for (const TermEntry& entry : word.entries) {
            if (KebabCase(entry.dictionary) == name) {
                entries.append(entry);
            }
        }
        if (!entries.isEmpty()) {
            return GlossaryHtml(entries, label);
        }
    }
    return {};
}

/// The definitions of the first dictionary of `category` ("monolingual", "bilingual") that has
/// any for the word, in the user's order of dictionaries.
QString FirstOfCategory(const LookupResult& word, const CardContext& c, const QString& category, Label label) {
    for (const TermEntry& first : word.entries) {
        if (CategoryOf(first.dictionary, c.dictionary_categories, first.scoped) != category) {
            continue;
        }
        QList<TermEntry> entries;
        for (const TermEntry& entry : word.entries) {
            if (entry.dictionary == first.dictionary) {
                entries.append(entry);
            }
        }
        const QString html = GlossaryHtml(entries, label);
        if (!html.isEmpty()) {
            return html;
        }
    }
    return {};
}

/// {monolingual-definition}, {bilingual-definition} and their forms: "-fallback" takes the other
/// category when the word has nothing in this one, "-brief" and "-no-dictionary" are the labels
/// of {single-glossary-...}. Nothing for a marker that is not one of them.
std::optional<QString> CategoryGlossary(const QString& marker, const CardContext& c) {
    static const QRegularExpression pattern(
        QStringLiteral("^(monolingual|bilingual)-definition(-fallback)?(-brief|-no-dictionary)?$"));
    const QRegularExpressionMatch match = pattern.match(marker);
    if (!match.hasMatch()) {
        return std::nullopt;
    }
    if (!c.word) {
        return QString();
    }
    const QString category = match.captured(1);
    const Label label = match.captured(3) == QStringLiteral("-brief") ? Label::Brief
                        : match.captured(3).isEmpty() ? Label::Full : Label::NoDictionary;
    QString html = FirstOfCategory(*c.word, c, category, label);
    if (html.isEmpty() && !match.captured(2).isEmpty()) {
        const QString other = category == QStringLiteral("monolingual") ? QStringLiteral("bilingual") : QStringLiteral("monolingual");
        html = FirstOfCategory(*c.word, c, other, label);
    }
    return html;
}

/// Whether the word is a verb or an i-adjective, as Yomitan decides it for a pitch pattern's
/// name: by its entries' word classes; a noun that takes する (勉強) is not one.
bool IsVerbOrAdjective(const LookupResult& word) {
    bool verb_or_adjective = false, suru = false, noun = false;
    for (const TermEntry& entry : word.entries) {
        for (const QString& rule : Tags(entry.rules)) {
            if (rule.startsWith(QStringLiteral("v1")) || rule.startsWith(QStringLiteral("v5")) || rule == QStringLiteral("vk") ||
                rule == QStringLiteral("vz") || rule.startsWith(QStringLiteral("adj-i"))) {
                verb_or_adjective = true;
            } else if (rule.startsWith(QStringLiteral("vs"))) {
                verb_or_adjective = true;
                suru = true;
            } else if (rule == QStringLiteral("n")) {
                noun = true;
            }
        }
        noun = noun || Tags(entry.definition_tags).contains(QStringLiteral("n"));
    }
    return verb_or_adjective && !(suru && noun);
}

/// What `marker` stands for, or nothing for a marker that is not known.
std::optional<QString> Value(const QString& marker, const CardContext& c) {
    const std::optional<LookupResult>& word = c.word;
    const auto is = [&marker](const char16_t* name) { return marker == QString::fromUtf16(name); };
    if (is(u"expression")) {
        // A card of the sentence alone has no word. The line stands in for it, so that a note
        // type made for words (whose first field is the word) still gets a note.
        return word ? word->expression : Breaks(EscapeHtml(c.line.text));
    }
    if (is(u"reading")) {
        return word ? (word->reading.isEmpty() ? word->expression : word->reading) : QString();
    }
    if (is(u"furigana")) {
        return word ? JapaneseText::AnkiFurigana(word->expression, word->reading)
                    : Breaks(EscapeHtml(c.line.ToAnkiFurigana()));
    }
    if (is(u"furigana-html")) {
        return word ? JapaneseText::RubyHtml(word->expression, word->reading)
                    : c.line.ToRubyHtml();
    }
    if (is(u"glossary")) {
        return word ? GlossaryHtml(*word, c, false) : QString();
    }
    if (is(u"glossary-first")) {
        return word ? GlossaryHtml(*word, c, true) : QString();
    }
    if (is(u"glossary-plain")) {
        if (!word) {
            return QString();
        }
        QStringList parts;
        for (const TermEntry& entry : CardEntries(*word, c)) {
            parts.append(Glossary::ToPlainText(entry.glossary_json));
        }
        return Breaks(EscapeHtml(parts.join(u'\n')));
    }
    if (is(u"sentence")) {
        return SentenceHtml(c.line.text, c.word_first, c.word_last);
    }
    if (is(u"sentence-plain")) {
        return Breaks(EscapeHtml(c.line.text));
    }
    if (is(u"translation")) {
        return Breaks(EscapeHtml(c.translation));
    }
    if (is(u"context")) {
        QStringList lines;
        for (const QString& line : c.before) {
            lines.append(Breaks(EscapeHtml(line)));
        }
        return lines.join(QStringLiteral("<br>"));
    }
    if (is(u"previous-sentence")) {
        return c.before.isEmpty() ? QString() : Breaks(EscapeHtml(c.before.last()));
    }
    if (is(u"sentence-furigana")) {
        return Breaks(EscapeHtml(c.line.ToAnkiFurigana()));
    }
    if (is(u"sentence-furigana-html")) {
        return c.line.ToRubyHtml();
    }
    if (is(u"screenshot")) {
        return c.screenshot_name.isEmpty()
                   ? QString()
                   : QStringLiteral("<img src=\"") + EscapeHtml(c.screenshot_name) +
                         QStringLiteral("\">");
    }
    if (is(u"audio")) {
        return c.audio_name.isEmpty() ? QString()
                                      : QStringLiteral("[sound:") + c.audio_name + u']';
    }
    if (is(u"word-audio")) {
        return c.word_audio_name.isEmpty() ? QString()
                                           : QStringLiteral("[sound:") + c.word_audio_name + u']';
    }
    if (is(u"speaker")) {
        return EscapeHtml(c.line.speaker);
    }
    if (is(u"source")) {
        return EscapeHtml(c.game_title);
    }
    if (is(u"console")) {
        return EscapeHtml(c.console);
    }
    if (is(u"url")) {
        return EscapeHtml(c.game_url);
    }
    if (is(u"frequencies")) {
        if (!word) {
            return QString();
        }
        QStringList parts;
        for (const Frequency& frequency : word->frequencies) {
            parts.append(EscapeHtml(frequency.dictionary + QStringLiteral(": ") + frequency.display));
        }
        return parts.join(QStringLiteral("<br>"));
    }
    if (is(u"frequency-rank")) {
        if (!word) {
            return QString();
        }
        const std::optional<qint64> rank = DictionaryLookup::HarmonicRank(word->frequencies);
        return rank ? QString::number(*rank) : QString();
    }
    if (is(u"pitch-positions")) {
        if (!word) {
            return QString();
        }
        QStringList positions;
        for (const PitchAccent& pitch : word->pitches) {
            for (const int position : pitch.positions) {
                const QString text = QString::number(position);
                if (!positions.contains(text)) {
                    positions.append(text);
                }
            }
        }
        return positions.join(QStringLiteral(", "));
    }
    if (is(u"pitch-categories") || is(u"pitch-accent-categories")) {
        if (!word) {
            return QString();
        }
        const bool verb_or_adjective = IsVerbOrAdjective(*word);
        QStringList categories;
        for (const PitchAccent& pitch : word->pitches) {
            const QString& reading = !pitch.reading.isEmpty() ? pitch.reading : !word->reading.isEmpty() ? word->reading : word->expression;
            for (const int position : pitch.positions) {
                const QString category = PitchCategory(reading, position, verb_or_adjective);
                if (!category.isEmpty() && !categories.contains(category)) {
                    categories.append(category);
                }
            }
        }
        return categories.join(u','); // no space, as Yomitan writes them: note types split at the comma
    }
    if (is(u"pitch-graph")) {
        if (!word) {
            return QString();
        }
        QStringList graphs;
        for (const PitchAccent& pitch : word->pitches) {
            const QString& reading = !pitch.reading.isEmpty() ? pitch.reading : !word->reading.isEmpty() ? word->reading : word->expression;
            for (const int position : pitch.positions) {
                const QString graph = PitchGraph(reading, position);
                if (!graph.isEmpty() && !graphs.contains(graph)) {
                    graphs.append(graph);
                }
            }
        }
        return graphs.join(u' ');
    }
    if (is(u"kanji")) {
        QString kanji;
        if (word) {
            const QString& expr = word->expression;
            for (qsizetype i = 0; i < expr.size();) {
                char32_t cp = expr[i].unicode();
                qsizetype len = 1;
                if (QChar::isHighSurrogate(cp) && i + 1 < expr.size() && QChar::isLowSurrogate(expr[i + 1].unicode())) {
                    cp = QChar::surrogateToUcs4(cp, expr[i + 1].unicode());
                    len = 2;
                }
                const QString ch = expr.mid(i, len);
                if (JapaneseText::IsKanji(cp) && !kanji.contains(ch)) {
                    kanji.append(ch);
                }
                i += len;
            }
        }
        return kanji;
    }
    if (is(u"dictionary")) {
        if (!word) {
            return QString();
        }
        const QList<TermEntry> entries = CardEntries(*word, c);
        return entries.isEmpty() ? QString() : EscapeHtml(entries.first().dictionary);
    }
    if (is(u"glossary-brief")) {
        return word ? GlossaryHtml(CardEntries(*word, c), Label::Brief) : QString();
    }
    if (is(u"glossary-no-dictionary")) {
        return word ? GlossaryHtml(CardEntries(*word, c), Label::NoDictionary) : QString();
    }
    if (is(u"cloze-prefix") || is(u"cloze-body") || is(u"cloze-suffix")) {
        // The line before the word, the word as the line has it, the line after; a sentence card's line is all before.
        const QString& text = c.line.text;
        const bool has = c.word_first >= 0 && c.word_last >= c.word_first && c.word_last < text.size();
        const QString cut = is(u"cloze-prefix") ? (has ? text.left(c.word_first) : text)
                            : !has ? QString()
                            : is(u"cloze-body") ? text.mid(c.word_first, c.word_last - c.word_first + 1) : text.mid(c.word_last + 1);
        return Breaks(EscapeHtml(cut));
    }
    if (marker.startsWith(QStringLiteral("single-frequency-"))) {
        if (word) {
            for (const Frequency& frequency : word->frequencies) {
                if (KebabCase(frequency.dictionary) == marker.mid(17)) {
                    return EscapeHtml(frequency.display);
                }
            }
        }
        return QString();
    }
    if (is(u"name-glossary")) {
        if (!word) {
            return QString();
        }
        QList<TermEntry> names;
        for (const TermEntry& entry : CardEntries(*word, c)) {
            if (PopupModel::KindOf(entry, c.dictionary_kinds) == QStringLiteral("name")) {
                names.append(entry);
            }
        }
        return GlossaryHtml(names);
    }
    if (marker.startsWith(QStringLiteral("single-glossary-"))) {
        return word ? SingleGlossary(*word, marker.mid(16)) : QString();
    }
    if (std::optional<QString> by_category = CategoryGlossary(marker, c)) {
        return by_category;
    }
    if (is(u"part-of-speech")) {
        if (!word) {
            return QString();
        }
        QStringList tags;
        for (const TermEntry& entry : word->entries) {
            for (const QString& tag : Tags(entry.definition_tags)) {
                if (!tags.contains(tag)) {
                    tags.append(tag);
                }
            }
        }
        return EscapeHtml(tags.join(QStringLiteral(", ")));
    }
    if (is(u"inflection")) {
        return word ? EscapeHtml(word->reasons.join(QStringLiteral(" « "))) : QString();
    }
    if (is(u"matched-text")) {
        return word ? EscapeHtml(word->matched_text) : QString();
    }
    return std::nullopt;
}

} // namespace

QList<std::pair<QString, QString>> Markers() {
    return {
        {QStringLiteral("expression"),
         QStringLiteral("Word in dictionary form (the line, on a sentence card)")},
        {QStringLiteral("reading"), QStringLiteral("Reading in kana")},
        {QStringLiteral("furigana"), QStringLiteral("Word with reading: 食[た]べる")},
        {QStringLiteral("furigana-html"), QStringLiteral("Word with reading as ruby HTML")},
        {QStringLiteral("glossary"), QStringLiteral("Definitions from every dictionary")},
        {QStringLiteral("glossary-first"), QStringLiteral("Definitions from the first dictionary")},
        {QStringLiteral("glossary-plain"), QStringLiteral("Definitions as plain text")},
        {QStringLiteral("name-glossary"), QStringLiteral("Definitions from names dictionaries")},
        {QStringLiteral("monolingual-definition"), QStringLiteral("Definitions from the first dictionary set to Monolingual")},
        {QStringLiteral("bilingual-definition"), QStringLiteral("Definitions from the first dictionary set to Bilingual")},
        {QStringLiteral("monolingual-definition-fallback"), QStringLiteral("Monolingual, or Bilingual when the word has none")},
        {QStringLiteral("bilingual-definition-fallback"), QStringLiteral("Bilingual, or Monolingual when the word has none")},
        {QStringLiteral("sentence"), QStringLiteral("The line, with the word in bold")},
        {QStringLiteral("sentence-plain"), QStringLiteral("The line as plain text")},
        {QStringLiteral("sentence-furigana"),
         QStringLiteral("The line with the game's furigana: 君[きみ]")},
        {QStringLiteral("sentence-furigana-html"),
         QStringLiteral("The line with the game's furigana as ruby HTML")},
        {QStringLiteral("context"), QStringLiteral("The lines read just before this one")},
        {QStringLiteral("previous-sentence"), QStringLiteral("The one line before this one")},
        {QStringLiteral("translation"), QStringLiteral("The line in English, when it was translated")},
        {QStringLiteral("screenshot"), QStringLiteral("Picture of the game screen")},
        {QStringLiteral("audio"), QStringLiteral("Game audio of the line")},
        {QStringLiteral("word-audio"), QStringLiteral("The word spoken (JapanesePod101)")},
        {QStringLiteral("speaker"), QStringLiteral("Who is speaking")},
        {QStringLiteral("source"), QStringLiteral("Game title")},
        {QStringLiteral("console"), QStringLiteral("The console the game is for")},
        {QStringLiteral("url"), QStringLiteral("The game's page, as a web address")},
        {QStringLiteral("frequencies"), QStringLiteral("Frequency list entries")},
        {QStringLiteral("frequency-rank"), QStringLiteral("One frequency rank for sorting")},
        {QStringLiteral("pitch-positions"), QStringLiteral("Pitch accent positions")},
        {QStringLiteral("pitch-categories"), QStringLiteral("Pitch accent patterns: heiban, atamadaka, nakadaka, odaka, kifuku")},
        {QStringLiteral("pitch-graph"), QStringLiteral("Pitch accent drawn as a graph, in the card's text colour")},
        {QStringLiteral("kanji"), QStringLiteral("The kanji of the word")},
        {QStringLiteral("glossary-brief"), QStringLiteral("Definitions without tags or dictionary names")},
        {QStringLiteral("glossary-no-dictionary"), QStringLiteral("Definitions with tags, without dictionary names")},
        {QStringLiteral("dictionary"), QStringLiteral("The first dictionary that has the word")},
        {QStringLiteral("cloze-prefix"), QStringLiteral("The line before the word")},
        {QStringLiteral("cloze-body"), QStringLiteral("The word as written in the line")},
        {QStringLiteral("cloze-suffix"), QStringLiteral("The line after the word")},
        {QStringLiteral("part-of-speech"), QStringLiteral("Word class tags")},
        {QStringLiteral("inflection"), QStringLiteral("How the word was inflected in the line")},
        {QStringLiteral("matched-text"), QStringLiteral("The word as written in the line")},
    };
}

QString CategoryOfTitle(const QString& title) {
    static const QRegularExpression bilingual{QStringLiteral("jmdict|jitendex|ja-en|和英|english"), QRegularExpression::CaseInsensitiveOption};
    static const QRegularExpression monolingual{QStringLiteral("ja-ja|国語|大辞林|大辞泉|広辞苑|明鏡|新明解|辞苑|実用日本語表現辞典"),
                                                QRegularExpression::CaseInsensitiveOption};
    if (!PopupModel::KindOfTitle(title).isEmpty()) {
        return {};
    }
    if (bilingual.match(title).hasMatch()) {
        return QStringLiteral("bilingual");
    }
    if (monolingual.match(title).hasMatch()) {
        return QStringLiteral("monolingual");
    }
    return {};
}

QString CategoryOf(const QString& title, const QHash<QString, QString>& chosen, bool scoped) {
    if (const auto it = chosen.constFind(title); it != chosen.constEnd()) {
        return *it == QStringLiteral("none") ? QString() : *it;
    }
    return scoped ? QString() : CategoryOfTitle(title);
}

QString SingleGlossaryMarker(const QString& dictionary) {
    const QString name = KebabCase(dictionary);
    return name.isEmpty() ? QString() : QStringLiteral("single-glossary-") + name;
}

QList<std::pair<QString, QString>> SingleGlossaryMarkers(const QStringList& dictionaries) {
    QList<std::pair<QString, QString>> out;
    for (const QString& dictionary : dictionaries) {
        const QString marker = SingleGlossaryMarker(dictionary);
        if (!marker.isEmpty() && std::none_of(out.cbegin(), out.cend(), [&marker](const auto& one) { return one.first == marker; })) {
            out.append({marker, QStringLiteral("Definitions from %1 alone").arg(dictionary)});
        }
    }
    return out;
}

QString SingleFrequencyMarker(const QString& dictionary) {
    const QString name = KebabCase(dictionary);
    return name.isEmpty() ? QString() : QStringLiteral("single-frequency-") + name;
}

int MoraCount(const QString& reading) {
    static const QString small = QStringLiteral("ぁぃぅぇぉゃゅょゎァィゥェォャュョヮ");
    int morae = 0;
    for (const QChar character : reading) {
        if (morae == 0 || !small.contains(character)) {
            ++morae;
        }
    }
    return morae;
}

QString PitchGraph(const QString& reading, int position) {
    const int morae = MoraCount(reading);
    if (morae == 0 || position < 0) {
        return {};
    }
    const auto high = [position](int index) { return position == 0 ? index > 0 : position == 1 ? index == 0 : index >= 1 && index < position; };
    const auto x = [](int index) { return 10 + index * 22; };
    const auto y = [&high](int index) { return high(index) ? 7 : 21; };
    QStringList points;
    QString dots;
    for (int i = 0; i <= morae; ++i) {
        points.append(QStringLiteral("%1,%2").arg(x(i)).arg(y(i)));
        if (i < morae) {
            dots += QStringLiteral("<circle cx=\"%1\" cy=\"%2\" r=\"3.2\" fill=\"currentColor\"/>").arg(x(i)).arg(y(i));
        }
    }
    return QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" class=\"pitch-graph\" viewBox=\"0 0 %1 28\" "
                          "style=\"height:1.5em;vertical-align:middle\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"1.6\">"
                          "<polyline points=\"%2\"/>%3<circle cx=\"%4\" cy=\"%5\" r=\"3.2\"/></svg>")
        .arg((morae + 1) * 22 + 10)
        .arg(points.join(u' '), dots)
        .arg(x(morae))
        .arg(y(morae));
}

QString PitchCategory(const QString& reading, int position, bool verb_or_adjective) {
    if (position == 0) {
        return QStringLiteral("heiban");
    }
    if (position < 0) {
        return {};
    }
    if (verb_or_adjective) {
        return QStringLiteral("kifuku");
    }
    if (position == 1) {
        return QStringLiteral("atamadaka");
    }
    return position >= MoraCount(reading) ? QStringLiteral("odaka") : QStringLiteral("nakadaka");
}

QSet<QString> MarkersIn(const QStringList& templates) {
    QSet<QString> out;
    for (const QString& text : templates) {
        auto matches = MarkerPattern().globalMatch(text);
        while (matches.hasNext()) {
            out.insert(matches.next().captured(1));
        }
    }
    return out;
}

bool NeedsScreenshot(const QStringList& templates) {
    return MarkersIn(templates).contains(QStringLiteral("screenshot"));
}

bool NeedsAudio(const QStringList& templates) {
    return MarkersIn(templates).contains(QStringLiteral("audio"));
}

bool NeedsWordAudio(const QStringList& templates) {
    return MarkersIn(templates).contains(QStringLiteral("word-audio"));
}

namespace {
/// Fields that are for the word's own sound, by the names popular note types give them.
bool IsWordAudioField(const QString& field) {
    static const QRegularExpression separators{QStringLiteral("[\\s_\\-]")};
    QString name = field.toLower();
    name.remove(separators);
    static const QStringList names{QStringLiteral("wordaudio"),  QStringLiteral("expressionaudio"),
                                   QStringLiteral("vocabaudio"), QStringLiteral("termaudio"),
                                   QStringLiteral("audio"),      QStringLiteral("vocabularyaudio")};
    return names.contains(name);
}
} // namespace

QMap<QString, QString> OfferWordAudio(const QMap<QString, QString>& mapping) {
    QMap<QString, QString> out = mapping;
    for (auto it = out.begin(); it != out.end(); ++it) {
        if (it.value().trimmed().isEmpty() && IsWordAudioField(it.key())) {
            it.value() = QStringLiteral("{word-audio}");
        }
    }
    return out;
}

QMap<QString, QString> Build(const QMap<QString, QString>& templates, const CardContext& context) {
    QMap<QString, QString> out;
    for (auto it = templates.constBegin(); it != templates.constEnd(); ++it) {
        const QString& text = it.value();
        QString value;
        qsizetype position = 0;
        auto matches = MarkerPattern().globalMatch(text);
        while (matches.hasNext()) {
            const QRegularExpressionMatch match = matches.next();
            value += text.mid(position, match.capturedStart() - position);
            const std::optional<QString> replacement = Value(match.captured(1), context);
            value += replacement ? *replacement : match.captured(0);
            position = match.capturedEnd();
        }
        value += text.mid(position);
        out.insert(it.key(), value);
    }
    return out;
}

QMap<QString, QString> UpdateFields(const QMap<QString, QString>& templates,
                                    const CardContext& context, const QString& key_field) {
    QMap<QString, QString> fields = Build(templates, context);
    for (auto it = fields.begin(); it != fields.end();) {
        const QSet<QString> markers = MarkersIn({templates.value(it.key())});
        const bool only_word_audio = context.word_audio_name.isEmpty() && markers.size() == 1 &&
                                     markers.contains(QStringLiteral("word-audio"));
        const bool keep = it.key() != key_field && !it.value().trimmed().isEmpty() && !only_word_audio;
        it = keep ? std::next(it) : fields.erase(it);
    }
    return fields;
}

QMap<QString, QString> ParseMapping(const QString& json) {
    QMap<QString, QString> out;
    if (json.trimmed().isEmpty()) {
        return out;
    }
    const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8());
    if (!document.isObject()) {
        return out;
    }
    const QJsonObject root = document.object();
    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        out.insert(it.key(), it.value().toString());
    }
    return out;
}

QString MappingToJson(const QMap<QString, QString>& mapping) {
    QJsonObject root;
    for (auto it = mapping.constBegin(); it != mapping.constEnd(); ++it) {
        root.insert(it.key(), it.value());
    }
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QMap<QString, QString> SuggestMapping(const QStringList& fields) {
    static const QRegularExpression separators(QStringLiteral("[\\s_\\-]"));
    const auto among = [](const QString& name, std::initializer_list<const char*> names) {
        for (const char* candidate : names) {
            if (name == QLatin1String(candidate)) {
                return true;
            }
        }
        return false;
    };
    QMap<QString, QString> out;
    for (const QString& field : fields) {
        QString name = field.toLower();
        name.remove(separators);
        QString marker;
        if (among(name, {"expressionfurigana", "furigana", "vocabfurigana", "wordfurigana"})) {
            marker = QStringLiteral("{furigana}");
        } else if (among(name, {"expressionreading", "reading", "vocabreading", "wordreading",
                                "kana", "vocabkana"})) {
            marker = QStringLiteral("{reading}");
        } else if (among(name, {"expression", "word", "vocab", "vocabulary", "vocabkanji", "key",
                                "target", "term", "front"})) {
            marker = QStringLiteral("{expression}");
        } else if (among(name, {"sentencefurigana", "sentencereading"})) {
            marker = QStringLiteral("{sentence-furigana}");
        } else if (among(name, {"sentence", "context", "example", "sentencekanji",
                                "expressionsentence"})) {
            marker = QStringLiteral("{sentence}");
        } else if (among(name, {"englishsentence", "sentenceenglish", "translation",
                                "sentencetranslation", "sentencemeaning"})) {
            marker = QStringLiteral("{translation}");
        } else if (among(name, {"sentenceaudio", "contextaudio"})) {
            marker = QStringLiteral("{audio}");
        } else if (IsWordAudioField(field)) {
            marker = QStringLiteral("{word-audio}");
        } else if (among(name, {"picture", "image", "screenshot", "sentenceimage", "img"})) {
            marker = QStringLiteral("{screenshot}");
        } else if (among(name, {"maindefinition", "meaning", "glossary", "definition",
                                "definitions", "vocabdef", "english", "selectiontext", "back"})) {
            marker = QStringLiteral("{glossary}");
        } else if (among(name, {"frequency", "frequencies", "freq"})) {
            marker = QStringLiteral("{frequencies}");
        } else if (among(name, {"freqsort", "frequencysort", "freqrank"})) {
            marker = QStringLiteral("{frequency-rank}");
        } else if (among(name, {"pitchposition", "pitchpositions", "pitchaccents", "pitch"})) {
            marker = QStringLiteral("{pitch-positions}");
        } else if (among(name, {"pitchcategories", "pitchcategory", "pitchaccentcategories"})) {
            marker = QStringLiteral("{pitch-categories}");
        } else if (among(name, {"source", "miscinfo", "document", "sourcemedia", "game"})) {
            marker = QStringLiteral("{source}");
        } else if (among(name, {"url", "link", "sourceurl"})) {
            marker = QStringLiteral("{url}");
        }
        out.insert(field, marker);
    }
    return out;
}

QString ChooseDeck(const QStringList& decks) {
    for (const QString& each : decks) {
        if (each.contains(QStringLiteral("mining"), Qt::CaseInsensitive)) {
            return each;
        }
    }
    for (const QString& each : decks) {
        if (each != QStringLiteral("Default") && each != QStringLiteral("デフォルト")) {
            return each;
        }
    }
    return decks.isEmpty() ? QString() : decks.first();
}

QString ChooseNoteType(const QStringList& note_types, const std::function<qsizetype(const QString&)>& notes_in_deck,
                       const std::function<QStringList(const QString&)>& fields_of) {
    QString chosen;
    qsizetype most = 0;
    for (const QString& each : note_types) {
        if (const qsizetype count = notes_in_deck(each); count > most) {
            most = count;
            chosen = each;
        }
    }
    if (!chosen.isEmpty()) {
        return chosen;
    }
    for (const QString& each : note_types) {
        const QMap<QString, QString> suggested = SuggestMapping(fields_of(each));
        if (std::any_of(suggested.cbegin(), suggested.cend(), [](const QString& value) { return value.contains(QStringLiteral("{expression}")); })) {
            return each;
        }
    }
    return {};
}

QStringList Tags(const QStringList& tags, const CardContext& context) {
    static const QRegularExpression space(QStringLiteral("[\\s\u3000]+"));
    const QList<std::pair<QString, QString>> stand{{QStringLiteral("{source}"), context.game_title},
                                                   {QStringLiteral("{console}"), context.console},
                                                   {QStringLiteral("{speaker}"), context.line.speaker}};
    QStringList out;
    for (QString tag : tags) {
        bool empty = false;
        for (const auto& [marker, value] : stand) {
            if (tag.contains(marker)) {
                const QString said = value.trimmed().replace(space, QStringLiteral("_"));
                empty = empty || said.isEmpty();
                tag.replace(marker, said);
            }
        }
        if (!empty && !tag.isEmpty() && !out.contains(tag)) {
            out.append(tag);
        }
    }
    return out;
}

} // namespace ReaderApp::CardBuilder
