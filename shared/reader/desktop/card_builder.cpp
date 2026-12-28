// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <initializer_list>
#include <vector>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include "anki/field_style.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/glossary.h"
#include "reader/desktop/japanese_text.h"
#include "reader/desktop/popup_model.h"
#include "reader/lookup/dictionary_titles.h"

namespace ReaderApp::CardBuilder {

namespace {

const QRegularExpression& MarkerPattern() {
    // A marker's name is lower-case letters and hyphens; a dictionary's own marker
    // ({single-glossary-...}) also has the letters and digits of its title.
    static const QRegularExpression pattern(QStringLiteral("\\{([a-z\\-]+|single-(?:glossary|frequency)-[^{}\\s]+)\\}"));
    return pattern;
}

/// Escapes Anki cloze openers ("{{c1::") inside substituted marker values so dictionary
/// definitions containing cloze text are not rejected on non-cloze note types, while
/// preserving any cloze markup written in the user's own field template.
QString EscapeAnkiCloze(QString text) {
    static const QRegularExpression cloze(QStringLiteral("\\{\\{(?=[cC]\\d+::)"));
    text.replace(cloze, QStringLiteral("&#123;&#123;"));
    return text;
}

QString Breaks(QString text) {
    text.replace(u'\n', QStringLiteral("<br>"));
    return text;
}

/// A line of the game as one line on the card: where the game broke it to fit its text box
/// (「…』でし / たー」), the card does not. The game and the popup keep the break.
QString Joined(QString text) {
    text.remove(u'\r');
    text.remove(u'\n');
    return text;
}

/// The same for a line in Anki's furigana form: a break just before a base with a reading becomes
/// the space Anki's furigana filter needs to know where that base begins (and hides).
QString JoinedFurigana(QString text) {
    static const QRegularExpression before_reading(QStringLiteral("\\n(?=[^ \\[\\n<]*\\[)"));
    text.replace(before_reading, QStringLiteral(" "));
    return Joined(text);
}

/// The same for a line already made HTML (its ruby): the breaks it was given go.
QString JoinedHtml(QString html) {
    html.remove(QStringLiteral("<br>"));
    return html;
}

/// The line as HTML with [first, last] in bold.
QString SentenceHtml(const QString& text, int first, int last) {
    if (first < 0 || last < first || last >= text.size()) {
        return Joined(EscapeHtml(text));
    }
    return Joined(EscapeHtml(text.left(first)) + QStringLiteral("<b>") +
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

/// Returns entries eligible for cards, filtering out dictionaries marked "exclude" in
/// CardContext::dictionary_categories.
QList<TermEntry> CardEntries(const LookupResult& word, const CardContext& c) {
    QList<TermEntry> entries = word.entries.first(word.picked);
    for (const TermEntry& entry : word.entries.sliced(word.picked)) {
        if (CategoryOf(entry.dictionary, c.dictionary_categories) != QStringLiteral("exclude")) {
            entries.append(entry);
        }
    }
    return entries;
}

QString GlossaryHtml(const LookupResult& word, const CardContext& c, bool first_only) {
    if (first_only && word.picked > 0) {
        return GlossaryHtml(word.entries.first(word.picked));
    }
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

/// The name in a marker's form of the one of `titles` that `wanted` means, or nothing.
QString NamedTitle(const QString& wanted, const QStringList& titles) {
    std::vector<std::string> names;
    for (const QString& title : titles) {
        names.push_back(KebabCase(title).toStdString());
    }
    const int at = ReaderLookup::NamedDictionary(wanted.toStdString(), names);
    return at < 0 ? QString() : QString::fromStdString(names[static_cast<std::size_t>(at)]);
}

/// {single-glossary-NAME}, {single-glossary-NAME-brief}, {single-glossary-NAME-no-dictionary}:
/// `wanted` is what follows "single-glossary-". A dictionary of that whole name comes first.
QString SingleGlossary(const LookupResult& word, const QString& wanted, QStringList titles) {
    if (titles.isEmpty()) {
        for (const TermEntry& entry : word.entries) {
            titles.append(entry.dictionary);
        }
    }
    static const std::pair<const char*, Label> forms[] = {
        {"", Label::Full}, {"-brief", Label::Brief}, {"-no-dictionary", Label::NoDictionary}};
    for (const auto& [suffix, label] : forms) {
        const QLatin1String ending(suffix);
        if (!wanted.endsWith(ending) || wanted.size() == ending.size()) {
            continue;
        }
        const QString name = NamedTitle(wanted.chopped(ending.size()), titles);
        if (name.isEmpty()) {
            continue;
        }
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

/// Returns definitions from the first dictionary matching `category` ("monolingual" or "bilingual")
/// that has an entry for the word, following dictionary priority order.
QString FirstOfCategory(const LookupResult& word, const CardContext& c, const QString& category, Label label) {
    for (qsizetype at = 0; at < word.entries.size(); ++at) {
        const TermEntry& first = word.entries[at];
        if (CategoryOf(first.dictionary, c.dictionary_categories, first.scoped) != category) {
            continue;
        }
        // Of a dictionary with chosen entries, those alone.
        QList<TermEntry> entries;
        for (const TermEntry& entry : at < word.picked ? word.entries.first(word.picked) : word.entries) {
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
    if (c.word->picked > 0 && !match.captured(2).isEmpty()) {
        return GlossaryHtml(c.word->entries.first(c.word->picked), label);
    }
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
    // Yomitan's names for markers that have another name here, so that a field filled in as a
    // note type's guide says for Yomitan makes the same card.
    static const QHash<QString, QString> yomitan_names{
        {QStringLiteral("furigana-plain"), QStringLiteral("furigana")},
        {QStringLiteral("sentence-furigana-plain"), QStringLiteral("sentence-furigana")},
        {QStringLiteral("document-title"), QStringLiteral("source")},
        {QStringLiteral("pitch-accent-graphs"), QStringLiteral("pitch-graph")},
    };
    if (const auto same = yomitan_names.constFind(marker); same != yomitan_names.cend()) {
        return Value(*same, c);
    }
    if (is(u"popup-selection-text")) {
        // Text selected in Yomitan's popup, which note types show in place of the main definition.
        // Here it is the definitions chosen in the popup.
        if (word && word->picked > 0) {
            return GlossaryHtml(*word, c, true);
        }
        return QString();
    }
    if (is(u"pitch-accent-positions")) {
        // As Yomitan writes them: "[3]" in a span that names the position, several in a list.
        QStringList positions;
        if (word) {
            for (const PitchAccent& pitch : word->pitches) {
                for (const int position : pitch.positions) {
                    const QString text = QString::number(position);
                    if (!positions.contains(text)) {
                        positions.append(text);
                    }
                }
            }
        }
        QStringList items;
        for (const QString& position : positions) {
            items.append(QStringLiteral("<span class=\"pronunciation-downstep-notation\" data-downstep-position=\"%1\">[%1]</span>").arg(position));
        }
        if (items.size() < 2) {
            return items.join(QString());
        }
        return QStringLiteral("<ol><li>") + items.join(QStringLiteral("</li><li>")) + QStringLiteral("</li></ol>");
    }
    if (is(u"frequency-harmonic-rank")) {
        // As Yomitan writes it, 9999999 when no list ranks the word, so that such a word sorts last.
        const std::optional<qint64> rank = word ? DictionaryLookup::HarmonicRank(word->frequencies) : std::nullopt;
        return rank ? QString::number(*rank) : QStringLiteral("9999999");
    }
    if (is(u"expression")) {
        // A card of the sentence alone has no word. The line stands in for it, so that a note
        // type made for words (whose first field is the word) still gets a note.
        return word ? word->expression : Joined(EscapeHtml(c.line.text));
    }
    if (is(u"reading")) {
        return word ? (word->reading.isEmpty() ? word->expression : word->reading) : QString();
    }
    if (is(u"furigana")) {
        return word ? JapaneseText::AnkiFurigana(word->expression, word->reading)
                    : JoinedFurigana(EscapeHtml(c.line.ToAnkiFurigana()));
    }
    if (is(u"furigana-html")) {
        return word ? JapaneseText::RubyHtml(word->expression, word->reading)
                    : JoinedHtml(c.line.ToRubyHtml());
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
        return Joined(EscapeHtml(c.line.text));
    }
    if (is(u"translation")) {
        return Breaks(EscapeHtml(c.translation));
    }
    if (is(u"context")) {
        QStringList lines;
        for (const QString& line : c.before) {
            lines.append(Joined(EscapeHtml(line)));
        }
        return lines.join(QStringLiteral("<br>"));
    }
    if (is(u"previous-sentence")) {
        return c.before.isEmpty() ? QString() : Joined(EscapeHtml(c.before.last()));
    }
    if (is(u"sentence-furigana")) {
        return JoinedFurigana(EscapeHtml(c.line.ToAnkiFurigana()));
    }
    if (is(u"sentence-furigana-html")) {
        return JoinedHtml(c.line.ToRubyHtml());
    }
    if (is(u"screenshot")) {
        return c.screenshot_name.isEmpty() ? QString() : CardBuilder::PictureTag(c.screenshot_name);
    }
    if (is(u"audio")) {
        return c.audio_name.isEmpty() ? QString() : CardBuilder::SoundTag(c.audio_name);
    }
    if (is(u"word-audio")) {
        return c.word_audio_name.isEmpty() ? QString() : CardBuilder::SoundTag(c.word_audio_name);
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
    if (is(u"scene")) {
        return c.scene_url.isEmpty() ? QString()
                                     : QStringLiteral("<a href=\"%1\">Open scene</a>").arg(EscapeHtml(c.scene_url));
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
        return Joined(EscapeHtml(cut));
    }
    if (marker.startsWith(QStringLiteral("single-frequency-"))) {
        if (word) {
            QStringList titles = c.dictionary_titles;
            if (titles.isEmpty()) {
                for (const Frequency& frequency : word->frequencies) {
                    titles.append(frequency.dictionary);
                }
            }
            const QString name = NamedTitle(marker.mid(17), titles);
            for (const Frequency& frequency : word->frequencies) {
                if (!name.isEmpty() && KebabCase(frequency.dictionary) == name) {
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
        return word ? SingleGlossary(*word, marker.mid(16), c.dictionary_titles) : QString();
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
        {QStringLiteral("word-audio"), QStringLiteral("Word pronunciation")},
        {QStringLiteral("speaker"), QStringLiteral("Who is speaking")},
        {QStringLiteral("source"), QStringLiteral("Game title")},
        {QStringLiteral("console"), QStringLiteral("The console the game is for")},
        {QStringLiteral("url"), QStringLiteral("The game's page, as a web address")},
        {QStringLiteral("frequencies"), QStringLiteral("Frequency list entries")},
        {QStringLiteral("frequency-rank"), QStringLiteral("One frequency rank for sorting")},
        {QStringLiteral("frequency-harmonic-rank"), QStringLiteral("One frequency rank for sorting, 9999999 when no list ranks the word")},
        {QStringLiteral("pitch-positions"), QStringLiteral("Pitch accent positions")},
        {QStringLiteral("pitch-accent-positions"), QStringLiteral("Pitch accent positions as Yomitan writes them: [3]")},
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
    return QString::fromStdString(ReaderLookup::CategoryOfTitle(title.toStdString()));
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

QMap<QString, QString> YomitanWordAudio(const QMap<QString, QString>& mapping) {
    // In Yomitan {audio} is the word's pronunciation; here it is the line's. A field named for the
    // word's sound that holds {audio} alone was set up as a Yomitan guide says. A field named
    // "Audio" alone is left as it is: it may be meant for the line.
    static const QRegularExpression separators{QStringLiteral("[\\s_\\-]")};
    QMap<QString, QString> out = mapping;
    for (auto it = out.begin(); it != out.end(); ++it) {
        QString name = it.key().toLower();
        name.remove(separators);
        if (it.value().trimmed() == QStringLiteral("{audio}") && name != QStringLiteral("audio") && IsWordAudioField(it.key())) {
            it.value() = QStringLiteral("{word-audio}");
        }
    }
    return out;
}

void PlaceMarker(QMap<QString, QString>& templates, const QString& marker, const QString& field) {
    if (!field.isEmpty() && templates.value(field).contains(marker)) {
        // Where the user has it in that field stays as it is.
        for (auto it = templates.begin(); it != templates.end(); ++it) {
            if (it.key() != field) {
                it->remove(QStringLiteral("<br>") + marker).remove(marker);
            }
        }
        return;
    }
    for (QString& text : templates) {
        text.remove(QStringLiteral("<br>") + marker).remove(marker);
    }
    if (!field.isEmpty()) {
        QString& text = templates[field];
        text += text.trimmed().isEmpty() ? marker : QStringLiteral("<br>") + marker;
    }
}

QString FieldWith(const QMap<QString, QString>& templates, const QStringList& fields, const QString& marker) {
    for (const QString& field : fields) {
        if (templates.value(field).contains(marker)) {
            return field;
        }
    }
    return {};
}

QMap<QString, QString> Build(const QMap<QString, QString>& templates, const CardContext& context,
                             const QMap<QString, QString>& styles) {
    QMap<QString, QString> out;
    for (auto it = templates.constBegin(); it != templates.constEnd(); ++it) {
        const QString& text = it.value();
        const std::string style = styles.value(it.key()).toStdString();
        QString value;
        qsizetype position = 0;
        auto matches = MarkerPattern().globalMatch(text);
        while (matches.hasNext()) {
            const QRegularExpressionMatch match = matches.next();
            value += text.mid(position, match.capturedStart() - position);
            std::optional<QString> replacement = Value(match.captured(1), context);
            if (replacement && !style.empty() && match.captured(1) == QStringLiteral("sentence")) {
                replacement = QString::fromStdString(Anki::StyleWord(replacement->toStdString(), style));
            }
            if (replacement && replacement->isEmpty() && match.captured(1) == QStringLiteral("scene") && value.endsWith(QStringLiteral("<br>"))) {
                value.chop(4); // no link on this card: no empty line for it either
            }
            value += replacement ? EscapeAnkiCloze(*replacement) : match.captured(0);
            position = match.capturedEnd();
        }
        value += text.mid(position);
        out.insert(it.key(), style.empty() ? value : QString::fromStdString(Anki::StyleField(value.toStdString(), style)));
    }
    return out;
}

QString PictureTag(const QString& name) {
    return QStringLiteral("<img src=\"") + EscapeHtml(name) + QStringLiteral("\">");
}

QString SoundTag(const QString& name) {
    return QStringLiteral("[sound:") + name + u']';
}

namespace {
/// The file names of the sounds a field's value plays, in order.
QStringList SoundsIn(const QString& value) {
    static const QRegularExpression sound{QStringLiteral("\\[sound:([^\\]]+)\\]")};
    QStringList out;
    auto matches = sound.globalMatch(value);
    while (matches.hasNext()) {
        out.append(matches.next().captured(1));
    }
    return out;
}

/// A word's recording as this app names it in Anki (WordAudio::FileName), also after Anki
/// added something to the name to keep it apart from another file.
bool IsWordRecording(const QString& name) {
    return name.startsWith(QStringLiteral("reader_word_"));
}

/// A line's clip as the desktop and Android apps name it: the app's prefix, which has
/// "reader_" in it, and the time in milliseconds.
bool IsLineClip(const QString& name) {
    static const QRegularExpression clip{
        QStringLiteral("^[a-z0-9_]*reader_[a-z_]*\\d{10,}[^/\\\\]*\\.(ogg|m4a)$")};
    return !IsWordRecording(name) && clip.match(name).hasMatch();
}
} // namespace

QString KeptWordAudio(const QMap<QString, QString>& templates, const QMap<QString, QString>& existing) {
    for (auto it = templates.constBegin(); it != templates.constEnd(); ++it) {
        if (!MarkersIn({it.value()}).contains(QStringLiteral("word-audio"))) {
            continue;
        }
        for (const QString& name : SoundsIn(existing.value(it.key()))) {
            if (IsWordRecording(name)) {
                return name;
            }
        }
    }
    return {};
}

QMap<QString, QString> Updatable(const QMap<QString, QString>& templates, const QMap<QString, QString>& built,
                                 const QString& key_field, bool has_word_audio,
                                 const QMap<QString, QString>& existing) {
    QMap<QString, QString> fields = built;
    for (auto it = fields.begin(); it != fields.end();) {
        const QSet<QString> markers = MarkersIn({templates.value(it.key())});
        const bool for_word_audio = !has_word_audio && markers.contains(QStringLiteral("word-audio"));
        // A field for the pronunciation alone is never written on an update, also when one was
        // fetched: what the note plays there may be a recording the user chose.
        const bool only_word_audio = markers.size() == 1 && markers.contains(QStringLiteral("word-audio"));
        // A field for the line's clip and the pronunciation together, written without a
        // pronunciation: a sound the note holds there that is not one of the app's line clips
        // may be the pronunciation, and would be lost.
        bool may_hold_pronunciation = false;
        if (for_word_audio && markers.size() > 1) {
            for (const QString& name : SoundsIn(existing.value(it.key()))) {
                may_hold_pronunciation = may_hold_pronunciation || !IsLineClip(name);
            }
        }
        const bool keep = it.key() != key_field && !it.value().trimmed().isEmpty() && !only_word_audio &&
                          !may_hold_pronunciation;
        it = keep ? std::next(it) : fields.erase(it);
    }
    return fields;
}

QMap<QString, QString> UpdateFields(const QMap<QString, QString>& templates,
                                    const CardContext& context, const QString& key_field,
                                    const QMap<QString, QString>& existing) {
    CardContext with = context;
    if (with.word_audio_name.isEmpty()) {
        // The pronunciation the note already has is written again with the rest of its field.
        with.word_audio_name = KeptWordAudio(templates, existing);
    }
    return Updatable(templates, Build(templates, with), key_field, !with.word_audio_name.isEmpty(), existing);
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

namespace {

/// A popular note type: its name, fields that together tell it apart, and what goes in each field.
struct NoteTemplate {
    const char* name;
    std::vector<const char*> marks;
    std::vector<std::pair<const char*, const char*>> fields;
};

const std::vector<NoteTemplate>& NoteTemplates() {
    // Kiku has Lapis's fields and two more, so it is tried first. SelectionText and
    // SentenceFurigana are left empty: these note types show them in place of the main
    // definition and of the sentence, and the sentence's furigana here has no bold word.
    static const std::vector<NoteTemplate> templates{
        {"Kiku",
         {"RelatedExpression", "MainDefinition", "IsSentenceCard"},
         {{"Expression", "{expression}"},
          {"ExpressionFurigana", "{furigana}"},
          {"ExpressionReading", "{reading}"},
          {"ExpressionAudio", "{word-audio}"},
          {"MainDefinition", "{glossary-first}"},
          {"Sentence", "{sentence}"},
          {"SentenceTranslation", "{translation}"},
          {"SentenceAudio", "{audio}"},
          {"Picture", "{screenshot}"},
          {"Glossary", "{glossary}"},
          {"PitchPosition", "{pitch-accent-positions}"},
          {"PitchCategories", "{pitch-categories}"},
          {"Frequency", "{frequencies}"},
          {"FreqSort", "{frequency-harmonic-rank}"},
          {"MiscInfo", "{source}"}}},
        {"Lapis",
         {"ExpressionFurigana", "MainDefinition", "IsSentenceCard", "FreqSort"},
         {{"Expression", "{expression}"},
          {"ExpressionFurigana", "{furigana}"},
          {"ExpressionReading", "{reading}"},
          {"ExpressionAudio", "{word-audio}"},
          {"MainDefinition", "{glossary-first}"},
          {"Sentence", "{sentence}"},
          {"SentenceAudio", "{audio}"},
          {"Picture", "{screenshot}"},
          {"Glossary", "{glossary}"},
          {"PitchPosition", "{pitch-accent-positions}"},
          {"PitchCategories", "{pitch-categories}"},
          {"Frequency", "{frequencies}"},
          {"FreqSort", "{frequency-harmonic-rank}"},
          {"MiscInfo", "{source}"}}},
        {"Senren",
         {"dictionaryPreference", "selectionText", "definition"},
         {{"word", "{expression}"},
          {"reading", "{reading}"},
          {"sentence", "{sentence}"},
          {"sentenceTranslation", "{translation}"},
          {"definition", "{glossary-first}"},
          {"wordAudio", "{word-audio}"},
          {"sentenceAudio", "{audio}"},
          {"picture", "{screenshot}"},
          {"glossary", "{glossary}"},
          {"pitchPositions", "{pitch-accent-positions}"},
          {"pitchCategories", "{pitch-categories}"},
          {"frequencies", "{frequencies}"},
          {"freqSort", "{frequency-harmonic-rank}"},
          {"miscInfo", "{source}"}}},
        {"JPMN",
         {"PrimaryDefinition", "WordReadingHiragana", "PAPositions"},
         {{"Key", "{expression}"},
          {"Word", "{expression}"},
          {"WordReading", "{furigana}"},
          {"PrimaryDefinition", "{glossary-first}"},
          {"Sentence", "{sentence}"},
          {"Picture", "{screenshot}"},
          {"WordAudio", "{word-audio}"},
          {"SentenceAudio", "{audio}"},
          {"PAGraphs", "{pitch-graph}"},
          {"PASilence", "[sound:_silence.wav]"},
          {"WordReadingHiragana", "{reading}"},
          {"FrequencySort", "{frequency-harmonic-rank}"},
          {"ExtraDefinitions", "{glossary}"}}},
    };
    return templates;
}

const NoteTemplate* TemplateFor(const QStringList& fields) {
    for (const NoteTemplate& each : NoteTemplates()) {
        if (std::all_of(each.marks.begin(), each.marks.end(), [&](const char* field) {
                return fields.contains(QLatin1String(field), Qt::CaseInsensitive);
            })) {
            return &each;
        }
    }
    return nullptr;
}

} // namespace

QString KnownNoteType(const QStringList& fields) {
    const NoteTemplate* known = TemplateFor(fields);
    return known ? QString::fromLatin1(known->name) : QString();
}

QMap<QString, QString> SuggestMapping(const QStringList& fields) {
    if (const NoteTemplate* known = TemplateFor(fields)) {
        QMap<QString, QString> out;
        for (const QString& field : fields) {
            QString marker;
            for (const auto& [name, value] : known->fields) {
                if (field.compare(QLatin1String(name), Qt::CaseInsensitive) == 0) {
                    marker = QString::fromUtf8(value);
                }
            }
            out.insert(field, marker);
        }
        return out;
    }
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

LookupResult Pick(LookupResult word, const QList<int>& chosen) {
    QList<TermEntry> first, rest;
    for (qsizetype at = 0; at < word.entries.size(); ++at) {
        (chosen.contains(static_cast<int>(at)) ? first : rest).append(word.entries[at]);
    }
    word.picked = static_cast<int>(first.size());
    word.entries = first + rest;
    return word;
}

QString GameDeck(const QString& usual, const QString& title) {
    const QString name = QString(title).replace(QStringLiteral("::"), QStringLiteral(":")).simplified();
    return usual.isEmpty() ? name : usual + QStringLiteral("::") + name;
}

QString ScopeOf(const QString& deck, const QString& usual) {
    return !usual.isEmpty() && deck.startsWith(usual + QStringLiteral("::")) ? usual : deck;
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
