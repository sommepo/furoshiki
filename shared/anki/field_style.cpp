// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "anki/field_style.h"

#include <algorithm>
#include <initializer_list>
#include "text/unicode.h"

namespace Anki {

namespace {

void Set(TextMarks& marks, std::string_view mark, bool on) {
    if (mark == "bold") {
        marks.bold = on;
    } else if (mark == "italic") {
        marks.italic = on;
    } else if (mark == "underline") {
        marks.underline = on;
    } else if (std::ranges::find(HighlightNames, mark) != HighlightNames.end()) {
        marks.highlight = on ? std::string(mark) : std::string();
    }
}

bool Has(const TextMarks& marks, std::string_view mark) {
    return mark == "bold"        ? marks.bold
           : mark == "italic"    ? marks.italic
           : mark == "underline" ? marks.underline
                                 : !mark.empty() && marks.highlight == mark;
}

TextMarks MarksOf(std::string_view list) {
    TextMarks out;
    while (!list.empty()) {
        const std::size_t end = std::min(list.find(','), list.size());
        Set(out, list.substr(0, end), true);
        list.remove_prefix(std::min(end + 1, list.size()));
    }
    return out;
}

std::string ListOf(const TextMarks& marks) {
    std::string out;
    const auto add = [&out](std::string_view mark) {
        out += out.empty() ? "" : ",";
        out += mark;
    };
    if (marks.bold) {
        add("bold");
    }
    if (marks.italic) {
        add("italic");
    }
    if (marks.underline) {
        add("underline");
    }
    if (!marks.highlight.empty()) {
        add(marks.highlight);
    }
    return out;
}

/// `box`: the element that has the highlight's colour, "span", or "div" around blocks.
std::string Opening(const TextMarks& marks, std::string_view box = "span") {
    std::string out;
    if (!marks.highlight.empty()) {
        out += "<" + std::string(box) + " style=\"background-color: " + std::string(HighlightColour(marks.highlight)) + "\">";
    }
    out += marks.bold ? "<b>" : "";
    out += marks.italic ? "<i>" : "";
    out += marks.underline ? "<u>" : "";
    return out;
}

std::string Closing(const TextMarks& marks, std::string_view box = "span") {
    std::string out;
    out += marks.underline ? "</u>" : "";
    out += marks.italic ? "</i>" : "";
    out += marks.bold ? "</b>" : "";
    if (!marks.highlight.empty()) {
        out += "</" + std::string(box) + ">";
    }
    return out;
}

/// Whether anything is left to read without the tags, sounds and spaces.
bool HasText(std::string_view html) {
    std::string left;
    for (std::size_t at = 0; at < html.size();) {
        const bool sound = html.substr(at).starts_with("[sound:");
        if (html[at] == '<' || sound) {
            const std::size_t end = html.find(sound ? ']' : '>', at);
            if (end != std::string_view::npos) {
                at = end + 1;
                continue;
            }
        }
        if (html.substr(at).starts_with("&nbsp;")) {
            at += 6;
            continue;
        }
        left += html[at++];
    }
    return !Text::Trimmed(left).empty();
}

void Replace(std::string& text, std::string_view from, std::string_view to) {
    for (std::size_t at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size()) {
        text.replace(at, from.size(), to);
    }
}

} // namespace

FieldStyle FieldStyle::Of(std::string_view text) {
    FieldStyle out;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find(' '), text.size());
        const std::string_view part = text.substr(0, end);
        if (part.starts_with("word=")) {
            out.word = MarksOf(part.substr(5));
        } else if (part.starts_with("field=")) {
            out.field = MarksOf(part.substr(6));
        }
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return out;
}

std::string FieldStyle::Text() const {
    const FieldStyle usual;
    std::string out;
    if (word != usual.word) {
        out = "word=" + ListOf(word);
    }
    if (field != usual.field) {
        out += (out.empty() ? "field=" : " field=") + ListOf(field);
    }
    return out;
}

std::string_view HighlightColour(std::string_view name) {
    return name == "yellow"  ? "rgba(255, 212, 0, 0.45)"
           : name == "green" ? "rgba(80, 200, 90, 0.4)"
           : name == "blue"  ? "rgba(70, 160, 255, 0.4)"
           : name == "pink"  ? "rgba(255, 110, 170, 0.4)"
                             : "";
}

bool TakesStyle(std::string_view field_template) {
    std::string left(field_template);
    for (const std::string_view media : {"{audio}", "{word-audio}", "{screenshot}", "{pitch-graph}"}) {
        Replace(left, media, "");
    }
    return HasText(left);
}

bool HasMark(std::string_view style, bool word, std::string_view mark) {
    const FieldStyle now = FieldStyle::Of(style);
    return Has(word ? now.word : now.field, mark);
}

std::string ToggleMark(std::string_view style, bool word, std::string_view mark) {
    FieldStyle now = FieldStyle::Of(style);
    TextMarks& marks = word ? now.word : now.field;
    Set(marks, mark, !Has(marks, mark));
    return now.Text();
}

std::string StyleWord(std::string_view sentence, std::string_view style) {
    std::string out(sentence);
    const FieldStyle now = FieldStyle::Of(style);
    if (now.word != FieldStyle{}.word) {
        // The sentence's own text is escaped: the only <b> in it is the word's.
        Replace(out, "</b>", "\x01"); // a stand-in, as the closing marks may have a </b> themselves
        Replace(out, "<b>", Opening(now.word));
        Replace(out, "\x01", Closing(now.word));
    }
    return out;
}

std::string StyleField(std::string_view value, std::string_view style) {
    const TextMarks marks = FieldStyle::Of(style).field;
    if (marks == TextMarks{} || !HasText(value)) {
        return std::string(value);
    }
    // The colour of a span does not reach behind the blocks in it, as definitions have them.
    const bool blocks = std::ranges::any_of(std::initializer_list<std::string_view>{"<div", "<ol", "<ul", "<p>", "<p ", "<table"},
                                            [&](std::string_view tag) { return value.find(tag) != std::string_view::npos; });
    const std::string_view box = blocks ? "div" : "span";
    return Opening(marks, box) + std::string(value) + Closing(marks, box);
}

} // namespace Anki
