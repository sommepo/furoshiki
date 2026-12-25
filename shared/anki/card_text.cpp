// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <nlohmann/json.hpp>
#include "anki/card_text.h"
#include "text/unicode.h"

namespace Anki {

namespace {

using Json = nlohmann::json;

bool IsOneOf(std::string_view value, std::initializer_list<std::string_view> options) {
    return std::find(options.begin(), options.end(), value) != options.end();
}

void ReplaceAll(std::string& text, std::string_view from, std::string_view to) {
    for (std::size_t at = 0; (at = text.find(from, at)) != text.npos; at += to.size()) {
        text.replace(at, from.size(), to);
    }
}

std::string NumberText(const Json& value) {
    const double number = value.get<double>();
    if (number == std::floor(number) && std::abs(number) < 9e18) {
        return std::to_string(static_cast<long long>(number));
    }
    char text[40];
    std::snprintf(text, sizeof text, "%.15g", number);
    return text;
}

std::string ScalarText(const Json& value) {
    if (value.is_string()) {
        return value.get<std::string>();
    }
    if (value.is_number()) {
        return NumberText(value);
    }
    return value.is_boolean() ? (value.get<bool>() ? "true" : "false") : "";
}

const Json& Member(const Json& object, const char* name) {
    static const Json none;
    const auto found = object.find(name);
    return found == object.end() ? none : *found;
}

std::string TextOf(const Json& object, const char* name) {
    const Json& value = Member(object, name);
    return value.is_string() ? value.get<std::string>() : std::string();
}

void AppendText(std::string& out, std::string_view text) {
    std::string escaped = EscapeHtml(text);
    ReplaceAll(escaped, "\n", "<br>");
    out += escaped;
}

std::string TrimBreaks(const std::string& html) {
    std::string text = Text::Trimmed(html);
    while (true) {
        std::string shorter = text;
        if (shorter.starts_with("<br>")) {
            shorter.erase(0, 4);
        }
        if (shorter.ends_with("<br>")) {
            shorter.resize(shorter.size() - 4);
        }
        shorter = Text::Trimmed(shorter);
        if (shorter == text) {
            return text;
        }
        text = std::move(shorter);
    }
}

std::string StyleToCss(const Json& style) {
    std::string out;
    for (const auto& [key, value] : style.items()) {
        if (value.is_structured() || value.is_null()) {
            continue;
        }
        std::string property;
        for (const char c : key) {
            if (c >= 'A' && c <= 'Z') {
                property += '-';
                property += static_cast<char>(c + 32);
            } else {
                property += c;
            }
        }
        if (property.empty() || !std::all_of(property.begin(), property.end(), [](char c) { return (c >= 'a' && c <= 'z') || c == '-'; })) {
            continue;
        }
        const std::string text = ScalarText(value);
        if (text.find_first_of(";{}") != text.npos) {
            continue;
        }
        out += property + ": " + text + "; ";
    }
    return Text::Trimmed(out);
}

struct ListState {
    bool ordered{};
    int index{};
    int depth{};
};

/// The structure as the dictionary has it: lists, tables, ruby, styles and data attributes.
void Full(const Json& node, std::string& out) {
    if (node.is_array()) {
        for (const Json& child : node) {
            Full(child, out);
        }
        return;
    }
    if (!node.is_object()) {
        node.is_string() ? AppendText(out, node.get_ref<const std::string&>()) : void(out += ScalarText(node));
        return;
    }
    const std::string tag = TextOf(node, "tag");
    const Json& content = Member(node, "content");
    if (tag == "br") {
        out += "<br>";
        return;
    }
    if (tag == "img") {
        return;
    }
    if (!IsOneOf(tag, {"ruby", "rt", "rp", "table", "thead", "tbody", "tfoot", "tr", "td", "th", "span", "div", "ol", "ul", "li",
                       "details", "summary", "a"})) {
        Full(content, out);
        return;
    }
    out += '<' + tag;
    if (const Json& style = Member(node, "style"); style.is_object()) {
        if (const std::string css = StyleToCss(style); !css.empty()) {
            out += " style=\"" + EscapeHtml(css) + '"';
        }
    }
    if (const Json& data = Member(node, "data"); data.is_object()) {
        for (const auto& [key, value] : data.items()) {
            out += " data-sc-";
            for (std::size_t at = 0; at < key.size();) {
                const char32_t c = Text::Next(key, at);
                out += c < 0x80 && (std::isalnum(static_cast<int>(c)) || c == '_' || c == '-') ? static_cast<char>(c) : '-';
            }
            out += "=\"" + EscapeHtml(ScalarText(value)) + '"';
        }
    }
    for (const char* attribute : {"lang", "title"}) {
        if (node.contains(attribute)) {
            out += std::string(" ") + attribute + "=\"" + EscapeHtml(ScalarText(node[attribute])) + '"';
        }
    }
    if (tag == "td" || tag == "th") {
        for (const auto& [name, attribute] : {std::pair{"colSpan", "colspan"}, std::pair{"rowSpan", "rowspan"}}) {
            if (node.contains(name)) {
                const Json& span = node[name];
                out += std::string(" ") + attribute + "=\"" + (span.is_number() ? NumberText(span) : "1") + '"';
            }
        }
    }
    if (tag == "a") {
        const std::string href = TextOf(node, "href");
        if (href.starts_with("http://") || href.starts_with("https://")) {
            out += " href=\"" + EscapeHtml(href) + '"';
        }
    }
    out += '>';
    Full(content, out);
    out += "</" + tag + '>';
}

/// The few inline tags the plain text is made from. Styles say nothing there.
void Simple(const Json& node, std::string& out, ListState& list) {
    if (node.is_array()) {
        for (const Json& child : node) {
            Simple(child, out, list);
        }
        return;
    }
    if (!node.is_object()) {
        node.is_string() ? AppendText(out, node.get_ref<const std::string&>()) : void(out += ScalarText(node));
        return;
    }
    const auto block = [&out] {
        if (!out.empty() && !out.ends_with("<br>")) {
            out += "<br>";
        }
    };
    const std::string tag = TextOf(node, "tag");
    const Json& content = Member(node, "content");
    if (tag == "br") {
        out += "<br>";
    } else if (IsOneOf(tag, {"img", "rt", "rp"})) {
        // left out
    } else if (IsOneOf(tag, {"div", "details", "tr"})) {
        block();
        Simple(content, out, list);
        block();
    } else if (tag == "summary") {
        Simple(content, out, list);
        block();
    } else if (tag == "ol" || tag == "ul") {
        ListState inner{tag == "ol", 0, list.depth + 1};
        block();
        Simple(content, out, inner);
        block();
    } else if (tag == "li") {
        block();
        for (int i = 1; i < list.depth; ++i) {
            out += "&nbsp;&nbsp;";
        }
        ++list.index;
        out += list.ordered ? std::to_string(list.index) + ". " : "• ";
        ListState inner{list.ordered, 0, list.depth};
        Simple(content, out, inner);
    } else {
        Simple(content, out, list);
        if (tag == "td" || tag == "th") {
            out += " &nbsp;";
        }
    }
}

std::string StripTags(std::string html) {
    std::string out;
    for (std::size_t at = 0; at < html.size();) {
        const std::size_t end = html[at] == '<' ? html.find('>', at + 1) : html.npos;
        if (end == html.npos || end == at + 1) {
            out += html[at++];
            continue;
        }
        if (html.compare(at, end - at + 1, "<br>") == 0) {
            out += '\n';
        }
        at = end + 1;
    }
    ReplaceAll(out, "&lt;", "<");
    ReplaceAll(out, "&gt;", ">");
    ReplaceAll(out, "&quot;", "\"");
    ReplaceAll(out, "&amp;", "&");
    std::string lines;
    for (const char c : out) {
        if (c != '\n' || lines.empty() || lines.back() != '\n') {
            lines += c;
        }
    }
    return Text::Trimmed(lines);
}

std::vector<std::string> Definitions(const std::string& glossary_json, bool full) {
    const Json glossary = Json::parse(glossary_json, nullptr, false);
    std::vector<std::string> out;
    if (!glossary.is_array()) {
        return out;
    }
    for (const Json& item : glossary) {
        std::string html;
        if (item.is_string()) {
            AppendText(html, item.get_ref<const std::string&>());
        } else if (item.is_object()) {
            const std::string type = TextOf(item, "type");
            if (type == "text") {
                AppendText(html, TextOf(item, "text"));
            } else if (type == "structured-content") {
                ListState list;
                full ? Full(Member(item, "content"), html) : Simple(Member(item, "content"), html, list);
            }
        }
        if (std::string text = TrimBreaks(html); !text.empty()) {
            out.push_back(std::move(text));
        }
    }
    return out;
}

bool IsKana(char16_t c) {
    return (c >= u'ぁ' && c <= u'ゖ') || c == u'ゝ' || c == u'ゞ' || (c >= u'ァ' && c <= u'ヺ') || c == u'ヽ' || c == u'ヾ' || c == u'ー';
}

std::u16string Hiragana(std::u16string text) {
    for (char16_t& c : text) {
        if ((c >= u'ァ' && c <= u'ヶ') || c == u'ヽ' || c == u'ヾ') {
            c = static_cast<char16_t>(c - 0x60);
        }
    }
    return text;
}

struct Group {
    std::u16string text;
    bool kana{};
};

/// Where the reading of each group ends, or false when the reading does not fit the word.
bool Match(const std::vector<Group>& groups, std::size_t index, const std::u16string& reading, std::size_t position,
           std::vector<std::size_t>& ends) {
    if (index == groups.size()) {
        return position == reading.size();
    }
    if (groups[index].kana) {
        const std::u16string plain = Hiragana(groups[index].text);
        ends[index] = position + plain.size();
        return reading.compare(position, plain.size(), plain) == 0 && Match(groups, index + 1, reading, ends[index], ends);
    }
    // At least one character of the reading, the shortest that fits.
    const bool last = index + 1 == groups.size();
    for (std::size_t end = last ? std::max(reading.size(), position + 1) : position + 1; end <= reading.size(); ++end) {
        ends[index] = end;
        if (Match(groups, index + 1, reading, end, ends)) {
            return true;
        }
    }
    return false;
}

} // namespace

std::string EscapeHtml(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    }
    return out;
}

std::string GlossaryHtml(const std::string& glossary_json) {
    const std::vector<std::string> items = Definitions(glossary_json, true);
    if (items.size() < 2) {
        return items.empty() ? std::string() : items.front();
    }
    std::string out = "<ul>";
    for (const std::string& item : items) {
        out += "<li>" + item + "</li>";
    }
    return out + "</ul>";
}

std::string GlossaryPlain(const std::string& glossary_json) {
    std::string out;
    bool first = true;
    for (std::string& definition : Definitions(glossary_json, false)) {
        out += (first ? "" : "; ") + StripTags(std::move(definition));
        first = false;
    }
    return out;
}

std::vector<Furigana> DistributeFurigana(const std::string& expression, const std::string& reading) {
    if (reading.empty() || reading == expression) {
        return {{expression, std::nullopt}};
    }
    std::vector<Group> groups;
    for (const char16_t c : Text::ToUtf16(expression)) {
        if (groups.empty() || groups.back().kana != IsKana(c)) {
            groups.push_back({{}, IsKana(c)});
        }
        groups.back().text += c;
    }
    if (std::all_of(groups.begin(), groups.end(), [](const Group& group) { return group.kana; })) {
        return {{expression, std::nullopt}};
    }
    const std::u16string read = Text::ToUtf16(reading);
    std::vector<std::size_t> ends(groups.size());
    if (!Match(groups, 0, Hiragana(read), 0, ends)) {
        return {{expression, reading}};
    }
    std::vector<Furigana> out;
    for (std::size_t i = 0, from = 0; i < groups.size(); from = ends[i++]) {
        out.push_back({Text::ToUtf8(groups[i].text),
                       groups[i].kana ? std::nullopt : std::optional(Text::ToUtf8(read.substr(from, ends[i] - from)))});
    }
    return out;
}

std::string KindOfTitle(std::string_view title) {
    const std::string lower = Text::Lower(title);
    const auto has = [&lower](std::initializer_list<const char*> parts) {
        return std::any_of(parts.begin(), parts.end(), [&lower](const char* part) { return lower.find(part) != lower.npos; });
    };
    if (has({"grammar", "文法", "文型", "語法", "dojg", "bunpro", "絵でわかる日本語", "日本語教師"})) {
        return "grammar";
    }
    if (has({"jmnedict", "人名"})) {
        return "name";
    }
    // "Kanjium" is a list of pitch accents, not of characters.
    for (std::size_t at = 0; (at = lower.find("kanji", at)) != lower.npos; at += 5) {
        if (lower.compare(at + 5, 2, "um") != 0) {
            return "kanji";
        }
    }
    return has({"漢字", "字典", "字源", "字通", "漢和"}) ? "kanji" : "";
}

} // namespace Anki
