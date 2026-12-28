// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "anki/card_template.h"

#include <algorithm>
#include <functional>
#include "text/unicode.h"

namespace Anki {

namespace {

std::string Escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        out += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : c == '"' ? "&quot;" : std::string(1, c);
    }
    return out;
}

/// Whether `text` at `at` begins with `word`, whatever the case of its Latin letters.
bool Begins(std::string_view text, std::size_t at, std::string_view word) {
    if (text.size() - at < word.size()) {
        return false;
    }
    return std::ranges::equal(text.substr(at, word.size()), word, [](char a, char b) {
        return (a >= 'A' && a <= 'Z' ? static_cast<char>(a + 32) : a) == b;
    });
}

/// `text` without its tags; those that `keep` returns text for are replaced with it.
std::string EachTag(std::string_view text, const std::function<std::string(std::string_view)>& replace) {
    std::string out;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = text[at] == '<' ? text.find('>', at) : std::string_view::npos;
        if (end == std::string_view::npos) {
            out += text[at++];
            continue;
        }
        out += replace(text.substr(at, end + 1 - at));
        at = end + 1;
    }
    return out;
}

/// As Anki decides it for {{#Field}}: nothing but white space, line breaks and empty blocks.
bool IsEmpty(std::string_view value) {
    const std::string left = EachTag(value, [](std::string_view tag) {
        std::string name;
        for (const char c : tag) {
            if (c != '<' && c != '>' && c != '/' && c != ' ') {
                name += c;
            }
        }
        return name == "br" || name == "BR" || name == "div" || name == "DIV" ? std::string() : std::string(tag);
    });
    return Text::Trimmed(left).empty();
}

/// What the furigana filters make of 漢字[かんじ]: `make` gets the base and the reading.
std::string Readings(std::string_view value, const std::function<std::string(std::string_view, std::string_view)>& make) {
    std::string text(value);
    for (std::size_t at = 0; (at = text.find("&nbsp;", at)) != std::string::npos; ++at) {
        text.replace(at, 6, " ");
    }
    std::string out;
    std::size_t done = 0;
    for (std::size_t open = 0; (open = text.find('[', open)) != std::string::npos;) {
        const std::size_t close = text.find(']', open + 1);
        // The base goes back to a space or the end of a tag; the space goes with it.
        std::size_t base = open;
        while (base > done && text[base - 1] != ' ' && text[base - 1] != '>') {
            --base;
        }
        if (close == std::string::npos || close == open + 1 || base == open) {
            ++open;
            continue;
        }
        const std::string_view reading = std::string_view(text).substr(open + 1, close - open - 1);
        if (reading.starts_with("sound:")) {
            open = close + 1;
            continue;
        }
        const std::size_t before = base > done && text[base - 1] == ' ' ? base - 1 : base;
        out += text.substr(done, before - done);
        out += make(std::string_view(text).substr(base, open - base), reading);
        done = open = close + 1;
    }
    return out + text.substr(done);
}

/// The clozes of `value` for the first card: {{c1::text::hint}} hidden on the front, others shown.
std::string Clozes(std::string_view value, bool back) {
    std::string out;
    for (std::size_t at = 0; at < value.size();) {
        std::size_t digits = at + 3;
        while (digits < value.size() && value[digits] >= '0' && value[digits] <= '9') {
            ++digits;
        }
        if (!Begins(value, at, "{{c") || digits == at + 3 || value.substr(digits, 2) != "::") {
            out += value[at++];
            continue;
        }
        // The end that belongs to this one: a cloze may hold others.
        std::size_t end = digits + 2;
        for (int depth = 1; end < value.size(); ++end) {
            if (value.substr(end, 2) == "{{") {
                ++depth;
                ++end;
            } else if (value.substr(end, 2) == "}}") {
                if (--depth == 0) {
                    break;
                }
                ++end;
            }
        }
        if (end >= value.size()) {
            out += value[at++];
            continue;
        }
        std::string_view inner = value.substr(digits + 2, end - digits - 2);
        std::string hint = "...";
        if (const std::size_t mark = inner.rfind("::"); mark != std::string_view::npos && inner.find("}}", mark) == std::string_view::npos) {
            hint = inner.substr(mark + 2);
            inner = inner.substr(0, mark);
        }
        const bool first = value.substr(at + 3, digits - at - 3) == "1";
        out += first ? "<span class=\"cloze\">" + (back ? Clozes(inner, back) : "[" + hint + "]") + "</span>"
                     : "<span class=\"cloze-inactive\">" + Clozes(inner, back) + "</span>";
        at = end + 2;
    }
    return out;
}

std::string Filtered(std::string_view filter, const std::string& value, std::string_view field, bool back) {
    if (filter == "furigana") {
        return Readings(value, [](std::string_view base, std::string_view reading) {
            return "<ruby><rb>" + std::string(base) + "</rb><rt>" + std::string(reading) + "</rt></ruby>";
        });
    }
    if (filter == "kana") {
        return Readings(value, [](std::string_view, std::string_view reading) { return std::string(reading); });
    }
    if (filter == "kanji") {
        return Readings(value, [](std::string_view base, std::string_view) { return std::string(base); });
    }
    if (filter == "text") {
        return EachTag(value, [](std::string_view) { return std::string(); });
    }
    if (filter == "cloze") {
        return Clozes(value, back);
    }
    if (filter == "hint") {
        return IsEmpty(value) ? std::string() : "<a class=\"hint\">" + Escape(field) + "</a>";
    }
    if (filter == "type") {
        // On the front an empty box: the answer must not be seen there.
        return back ? value : "<span class=\"furoshiki-type\"></span>";
    }
    return filter.starts_with("tts ") ? std::string() : value;
}

const std::string* FieldOf(const NoteFields& fields, std::string_view name) {
    const auto found = std::ranges::find(fields, name, &NoteFields::value_type::first);
    return found == fields.end() ? nullptr : &found->second;
}

/// Without the sounds: the front that the back shows again is not said again.
std::string WithoutSounds(std::string text) {
    for (std::size_t at = 0; (at = text.find("[sound:", at)) != std::string::npos;) {
        const std::size_t end = text.find(']', at);
        if (end == std::string::npos) {
            break;
        }
        text.erase(at, end + 1 - at);
    }
    return text;
}

std::string Filled(std::string_view side, const CardType& type, const NoteFields& fields, bool back) {
    struct Section {
        std::string_view name;
        bool shown;
    };
    std::vector<Section> open;
    std::string out;
    const auto shown = [&open] { return std::ranges::all_of(open, &Section::shown); };
    const auto add = [&](std::string_view text) {
        if (shown()) {
            out += text;
        }
    };
    while (!side.empty()) {
        // A comment is not looked into, as Anki passes over it.
        const std::size_t comment = side.find("<!--");
        const std::size_t begin = side.find("{{");
        if (comment < begin) {
            const std::size_t end = side.find("-->", comment);
            const std::size_t size = end == std::string_view::npos ? side.size() : end + 3;
            add(side.substr(0, size));
            side.remove_prefix(size);
            continue;
        }
        const std::size_t end = begin == std::string_view::npos ? begin : side.find("}}", begin);
        if (end == std::string_view::npos) {
            add(side);
            break;
        }
        add(side.substr(0, begin));
        const std::string tag = Text::Trimmed(side.substr(begin + 2, end - begin - 2));
        const std::string_view written = side.substr(begin, end + 2 - begin);
        side.remove_prefix(end + 2);
        if (tag.starts_with('#') || tag.starts_with('^')) {
            const std::string name = Text::Trimmed(std::string_view(tag).substr(1));
            const std::string* value = FieldOf(fields, name);
            // The name as the template has it, for its end: a view into the template, which stays.
            const std::size_t at = written.find(name);
            open.push_back({written.substr(at, name.size()), (value != nullptr && !IsEmpty(*value)) == tag.starts_with('#')});
            continue;
        }
        if (tag.starts_with('/')) {
            if (!open.empty() && open.back().name == Text::Trimmed(std::string_view(tag).substr(1))) {
                open.pop_back();
            }
            continue;
        }
        if (!shown()) {
            continue;
        }
        if (tag == "FrontSide") {
            out += back ? WithoutSounds(Filled(type.front, type, fields, false)) : std::string();
            continue;
        }
        if (tag == "Card") {
            out += Escape(type.name);
            continue;
        }
        if (tag == "Tags" || tag == "Type" || tag == "Deck" || tag == "Subdeck" || tag == "CardFlag" || tag == "CardID") {
            continue;
        }
        // The filters stand before the field's name, the nearest to it first in use.
        const std::size_t last = tag.rfind(':');
        const std::string name = Text::Trimmed(last == std::string::npos ? tag : tag.substr(last + 1));
        const std::string* value = FieldOf(fields, name);
        if (value == nullptr) {
            out += Escape(written);
            continue;
        }
        std::string text = *value;
        std::string_view filters = last == std::string::npos ? std::string_view() : std::string_view(tag).substr(0, last);
        while (!filters.empty()) {
            const std::size_t from = filters.rfind(':');
            text = Filtered(Text::Trimmed(from == std::string_view::npos ? filters : filters.substr(from + 1)), text, name, back);
            filters = from == std::string_view::npos ? std::string_view() : filters.substr(0, from);
        }
        out += text;
    }
    return out;
}

/// The stand-ins for what the page does not load: a picture of Anki's collection, a sound.
std::string WithStandIns(std::string_view html) {
    std::string out = EachTag(html, [](std::string_view tag) {
        const bool picture = Begins(tag, 0, "<img") && tag.find("src=\"data:") == std::string_view::npos;
        return picture ? std::string("<span class=\"furoshiki-picture\"></span>") : std::string(tag);
    });
    for (std::size_t at = 0; (at = out.find("[sound:", at)) != std::string::npos;) {
        const std::size_t end = out.find(']', at);
        if (end == std::string::npos) {
            break;
        }
        constexpr std::string_view Play = "<span class=\"furoshiki-sound\"></span>";
        out.replace(at, end + 1 - at, Play);
        at += Play.size();
    }
    return out;
}

std::string Page(std::string_view css, std::string_view body_class, std::string_view body) {
    std::string out =
        "<!doctype html><html><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
        "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'; img-src data:; font-src data:\">"
        "<style>"
        "body{margin:20px;overflow-wrap:break-word;font-family:Arial,\"Noto Sans JP\",\"Yu Gothic UI\",sans-serif;font-size:20px}"
        ".cloze{font-weight:bold;color:blue}hr{height:1px;margin:1em 0;border:0;background:#ccc}"
        ".furoshiki-picture{display:block;width:100%;max-width:360px;aspect-ratio:16/9;margin:12px auto;background:#8a93a0;opacity:.45}"
        ".furoshiki-sound{display:inline-block;width:40px;height:40px;margin:4px;border:1px solid #888;border-radius:50%;box-sizing:border-box;"
        "vertical-align:middle;position:relative}"
        ".furoshiki-sound::after{content:\"\";position:absolute;left:14px;top:10px;border:9px solid transparent;border-left:14px solid #888;border-right:0}"
        ".furoshiki-type{display:inline-block;width:80%;height:1.6em;border:1px solid #888}"
        "a{pointer-events:none}"
        "</style><style>";
    // The CSS cannot end its own element.
    std::string own(css);
    for (std::size_t at = 0; at < own.size(); ++at) {
        if (Begins(own, at, "</style")) {
            own.erase(at, 2);
        }
    }
    out += own;
    out += "</style></head><body class=\"" + std::string(body_class) + "\"><div id=\"qa\">" + std::string(body) + "</div></body></html>";
    return out;
}

} // namespace

std::string FillCard(const CardType& type, const NoteFields& fields, bool back) {
    return Filled(back ? type.back : type.front, type, fields, back);
}

std::string CardPage(const CardType& type, std::string_view css, const NoteFields& fields, bool back) {
    return Page(css, "card card1", WithStandIns(FillCard(type, fields, back)));
}

std::string FieldsPage(const NoteFields& fields) {
    std::string body;
    for (const auto& [name, value] : fields) {
        body += "<section><h1>" + Escape(name) + "</h1><div>" + value + "</div></section>";
    }
    return Page("h1{font-size:13px;margin:0 0 4px;color:#666;font-weight:normal}section{padding:10px 0;border-bottom:1px solid #ddd}", "", WithStandIns(body));
}

bool HasScript(const CardType& type) {
    for (const std::string_view side : {std::string_view(type.front), std::string_view(type.back)}) {
        for (std::size_t at = 0; at < side.size(); ++at) {
            if (Begins(side, at, "<script")) {
                return true;
            }
        }
    }
    return false;
}

} // namespace Anki
