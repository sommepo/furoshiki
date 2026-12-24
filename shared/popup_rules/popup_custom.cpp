// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "popup_rules/popup_custom.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <nlohmann/json.hpp>

namespace PopupCustom {

namespace {

/// Text needs this much contrast, and dim text a little more than the least that can be read.
constexpr double Readable = 4.5, DimReadable = 5.5;
/// Under this an accent is as good as not there.
constexpr double Visible = 1.6;

Colour Mixed(const Colour& a, const Colour& b, double of_a) {
    const auto one = [of_a](int x, int y) { return static_cast<int>(std::lround(x * of_a + y * (1 - of_a))); };
    return {one(a.red, b.red), one(a.green, b.green), one(a.blue, b.blue)};
}

double Brightness(const Colour& colour) {
    const auto linear = [](int of) {
        const double v = of / 255.0;
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(colour.red) + 0.7152 * linear(colour.green) + 0.0722 * linear(colour.blue);
}

int HexDigit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/// A colour as a stylesheet writes it at `text`'s start, "#rrggbb" or "rgb(r, g, b...".
Colour Written(std::string_view text) {
    if (text.starts_with('#')) {
        return Colour::Of(text.substr(0, 7));
    }
    const std::size_t open = text.starts_with("rgba(") ? 5 : text.starts_with("rgb(") ? 4 : 0;
    if (open == 0 || text.find(')') == std::string_view::npos) {
        return {};
    }
    std::array<int, 3> parts{};
    std::size_t at = open;
    for (int& part : parts) {
        while (at < text.size() && (text[at] == ' ' || text[at] == ',')) {
            ++at;
        }
        const std::size_t from = at;
        for (; at < text.size() && text[at] >= '0' && text[at] <= '9'; ++at) {
            part = std::min(255, part * 10 + (text[at] - '0'));
        }
        if (at == from) {
            return {};
        }
    }
    return {parts[0], parts[1], parts[2]};
}

/// The variable `name`'s colour in a stylesheet: the last one counts, as in the page.
Colour Variable(std::string_view css, std::string_view name, const Colour& otherwise) {
    const std::string start = "--" + std::string(name) + ":";
    Colour out = otherwise;
    for (std::size_t at = css.find(start); at != std::string_view::npos; at = css.find(start, at + 1)) {
        const std::size_t value = css.find_first_not_of(" \t\r\n", at + start.size());
        if (value != std::string_view::npos) {
            if (const Colour colour = Written(css.substr(value)); colour.Valid()) {
                out = colour;
            }
        }
    }
    return out;
}

} // namespace

std::string Colour::Hex() const {
    if (!Valid()) {
        return {};
    }
    constexpr std::string_view digits = "0123456789abcdef";
    std::string out = "#";
    for (const int part : {red, green, blue}) {
        out += digits[static_cast<std::size_t>(part >> 4 & 15)];
        out += digits[static_cast<std::size_t>(part & 15)];
    }
    return out;
}

Colour Colour::Of(std::string_view text) {
    if ((text.size() != 7 && text.size() != 9) || text[0] != '#' ||
        !std::all_of(text.begin() + 1, text.end(), [](char c) { return HexDigit(c) >= 0; })) {
        return {};
    }
    text.remove_prefix(text.size() - 6);
    const auto part = [&](std::size_t at) { return HexDigit(text[at]) * 16 + HexDigit(text[at + 1]); };
    return {part(0), part(2), part(4)};
}

const std::vector<Swatch>& Grounds() {
    static const std::vector<Swatch> all{{"Black", {0x08, 0x08, 0x0a}},  {"Charcoal", {0x26, 0x28, 0x2c}}, {"Indigo", {0x10, 0x1a, 0x3a}},
                                         {"Teal", {0x07, 0x2a, 0x30}},   {"Green", {0x10, 0x28, 0x1b}},    {"Wine", {0x38, 0x10, 0x1c}},
                                         {"Brown", {0x2b, 0x1c, 0x12}},  {"Violet", {0x24, 0x16, 0x3c}},   {"Grey", {0xd9, 0xdb, 0xe0}},
                                         {"Cream", {0xfb, 0xf8, 0xf1}},  {"White", {0xff, 0xff, 0xff}}};
    return all;
}

const std::vector<Swatch>& Texts() {
    static const std::vector<Swatch> all{{"White", {0xff, 0xff, 0xff}},      {"Cream", {0xec, 0xe5, 0xd3}}, {"Pale blue", {0xcf, 0xdc, 0xf5}},
                                         {"Pale green", {0xcf, 0xe8, 0xd2}}, {"Amber", {0xf2, 0xc9, 0x7a}}, {"Pink", {0xf5, 0xc6, 0xd0}},
                                         {"Brown", {0x4a, 0x34, 0x21}},      {"Navy", {0x1c, 0x2f, 0x5e}},  {"Dark green", {0x1f, 0x4a, 0x32}},
                                         {"Wine", {0x6b, 0x1c, 0x30}},       {"Black", {0x16, 0x16, 0x1a}}};
    return all;
}

const std::vector<Swatch>& Highlights() {
    static const std::vector<Swatch> all{{"White", {0xff, 0xff, 0xff}},  {"Red", {0xd9, 0x47, 0x2b}},  {"Orange", {0xe0, 0x8a, 0x2e}},
                                         {"Yellow", {0xe5, 0xc0, 0x4a}}, {"Green", {0x6f, 0xae, 0x5a}}, {"Teal", {0x3f, 0xb0, 0xa3}},
                                         {"Blue", {0x4f, 0x93, 0xd8}},   {"Violet", {0x8a, 0x78, 0xd6}}, {"Pink", {0xe0, 0x7f, 0xa4}},
                                         {"Black", {0x16, 0x16, 0x1a}}};
    return all;
}

std::vector<Swatch> TextsOn(const Colour& ground) {
    std::vector<Swatch> out;
    for (const Swatch& one : Texts()) {
        if (Contrast(one.colour, ground) >= Readable) {
            out.push_back(one);
        }
    }
    return out;
}

const std::vector<FontChoice>& FontChoices() {
    // All but Gothic, which every system has, come with the apps: the desktop's
    // PopupWeb::SetUserStyle puts them in the page, Android's page loads them from the app. The
    // families after them are for a design read by another program.
    static const std::vector<FontChoice> all{
        {"gothic", "Gothic", R"("Noto Sans JP", "Noto Sans CJK JP", "Yu Gothic UI", "Meiryo", "Hiragino Sans", sans-serif)"},
        {"mincho", "Mincho", R"("Zen Old Mincho", "Noto Serif JP", "Noto Serif CJK JP", "Yu Mincho", "Hiragino Mincho ProN", serif)"},
        {"rounded", "Rounded", R"("M PLUS Rounded 1c", "Hiragino Maru Gothic ProN", "Noto Sans JP", "Yu Gothic UI", sans-serif)"},
        {"zen-kaku", "Zen Kaku", R"("Zen Kaku Gothic New", "Noto Sans JP", "Yu Gothic UI", sans-serif)"},
        {"dot", "DotGothic16", R"("DotGothic16", "Noto Sans JP", "Yu Gothic UI", sans-serif)"}};
    return all;
}

Own OwnOf(std::string_view css) {
    Own own;
    // What the page has where a style says nothing (base.css).
    own.ground = Variable(css, "ground", {20, 20, 28});
    own.text = Variable(css, "text", {0xff, 0xff, 0xff});
    own.accent = Variable(css, "accent", own.text);
    own.top = css.find("--top:") != std::string_view::npos;
    own.corners = css.find("--win-tl:") != std::string_view::npos;
    return own;
}

Drawn DrawnWith(const Values& values, const Own& own) {
    Drawn out;
    out.ground = values.ground.Valid() ? values.ground : own.ground;
    if (values.text.Valid()) {
        out.text = values.text;
    } else if (!values.ground.Valid() || Contrast(own.text, out.ground) >= Readable) {
        out.text = own.text;
    } else {
        out.text = Brightness(out.ground) > 0.3 ? Colour{0x1c, 0x20, 0x26} : Colour{0xec, 0xe9, 0xe2};
    }
    // The style's own highlight, or the text's colour where it would not show on the background.
    out.accent = values.highlight.Valid()                                                    ? values.highlight
                 : values.ground.Valid() && Contrast(own.accent, out.ground) < Visible ? out.text
                                                                                             : own.accent;
    return out;
}

std::string Css(const Values& values, const Own& own) {
    const Drawn drawn = DrawnWith(values, own);
    std::vector<std::pair<std::string, std::string>> variables;
    std::string rules;
    if (values.ground.Valid() || values.text.Valid()) {
        const Colour& t = drawn.text;
        const Colour& g = drawn.ground;
        double dim = 0.72;
        while (dim < 1 && Contrast(Mixed(t, g, dim), g) < DimReadable) {
            dim += 0.04;
        }
        const std::string dimmed = Mixed(t, g, std::min(1.0, dim)).Hex(), line = Mixed(t, g, 0.28).Hex(), letters = t.Hex();
        variables = {{"ground", g.Hex()},   {"text", letters},       {"dim", dimmed},  {"raised", Mixed(t, g, 0.13).Hex()},
                     {"rule", line},        {"edge", line},          {"headword", letters}, {"box", "transparent"},
                     {"box-pressed", Mixed(t, g, 0.2).Hex()}, {"sign", letters}, {"book", dimmed}, {"accent", drawn.accent.Hex()}};
        if (own.top) {
            variables.emplace_back("top", letters);
        }
        rules += ".popup { color: var(--text); border-color: var(--rule); }\n"
                 ".popup .headword, .popup .headword rt { color: var(--text); }\n"
                 ".popup .entry + .entry { border-top-color: var(--rule); }\n"
                 ".popup .tag { color: var(--dim); background: var(--raised); border-color: transparent; }\n"
                 ".popup .card { color: var(--text); background: transparent; border-color: var(--rule); }\n";
    }
    if (values.ground.Valid() && own.corners) {
        // The colour chosen in the lit corner, the others away from the text's, so that the text
        // is read as well on each of them.
        const bool dark = Brightness(drawn.text) > Brightness(values.ground);
        const Colour away = dark ? Colour{0, 0, 0} : Colour{0xff, 0xff, 0xff};
        const std::pair<const char*, double> corners[] = {{"win-tl", 1}, {"win-tr", 0.8}, {"win-bl", 0.62}, {"win-br", 0.4}};
        for (const auto& [name, of_ground] : corners) {
            variables.emplace_back(name, Mixed(values.ground, away, of_ground).Hex());
        }
        if (!dark) { // its hard black shadow would blur dark letters
            rules += ".popup, .popup .headword, .popup .headword rt, .popup .dictionary-name, .popup .who-name, "
                     ".popup .glyph { text-shadow: none; }\n.popup .card svg { filter: none; }\n";
        }
    }
    if (values.highlight.Valid()) {
        const Colour& h = values.highlight;
        variables.emplace_back("accent", h.Hex());
        if (own.top) {
            variables.emplace_back("top", h.Hex());
        }
        rules += ".popup .entry.unknown .headword { background: rgba(" + std::to_string(h.red) + ", " + std::to_string(h.green) + ", " +
                 std::to_string(h.blue) + ", 0.34); box-shadow: none; }\n";
    }
    for (const FontChoice& one : FontChoices()) {
        if (one.id == values.font) {
            // The apps' fonts have one weight each, and a bold made from it fills small kanji in.
            rules += ".popup, .popup * { font-family: " + one.stack + " !important; font-synthesis-weight: none; }\n";
        }
    }
    std::string out;
    if (!variables.empty()) {
        // On the popup as well as the page: a design's finer colours (home/src/popup_design.h)
        // stand on the popup.
        out = ":root, .popup { ";
        for (const auto& [name, value] : variables) {
            out += "--" + name + ": " + value + " !important; ";
        }
        out += "}\n";
    }
    return out + rules;
}

bool TextFits(const Values& values, const Own& own) {
    if (!values.text.Valid()) {
        return true;
    }
    const std::vector<Swatch> readable = TextsOn(DrawnWith(values, own).ground);
    return std::any_of(readable.begin(), readable.end(), [&](const Swatch& one) { return one.colour == values.text; });
}

Offered OfferedFor(const Values& values, const Own& own) {
    const auto with = [](const Colour& first, const std::vector<Swatch>& swatches) {
        std::vector<Swatch> out{{"Default", first}};
        out.insert(out.end(), swatches.begin(), swatches.end());
        return out;
    };
    Values without_text = values, without_highlight = values;
    without_text.text = {};
    without_highlight.highlight = {};
    return {with(own.ground, Grounds()), with(DrawnWith(without_text, own).text, TextsOn(DrawnWith(values, own).ground)),
            with(DrawnWith(without_highlight, own).accent, Highlights())};
}

std::string OfferedJson(const Values& values, const Own& own) {
    using nlohmann::json;
    const Offered offered = OfferedFor(values, own);
    const auto list = [](const std::vector<Swatch>& swatches) {
        json out = json::array();
        for (const Swatch& one : swatches) {
            out.push_back({{"name", one.name}, {"colour", out.empty() ? std::string() : one.colour.Hex()}, {"shown", one.colour.Hex()}});
        }
        return out;
    };
    json fonts = json::array({{{"id", ""}, {"name", "Default"}}});
    for (const FontChoice& one : FontChoices()) {
        fonts.push_back({{"id", one.id}, {"name", one.name}});
    }
    return json{{"css", Css(values, own)}, {"fonts", fonts}, {"grounds", list(offered.grounds)}, {"texts", list(offered.texts)},
                {"highlights", list(offered.highlights)}}.dump(-1, ' ', false, json::error_handler_t::replace);
}

double Contrast(const Colour& a, const Colour& b) {
    const double x = Brightness(a), y = Brightness(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

} // namespace PopupCustom
