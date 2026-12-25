// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include "anki/card_fields.h"
#include "anki/card_text.h"
#include "reader/lookup/dictionary_titles.h"
#include "text/unicode.h"

namespace Anki {

namespace {

using Entries = std::vector<ReaderLookup::TermEntry>;
using Strings = std::vector<std::string>;

void ReplaceAll(std::string& text, std::string_view from, std::string_view to) {
    for (std::size_t at = 0; (at = text.find(from, at)) != text.npos; at += to.size()) {
        text.replace(at, from.size(), to);
    }
}

std::string Join(const Strings& parts, std::string_view between) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        out += (i ? std::string(between) : std::string()) + parts[i];
    }
    return out;
}

void AddOnce(Strings& list, std::string one) {
    if (std::find(list.begin(), list.end(), one) == list.end()) {
        list.push_back(std::move(one));
    }
}

Strings Split(std::string_view text) {
    Strings out;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find(' ', at), text.size());
        if (end > at) {
            out.emplace_back(text.substr(at, end - at));
        }
        at = end + 1;
    }
    return out;
}

/// A line as one line on the card: the breaks that fit it to its box go.
std::string Joined(std::string text) {
    std::erase_if(text, [](char c) { return c == '\r' || c == '\n'; });
    return text;
}

/// The same in Anki's furigana form, where a base with a reading needs a space before it.
std::string JoinedFurigana(const std::string& text) {
    std::string out;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text[at] == '\n') {
            const std::size_t end = text.find_first_of(" [\n<", at + 1);
            if (end != text.npos && text[end] == '[') {
                out += ' ';
            }
        } else if (text[at] != '\r') {
            out += text[at];
        }
    }
    return out;
}

std::string LineFurigana(const Card& card, bool html) {
    std::vector<Card::Ruby> sorted = card.ruby;
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    std::string out;
    std::size_t at = 0;
    int character = 0;
    const auto take = [&](int count) {
        const std::size_t from = at;
        for (; count > 0 && at < card.line.size(); --count) {
            (void)Text::Next(card.line, at);
        }
        return card.line.substr(from, at - from);
    };
    for (const Card::Ruby& ruby : sorted) {
        if (ruby.start < character) {
            continue;
        }
        const std::string before = take(ruby.start - character);
        out += html ? EscapeHtml(before) : before;
        const std::string base = take(ruby.length);
        character = ruby.start + ruby.length;
        if (base.empty()) {
            continue;
        }
        if (html) {
            out += "<ruby>" + EscapeHtml(base) + "<rt>" + EscapeHtml(ruby.reading) + "</rt></ruby>";
        } else {
            const bool space = out.empty() || out.back() == ' ' || out.back() == '\n' || out.ends_with("　");
            out += (space ? "" : " ") + base + '[' + ruby.reading + ']';
        }
    }
    const std::string rest = card.line.substr(at);
    out += html ? EscapeHtml(rest) : rest;
    return html ? Joined(out) : JoinedFurigana(EscapeHtml(out));
}

std::string WordFurigana(const Word& word, bool html) {
    std::string out;
    for (const Furigana& part : DistributeFurigana(word.expression, word.reading)) {
        if (html) {
            out += part.reading ? "<ruby>" + EscapeHtml(part.text) + "<rt>" + EscapeHtml(*part.reading) + "</rt></ruby>" : EscapeHtml(part.text);
        } else {
            out += part.reading ? (out.empty() ? "" : " ") + part.text + '[' + *part.reading + ']' : part.text;
        }
    }
    return out;
}

enum class Label { Full, NoDictionary, Brief };

/// Definitions in the list structure Yomitan's cards use, so that styles for them keep working.
std::string Glossary(const Entries& entries, Label label = Label::Full) {
    std::string items;
    for (const auto& entry : entries) {
        const std::string body = GlossaryHtml(entry.glossary_json);
        if (body.empty()) {
            continue;
        }
        Strings said = label == Label::Brief ? Strings() : Split(entry.definition_tags);
        if (label == Label::Full) {
            said.push_back(entry.dictionary);
        }
        items += "<li data-dictionary=\"" + EscapeHtml(entry.dictionary) + "\">" +
                 (said.empty() ? "" : "<i>(" + EscapeHtml(Join(said, ", ")) + ")</i> ") + body + "</li>";
    }
    return items.empty() ? items : "<div style=\"text-align: left;\" class=\"yomitan-glossary\"><ol>" + items + "</ol></div>";
}

std::string CategoryOf(const ReaderLookup::TermEntry& entry, const Card& card, bool by_scope = true) {
    if (const auto set = card.categories.find(entry.dictionary); set != card.categories.end()) {
        return set->second == "none" ? "" : set->second;
    }
    if ((by_scope && entry.scoped) || !KindOfTitle(entry.dictionary).empty()) {
        return {};
    }
    const std::string title = Text::Lower(entry.dictionary);
    const auto has = [&title](std::initializer_list<const char*> parts) {
        return std::any_of(parts.begin(), parts.end(), [&title](const char* part) { return title.find(part) != title.npos; });
    };
    return has({"jmdict", "jitendex", "ja-en", "和英", "english"}) ? "bilingual"
           : has({"ja-ja", "国語", "大辞林", "大辞泉", "広辞苑", "明鏡", "新明解", "辞苑", "実用日本語表現辞典"}) ? "monolingual" : "";
}

std::string KindOf(const ReaderLookup::TermEntry& entry, const Card& card) {
    if (const auto set = card.kinds.find(entry.dictionary); set != card.kinds.end() &&
        (set->second == "word" || set->second == "grammar" || set->second == "kanji" || set->second == "name")) {
        return set->second;
    }
    if (entry.scoped) {
        return "name";
    }
    const std::string kind = KindOfTitle(entry.dictionary);
    std::size_t one = 0;
    if (kind == "kanji" && !entry.expression.empty()) {
        (void)Text::Next(entry.expression, one);
    }
    return kind.empty() || (kind == "kanji" && one != entry.expression.size()) ? "word" : kind;
}

Entries Chosen(const Word& word) {
    return Entries(word.entries.begin(), word.entries.begin() + word.picked);
}

/// The entries for cards: without the dictionaries that are kept off them.
Entries CardEntries(const Word& word, const Card& card) {
    Entries out = Chosen(word);
    std::copy_if(word.entries.begin() + word.picked, word.entries.end(), std::back_inserter(out),
                 [&card](const auto& entry) { return CategoryOf(entry, card, false) != "exclude"; });
    return out;
}

std::string FirstGlossary(const Word& word, const Card& card) {
    if (word.picked > 0) {
        return Glossary(Chosen(word));
    }
    Entries entries = CardEntries(word, card);
    if (!entries.empty()) {
        const std::string first = entries.front().dictionary;
        std::erase_if(entries, [&first](const auto& entry) { return entry.dictionary != first; });
    }
    return Glossary(entries);
}

bool IsLetterOrNumber(char32_t c) {
    if (c < 0x80) {
        return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
    }
    // Punctuation and symbols of the blocks that dictionary titles have; the rest are letters.
    const bool sign = c < 0xC0 ? c != 0xAA && c != 0xB2 && c != 0xB3 && c != 0xB5 && c != 0xB9 && c != 0xBA && !(c >= 0xBC && c <= 0xBE)
                               : c == 0xD7 || c == 0xF7 || (c >= 0x2000 && c <= 0x206F) || (c >= 0x20A0 && c <= 0x20CF) ||
                                     (c >= 0x2190 && c <= 0x245F) || (c >= 0x2500 && c <= 0x2775) || (c >= 0x2794 && c <= 0x2BFF) ||
                                     (c >= 0x3001 && c <= 0x3004) || (c >= 0x3008 && c <= 0x3020) || c == 0x3030 || c == 0x303D ||
                                     c == 0x30A0 || c == 0x30FB || (c >= 0xFE10 && c <= 0xFE6F) || (c >= 0xFF01 && c <= 0xFF0F) ||
                                     (c >= 0xFF1A && c <= 0xFF20) || (c >= 0xFF3B && c <= 0xFF40) || (c >= 0xFF5B && c <= 0xFF65) ||
                                     (c >= 0x1F000 && c <= 0x1FAFF);
    return !sign;
}

/// A dictionary's title as its marker has it: "JMdict (English)" is "jmdict-english".
std::string Kebab(std::string_view title) {
    std::string out;
    for (std::size_t at = 0; at < title.size();) {
        const char32_t c = Text::Next(title, at);
        const bool space = c == ' ' || c == '_' || (c >= 9 && c <= 13) || c == 0xA0 || c == 0x3000 || (c >= 0x2000 && c <= 0x200A);
        if (space || c == '-') {
            if (!out.ends_with('-')) {
                out += '-';
            }
        } else if (IsLetterOrNumber(c)) {
            Text::Append(out, c);
        }
    }
    if (out.starts_with('-')) {
        out.erase(0, 1);
    }
    if (out.ends_with('-')) {
        out.pop_back();
    }
    return Text::Lower(out);
}

std::string NamedTitle(std::string_view wanted, const Strings& titles) {
    Strings names;
    std::transform(titles.begin(), titles.end(), std::back_inserter(names), Kebab);
    const int at = ReaderLookup::NamedDictionary(wanted, names);
    return at < 0 ? std::string() : names[static_cast<std::size_t>(at)];
}

std::string SingleGlossary(const Word& word, std::string_view wanted, Strings titles) {
    if (titles.empty()) {
        for (const auto& entry : word.entries) {
            titles.push_back(entry.dictionary);
        }
    }
    for (const auto& [ending, label] : {std::pair<std::string_view, Label>{"", Label::Full}, {"-brief", Label::Brief},
                                        {"-no-dictionary", Label::NoDictionary}}) {
        if (!wanted.ends_with(ending) || wanted.size() == ending.size()) {
            continue;
        }
        const std::string name = NamedTitle(wanted.substr(0, wanted.size() - ending.size()), titles);
        Entries entries;
        std::copy_if(word.entries.begin(), word.entries.end(), std::back_inserter(entries),
                     [&name](const auto& entry) { return !name.empty() && Kebab(entry.dictionary) == name; });
        if (!entries.empty()) {
            return Glossary(entries, label);
        }
    }
    return {};
}

/// The definitions of the first dictionary of `category` that has the word.
std::string FirstOfCategory(const Word& word, const Card& card, std::string_view category, Label label) {
    for (std::size_t at = 0; at < word.entries.size(); ++at) {
        const auto& first = word.entries[at];
        if (CategoryOf(first, card) != category) {
            continue;
        }
        Entries entries;
        const std::size_t end = at < static_cast<std::size_t>(word.picked) ? static_cast<std::size_t>(word.picked) : word.entries.size();
        for (std::size_t i = 0; i < end; ++i) {
            if (word.entries[i].dictionary == first.dictionary) {
                entries.push_back(word.entries[i]);
            }
        }
        if (std::string html = Glossary(entries, label); !html.empty()) {
            return html;
        }
    }
    return {};
}

/// {monolingual-definition}, {bilingual-definition}, with "-fallback" and then "-brief" or
/// "-no-dictionary"; nothing for another marker.
std::optional<std::string> CategoryGlossary(std::string_view marker, const Card& card) {
    const bool one = marker.starts_with("monolingual-definition");
    if (!one && !marker.starts_with("bilingual-definition")) {
        return std::nullopt;
    }
    marker.remove_prefix(one ? 22 : 20);
    const bool fallback = marker.starts_with("-fallback");
    marker.remove_prefix(fallback ? 9 : 0);
    if (!marker.empty() && marker != "-brief" && marker != "-no-dictionary") {
        return std::nullopt;
    }
    if (!card.word) {
        return std::string();
    }
    const Label label = marker.empty() ? Label::Full : marker == "-brief" ? Label::Brief : Label::NoDictionary;
    if (card.word->picked > 0 && fallback) {
        return Glossary(Chosen(*card.word), label);
    }
    std::string html = FirstOfCategory(*card.word, card, one ? "monolingual" : "bilingual", label);
    return html.empty() && fallback ? FirstOfCategory(*card.word, card, one ? "bilingual" : "monolingual", label) : html;
}

bool IsVerbOrAdjective(const Word& word) {
    bool verb = false, suru = false, noun = false;
    for (const auto& entry : word.entries) {
        for (const std::string& rule : Split(entry.rules)) {
            if (rule.starts_with("vs")) {
                verb = suru = true;
            } else if (rule.starts_with("v1") || rule.starts_with("v5") || rule == "vk" || rule == "vz" || rule.starts_with("adj-i")) {
                verb = true;
            } else if (rule == "n") {
                noun = true;
            }
        }
        const Strings tags = Split(entry.definition_tags);
        noun = noun || std::find(tags.begin(), tags.end(), "n") != tags.end();
    }
    return verb && !(suru && noun);
}

int MoraCount(const std::string& reading) {
    static const std::u16string small = u"ぁぃぅぇぉゃゅょゎァィゥェォャュョヮ";
    int morae = 0;
    for (const char16_t c : Text::ToUtf16(reading)) {
        morae += morae == 0 || small.find(c) == small.npos;
    }
    return morae;
}

/// The pattern as a small picture: a dot a mora, high or low, and a hollow one for what follows.
std::string PitchGraph(const std::string& reading, int position) {
    const int morae = MoraCount(reading);
    if (morae == 0 || position < 0) {
        return {};
    }
    const auto x = [](int i) { return std::to_string(10 + i * 22); };
    const auto y = [position](int i) {
        const bool high = position == 0 ? i > 0 : position == 1 ? i == 0 : i >= 1 && i < position;
        return std::string(high ? "7" : "21");
    };
    Strings points;
    std::string dots;
    for (int i = 0; i <= morae; ++i) {
        points.push_back(x(i) + ',' + y(i));
        if (i < morae) {
            dots += "<circle cx=\"" + x(i) + "\" cy=\"" + y(i) + "\" r=\"3.2\" fill=\"currentColor\"/>";
        }
    }
    return "<svg xmlns=\"http://www.w3.org/2000/svg\" class=\"pitch-graph\" viewBox=\"0 0 " + std::to_string((morae + 1) * 22 + 10) +
           " 28\" style=\"height:1.5em;vertical-align:middle\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"1.6\"><polyline points=\"" +
           Join(points, " ") + "\"/>" + dots + "<circle cx=\"" + x(morae) + "\" cy=\"" + y(morae) + "\" r=\"3.2\"/></svg>";
}

std::string PitchCategory(const std::string& reading, int position, bool verb) {
    return position == 0  ? "heiban"
           : position < 0 ? ""
           : verb         ? "kifuku"
           : position == 1 ? "atamadaka"
           : position >= MoraCount(reading) ? "odaka" : "nakadaka";
}

bool IsKanji(char32_t c) {
    return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0x20000 && c <= 0x2FA1F) || c == 0x3005 || c == 0x3007;
}

std::string KanjiOf(const std::string& text) {
    std::string out;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t from = at;
        if (IsKanji(Text::Next(text, at)) && out.find(text.substr(from, at - from)) == out.npos) {
            out += text.substr(from, at - from);
        }
    }
    return out;
}

/// The line cut at the word: before it, the word, after it. A line without a word is all before.
struct Cut {
    std::string before, word, after;
};
Cut CutLine(const Card& card) {
    const std::u16string line = Text::ToUtf16(card.line);
    if (card.first < 0 || card.last < card.first || static_cast<std::size_t>(card.last) >= line.size()) {
        return {card.line, {}, {}};
    }
    const auto first = static_cast<std::size_t>(card.first), end = static_cast<std::size_t>(card.last) + 1;
    return {Text::ToUtf8(line.substr(0, first)), Text::ToUtf8(line.substr(first, end - first)), Text::ToUtf8(line.substr(end))};
}

std::string Sound(const std::string& name) {
    return name.empty() ? name : "[sound:" + name + ']';
}

/// What a marker stands for, or nothing for one that is not known.
std::optional<std::string> Value(std::string_view m, const Card& c) {
    const Word* w = c.word ? &*c.word : nullptr;
    const std::string none;
    const auto each_position = [w](auto&& use) {
        if (w) {
            for (const Pitch& pitch : w->pitches) {
                for (const int position : pitch.positions) {
                    use(!pitch.reading.empty() ? pitch.reading : !w->reading.empty() ? w->reading : w->expression, position);
                }
            }
        }
    };
    // The word. On a card of the line alone, the line stands in for it.
    if (m == "expression") return w ? w->expression : Joined(EscapeHtml(c.line));
    if (m == "reading") return w ? (w->reading.empty() ? w->expression : w->reading) : none;
    if (m == "furigana" || m == "furigana-plain") return w ? WordFurigana(*w, false) : LineFurigana(c, false);
    if (m == "furigana-html") return w ? WordFurigana(*w, true) : LineFurigana(c, true);
    if (m == "matched-text") return w ? EscapeHtml(w->matched) : none;
    if (m == "inflection") return w ? EscapeHtml(Join(w->reasons, " « ")) : none;
    if (m == "kanji") return w ? KanjiOf(w->expression) : none;
    // The line.
    if (m == "sentence") {
        const Cut cut = CutLine(c);
        return Joined(cut.word.empty() ? EscapeHtml(c.line) : EscapeHtml(cut.before) + "<b>" + EscapeHtml(cut.word) + "</b>" + EscapeHtml(cut.after));
    }
    if (m == "sentence-plain") return Joined(EscapeHtml(c.line));
    if (m == "sentence-furigana" || m == "sentence-furigana-plain") return LineFurigana(c, false);
    if (m == "sentence-furigana-html") return LineFurigana(c, true);
    if (m == "cloze-prefix") return Joined(EscapeHtml(CutLine(c).before));
    if (m == "cloze-body") return Joined(EscapeHtml(CutLine(c).word));
    if (m == "cloze-suffix") return Joined(EscapeHtml(CutLine(c).after));
    if (m == "context") {
        Strings lines;
        std::transform(c.before.begin(), c.before.end(), std::back_inserter(lines), [](const auto& line) { return Joined(EscapeHtml(line)); });
        return Join(lines, "<br>");
    }
    if (m == "previous-sentence") return c.before.empty() ? none : Joined(EscapeHtml(c.before.back()));
    if (m == "translation") {
        std::string text = EscapeHtml(c.translation);
        ReplaceAll(text, "\n", "<br>");
        return text;
    }
    // Where it is from.
    if (m == "source" || m == "document-title") return EscapeHtml(c.title);
    if (m == "url") return EscapeHtml(c.url);
    if (m == "console") return EscapeHtml(c.console);
    if (m == "speaker") return EscapeHtml(c.speaker);
    if (m == "screenshot") return c.picture.empty() ? none : "<img src=\"" + EscapeHtml(c.picture) + "\">";
    if (m == "audio") return Sound(c.audio);
    if (m == "word-audio") return Sound(c.word_audio);
    // Definitions.
    if (m == "glossary") return w ? Glossary(CardEntries(*w, c)) : none;
    if (m == "glossary-first") return w ? FirstGlossary(*w, c) : none;
    if (m == "popup-selection-text") return w && w->picked > 0 ? Glossary(Chosen(*w)) : none;
    if (m == "glossary-brief") return w ? Glossary(CardEntries(*w, c), Label::Brief) : none;
    if (m == "glossary-no-dictionary") return w ? Glossary(CardEntries(*w, c), Label::NoDictionary) : none;
    if (m == "glossary-plain") {
        Strings parts;
        if (w) {
            for (const auto& entry : CardEntries(*w, c)) {
                parts.push_back(GlossaryPlain(entry.glossary_json));
            }
        }
        std::string text = EscapeHtml(Join(parts, "\n"));
        ReplaceAll(text, "\n", "<br>");
        return text;
    }
    if (m == "name-glossary") {
        Entries names = w ? CardEntries(*w, c) : Entries();
        std::erase_if(names, [&c](const auto& entry) { return KindOf(entry, c) != "name"; });
        return Glossary(names);
    }
    if (m == "dictionary") {
        const Entries entries = w ? CardEntries(*w, c) : Entries();
        return entries.empty() ? none : EscapeHtml(entries.front().dictionary);
    }
    if (m == "part-of-speech") {
        Strings tags;
        if (w) {
            for (const auto& entry : w->entries) {
                for (std::string& tag : Split(entry.definition_tags)) {
                    AddOnce(tags, std::move(tag));
                }
            }
        }
        return EscapeHtml(Join(tags, ", "));
    }
    if (m.starts_with("single-glossary-")) return w ? SingleGlossary(*w, m.substr(16), c.dictionaries) : none;
    if (auto by_category = CategoryGlossary(m, c)) return by_category;
    // Frequency and pitch.
    if (m == "frequencies") {
        Strings parts;
        if (w) {
            for (const Frequency& one : w->frequencies) {
                parts.push_back(EscapeHtml(one.dictionary + ": " + one.display));
            }
        }
        return Join(parts, "<br>");
    }
    if (m == "frequency-rank" || m == "frequency-harmonic-rank") {
        const auto rank = w ? HarmonicRank(w->frequencies) : std::nullopt;
        // A word that no list ranks sorts last under the second name, as Yomitan has it.
        return rank ? std::to_string(*rank) : m == "frequency-rank" ? none : "9999999";
    }
    if (m.starts_with("single-frequency-")) {
        Strings titles = c.dictionaries;
        if (w && titles.empty()) {
            for (const Frequency& one : w->frequencies) {
                titles.push_back(one.dictionary);
            }
        }
        const std::string name = NamedTitle(m.substr(17), titles);
        if (w && !name.empty()) {
            for (const Frequency& one : w->frequencies) {
                if (Kebab(one.dictionary) == name) {
                    return EscapeHtml(one.display);
                }
            }
        }
        return none;
    }
    if (m == "pitch-positions" || m == "pitch-accent-positions") {
        Strings positions;
        each_position([&](const std::string&, int position) { AddOnce(positions, std::to_string(position)); });
        if (m == "pitch-positions") {
            return Join(positions, ", ");
        }
        for (std::string& one : positions) {
            one = "<span class=\"pronunciation-downstep-notation\" data-downstep-position=\"" + one + "\">[" + one + "]</span>";
        }
        return positions.size() < 2 ? Join(positions, "") : "<ol><li>" + Join(positions, "</li><li>") + "</li></ol>";
    }
    if (m == "pitch-categories" || m == "pitch-accent-categories") {
        Strings names;
        const bool verb = w && IsVerbOrAdjective(*w);
        each_position([&](const std::string& reading, int position) {
            if (std::string name = PitchCategory(reading, position, verb); !name.empty()) {
                AddOnce(names, std::move(name));
            }
        });
        return Join(names, ",");
    }
    if (m == "pitch-graph" || m == "pitch-accent-graphs") {
        Strings graphs;
        each_position([&](const std::string& reading, int position) {
            if (std::string graph = PitchGraph(reading, position); !graph.empty()) {
                AddOnce(graphs, std::move(graph));
            }
        });
        return Join(graphs, " ");
    }
    return std::nullopt;
}

/// The marker that begins at `at` ("{" there), or nothing. Its name is lower-case letters and
/// hyphens; one that names a dictionary has the letters and digits of its title too.
std::string_view MarkerAt(std::string_view text, std::size_t at) {
    const std::size_t end = text.find_first_of("{} \t\r\n", at + 1);
    if (end == text.npos || text[end] != '}' || end == at + 1) {
        return {};
    }
    const std::string_view name = text.substr(at + 1, end - at - 1);
    const bool plain = std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || c == '-'; });
    const bool single = (name.starts_with("single-glossary-") && name.size() > 16) || (name.starts_with("single-frequency-") && name.size() > 17);
    return plain || (single && name.find("　") == name.npos) ? name : std::string_view();
}

/// Text that opens a cloze ("{{c1::") in a definition would make Anki refuse the note.
std::string WithoutCloze(std::string text) {
    for (std::size_t at = 0; (at = text.find("{{", at)) != text.npos;) {
        std::size_t digit = at + 3;
        while (digit < text.size() && text[digit] >= '0' && text[digit] <= '9') {
            ++digit;
        }
        if (digit > at + 3 && (text[at + 2] == 'c' || text[at + 2] == 'C') && text.compare(digit, 2, "::") == 0) {
            text.replace(at, 2, "&#123;&#123;");
            at += 12;
        } else {
            ++at;
        }
    }
    return text;
}

struct KnownType {
    const char* name;
    std::vector<const char*> marks;
    std::vector<std::pair<const char*, const char*>> fields;
};

const std::vector<KnownType>& KnownTypes() {
    // In the order they are tried.
    static const std::vector<KnownType> types = [] {
        const std::vector<std::pair<const char*, const char*>> lapis{
            {"Expression", "{expression}"}, {"ExpressionFurigana", "{furigana}"}, {"ExpressionReading", "{reading}"},
            {"ExpressionAudio", "{word-audio}"}, {"MainDefinition", "{glossary-first}"}, {"Sentence", "{sentence}"},
            {"SentenceAudio", "{audio}"}, {"Picture", "{screenshot}"}, {"Glossary", "{glossary}"},
            {"PitchPosition", "{pitch-accent-positions}"}, {"PitchCategories", "{pitch-categories}"}, {"Frequency", "{frequencies}"},
            {"FreqSort", "{frequency-harmonic-rank}"}, {"MiscInfo", "{source}"}};
        auto kiku = lapis;
        kiku.emplace_back("SentenceTranslation", "{translation}");
        return std::vector<KnownType>{
            {"Kiku", {"RelatedExpression", "MainDefinition", "IsSentenceCard"}, kiku},
            {"Lapis", {"ExpressionFurigana", "MainDefinition", "IsSentenceCard", "FreqSort"}, lapis},
            {"Senren", {"dictionaryPreference", "selectionText", "definition"},
             {{"word", "{expression}"}, {"reading", "{reading}"}, {"sentence", "{sentence}"}, {"sentenceTranslation", "{translation}"},
              {"definition", "{glossary-first}"}, {"wordAudio", "{word-audio}"}, {"sentenceAudio", "{audio}"}, {"picture", "{screenshot}"},
              {"glossary", "{glossary}"}, {"pitchPositions", "{pitch-accent-positions}"}, {"pitchCategories", "{pitch-categories}"},
              {"frequencies", "{frequencies}"}, {"freqSort", "{frequency-harmonic-rank}"}, {"miscInfo", "{source}"}}},
            {"JPMN", {"PrimaryDefinition", "WordReadingHiragana", "PAPositions"},
             {{"Key", "{expression}"}, {"Word", "{expression}"}, {"WordReading", "{furigana}"}, {"PrimaryDefinition", "{glossary-first}"},
              {"Sentence", "{sentence}"}, {"Picture", "{screenshot}"}, {"WordAudio", "{word-audio}"}, {"SentenceAudio", "{audio}"},
              {"PAGraphs", "{pitch-graph}"}, {"PASilence", "[sound:_silence.wav]"}, {"WordReadingHiragana", "{reading}"},
              {"FrequencySort", "{frequency-harmonic-rank}"}, {"ExtraDefinitions", "{glossary}"}}}};
    }();
    return types;
}

bool Same(const std::string& field, const char* name) {
    return Text::Lower(field) == Text::Lower(name);
}

const KnownType* KnownOf(const Strings& fields) {
    for (const KnownType& type : KnownTypes()) {
        if (std::all_of(type.marks.begin(), type.marks.end(), [&](const char* mark) {
                return std::any_of(fields.begin(), fields.end(), [&](const std::string& field) { return Same(field, mark); });
            })) {
            return &type;
        }
    }
    return nullptr;
}

const char* MarkerForName(const std::string& field) {
    std::string name = Text::Lower(field);
    std::erase_if(name, [](char c) { return c == ' ' || c == '_' || c == '-' || (c >= 9 && c <= 13); });
    static const std::vector<std::pair<const char*, Strings>> names{
        {"{furigana}", {"expressionfurigana", "furigana", "vocabfurigana", "wordfurigana"}},
        {"{reading}", {"expressionreading", "reading", "vocabreading", "wordreading", "kana", "vocabkana"}},
        {"{expression}", {"expression", "word", "vocab", "vocabulary", "vocabkanji", "key", "target", "term", "front"}},
        {"{sentence-furigana}", {"sentencefurigana", "sentencereading"}},
        {"{sentence}", {"sentence", "context", "example", "sentencekanji", "expressionsentence"}},
        {"{translation}", {"englishsentence", "sentenceenglish", "translation", "sentencetranslation", "sentencemeaning"}},
        {"{audio}", {"sentenceaudio", "contextaudio"}},
        {"{word-audio}", {"wordaudio", "expressionaudio", "vocabaudio", "termaudio", "audio", "vocabularyaudio"}},
        {"{screenshot}", {"picture", "image", "screenshot", "sentenceimage", "img"}},
        {"{glossary}", {"maindefinition", "meaning", "glossary", "definition", "definitions", "vocabdef", "english", "selectiontext", "back"}},
        {"{frequencies}", {"frequency", "frequencies", "freq"}},
        {"{frequency-rank}", {"freqsort", "frequencysort", "freqrank"}},
        {"{pitch-positions}", {"pitchposition", "pitchpositions", "pitchaccents", "pitch"}},
        {"{pitch-categories}", {"pitchcategories", "pitchcategory", "pitchaccentcategories"}},
        {"{source}", {"source", "miscinfo", "document", "sourcemedia", "game"}},
        {"{url}", {"url", "link", "sourceurl"}}};
    for (const auto& [marker, known] : names) {
        if (std::find(known.begin(), known.end(), name) != known.end()) {
            return marker;
        }
    }
    return "";
}

} // namespace

Fields BuildFields(const Fields& templates, const Card& card) {
    Fields out;
    for (const auto& [field, text] : templates) {
        std::string value;
        for (std::size_t at = 0; at < text.size();) {
            const std::string_view marker = text[at] == '{' ? MarkerAt(text, at) : std::string_view();
            if (marker.empty()) {
                value += text[at++];
                continue;
            }
            const std::size_t length = marker.size() + 2;
            const std::optional<std::string> found = Value(marker, card);
            value += found ? WithoutCloze(*found) : text.substr(at, length);
            at += length;
        }
        out.emplace_back(field, std::move(value));
    }
    return out;
}

void Pick(Word& word, const std::vector<int>& chosen) {
    Entries first, rest;
    for (std::size_t at = 0; at < word.entries.size(); ++at) {
        const bool is = std::find(chosen.begin(), chosen.end(), static_cast<int>(at)) != chosen.end();
        (is ? first : rest).push_back(std::move(word.entries[at]));
    }
    word.picked = static_cast<int>(first.size());
    word.entries = std::move(first);
    std::move(rest.begin(), rest.end(), std::back_inserter(word.entries));
}

std::vector<std::string> MarkersIn(std::string_view text) {
    Strings out;
    for (std::size_t at = 0; (at = text.find('{', at)) != text.npos; ++at) {
        if (const std::string_view marker = MarkerAt(text, at); !marker.empty()) {
            AddOnce(out, std::string(marker));
        }
    }
    return out;
}

Fields SuggestFields(const std::vector<std::string>& fields) {
    const KnownType* known = KnownOf(fields);
    Fields out;
    for (const std::string& field : fields) {
        const char* marker = known ? "" : MarkerForName(field);
        if (known) {
            for (const auto& [name, value] : known->fields) {
                marker = Same(field, name) ? value : marker;
            }
        }
        out.emplace_back(field, marker);
    }
    return out;
}

std::string KnownNoteType(const std::vector<std::string>& fields) {
    const KnownType* known = KnownOf(fields);
    return known ? known->name : "";
}

std::string DictionaryMarker(std::string_view title) {
    return "single-glossary-" + Kebab(title);
}

std::string ChooseDeck(const std::vector<std::string>& decks) {
    for (const std::string& deck : decks) {
        if (Text::Lower(deck).find("mining") != std::string::npos) {
            return deck;
        }
    }
    for (const std::string& deck : decks) {
        if (deck != "Default" && deck != "デフォルト") {
            return deck;
        }
    }
    return decks.empty() ? std::string() : decks.front();
}

std::string ChooseNoteType(const std::vector<NoteType>& types) {
    const NoteType* chosen = nullptr;
    for (const NoteType& type : types) {
        if (type.notes > (chosen ? chosen->notes : 0)) {
            chosen = &type;
        }
    }
    for (std::size_t i = 0; !chosen && i < types.size(); ++i) {
        for (const auto& [field, marker] : SuggestFields(types[i].fields)) {
            if (marker.find("{expression}") != marker.npos) {
                chosen = &types[i];
            }
        }
    }
    return chosen ? chosen->name : std::string();
}

std::optional<long long> HarmonicRank(const std::vector<Frequency>& frequencies) {
    int count = 0;
    double sum = 0;
    for (const Frequency& one : frequencies) {
        if (one.rank && *one.rank > 0) {
            ++count;
            sum += 1.0 / *one.rank;
        }
    }
    return count ? std::optional(std::llround(count / sum)) : std::nullopt;
}

} // namespace Anki
