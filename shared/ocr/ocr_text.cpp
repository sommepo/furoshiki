// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_text.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string_view>

namespace Ocr {

namespace {

bool KanaOnly(const std::u32string& text) {
    if (text.empty()) {
        return false;
    }
    return std::all_of(text.begin(), text.end(),
                       [](char32_t c) { return (c >= 0x3040 && c <= 0x30FF) || c == U' ' || c == U'　' || c == U'\t'; });
}

bool In(char32_t c, std::u32string_view set) {
    return set.find(c) != std::u32string_view::npos;
}

/// How a sentence ends.
constexpr std::u32string_view Ends = U"。！？!?」』…）)";
/// What a game draws after its text and is not text: the mark that asks for a button.
constexpr std::u32string_view Trailing = U"▼▽▾▿♥♡★☆◆◇■□●○◎→↓⏎⤵ 　";

/// A letter of the scripts at U+3000 and above (kana, kanji, full-width letters), as Java's
/// Character.isLetter has them there.
bool WideLetter(char32_t c) {
    return (c >= 0x3041 && c <= 0x3096) || (c >= 0x309D && c <= 0x309F) || (c >= 0x30A1 && c <= 0x30FA) || (c >= 0x30FC && c <= 0x30FF) ||
           c == 0x3005 || c == 0x3006 || (c >= 0x3031 && c <= 0x3035) || c == 0x303B || c == 0x303C || (c >= 0x3400 && c <= 0x4DBF) ||
           (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF21 && c <= 0xFF3A) || (c >= 0xFF41 && c <= 0xFF5A) ||
           (c >= 0xFF66 && c <= 0xFF9F) || (c >= 0x20000 && c <= 0x3FFFF);
}

bool Blank(char32_t c) {
    return c == U' ' || c == U'　' || c == U'\t' || c == U'\n' || c == U'\r';
}

struct Box {
    const Line* line{};
    int left{}, top{}, right{}, bottom{};
    [[nodiscard]] int Thick() const {
        return line->upright ? right - left : bottom - top;
    }
};

} // namespace

std::u32string Text::Joined() const {
    std::u32string out;
    for (const TextLine& line : lines) {
        out += line.text;
    }
    return out;
}

std::vector<std::array<float, 4>> Text::Boxes() const {
    std::vector<std::array<float, 4>> out;
    for (const TextLine& line : lines) {
        if (line.boxes.size() != line.text.size()) {
            return {};
        }
        out.insert(out.end(), line.boxes.begin(), line.boxes.end());
    }
    return out;
}

bool IsJapanese(char32_t c) {
    return (c >= 0x3040 && c <= 0x30FF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0xFF66 && c <= 0xFF9F) || c == 0x3005 || c == 0x3007;
}

bool HasJapanese(const std::u32string& text) {
    return std::any_of(text.begin(), text.end(), IsJapanese);
}

bool StrayAfterEnd(const std::u32string& glyphs) {
    if (glyphs.size() < 2) {
        return false;
    }
    const char32_t last = glyphs.back();
    const char32_t before = glyphs[glyphs.size() - 2];
    if (!In(before, Ends)) {
        return false;
    }
    // What may close a line after its end: a quote's end, a mark of a question or of feeling.
    if (In(last, U"」』）)！？!?…")) {
        return false;
    }
    // Words stay, but for the long-vowel mark, which no word ends a line on after a stop.
    return last == U'ー' || !WideLetter(last);
}

int AfterLastEnd(const std::u32string& glyphs) {
    int end = -1;
    for (int i = static_cast<int>(glyphs.size()) - 1; i >= 0; --i) {
        if (In(glyphs[static_cast<size_t>(i)], U"。！？!?")) {
            end = i;
            break;
        }
    }
    if (end < 0) {
        return 0;
    }
    const int after = static_cast<int>(glyphs.size()) - 1 - end;
    if (after < 1 || after > 3) {
        return 0;
    }
    for (size_t i = static_cast<size_t>(end) + 1; i < glyphs.size(); ++i) {
        if (In(glyphs[i], U"」』）)…！？!?")) {
            return 0;
        }
    }
    return after;
}

Text Clean(const std::vector<Line>& lines, int width, int height) {
    std::vector<Box> all;
    for (const Line& line : lines) {
        if (line.glyphs.empty()) {
            continue;
        }
        Box box{&line, line.glyphs[0].left, line.glyphs[0].top, line.glyphs[0].right, line.glyphs[0].bottom};
        for (const Glyph& glyph : line.glyphs) {
            box.left = std::min(box.left, glyph.left);
            box.top = std::min(box.top, glyph.top);
            box.right = std::max(box.right, glyph.right);
            box.bottom = std::max(box.bottom, glyph.bottom);
        }
        all.push_back(box);
    }
    // Furigana: a short line of kana alone, lying on a taller line right under it, or standing
    // right of a wider column.
    std::vector<Box> kept;
    for (const Box& ruby : all) {
        bool is_ruby = false;
        if (KanaOnly(ruby.line->Text())) {
            for (const Box& base : all) {
                if (&base == &ruby || base.line->upright != ruby.line->upright ||
                    static_cast<float>(ruby.Thick()) >= static_cast<float>(base.Thick()) * 0.7f) {
                    continue;
                }
                const auto thick = static_cast<float>(base.Thick());
                if (ruby.line->upright) {
                    is_ruby = static_cast<float>(ruby.left) >= static_cast<float>(base.right) - thick * 0.3f &&
                              static_cast<float>(ruby.left) <= static_cast<float>(base.right) + thick * 0.8f && ruby.top < base.bottom &&
                              ruby.bottom > base.top;
                } else {
                    is_ruby = static_cast<float>(ruby.bottom) <= static_cast<float>(base.top) + thick * 0.3f &&
                              static_cast<float>(ruby.bottom) >= static_cast<float>(base.top) - thick * 0.8f && ruby.left < base.right &&
                              ruby.right > base.left;
                }
                if (is_ruby) {
                    break;
                }
            }
        }
        if (!is_ruby) {
            kept.push_back(ruby);
        }
    }
    // The game's mark after its text read as a line of its own: one or two characters lying just
    // past the end of a full row, beside it.
    std::vector<bool> mark(kept.size(), false);
    for (size_t i = 0; i < kept.size(); ++i) {
        const Box& small = kept[i];
        if (small.line->upright || small.line->glyphs.size() > 2) {
            continue;
        }
        for (size_t j = 0; j < kept.size(); ++j) {
            const Box& row = kept[j];
            if (i == j || row.line->upright || row.line->glyphs.size() < 4) {
                continue;
            }
            const auto thick = static_cast<float>(row.Thick());
            if (static_cast<float>(small.left) >= static_cast<float>(row.right) - thick * 0.5f &&
                static_cast<float>(small.left) <= static_cast<float>(row.right) + thick * 1.5f &&
                std::abs(static_cast<float>(small.top + small.bottom) / 2.0f - static_cast<float>(row.top + row.bottom) / 2.0f) <= thick * 1.5f) {
                mark[i] = true;
                break;
            }
        }
    }
    std::vector<size_t> order(kept.size());
    for (size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    const bool columns = !kept.empty() && std::all_of(kept.begin(), kept.end(), [](const Box& box) { return box.line->upright; });
    if (columns) {
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return kept[a].right > kept[b].right; });
    } else {
        auto row_of = [&](size_t i) {
            return std::lround(static_cast<double>(kept[i].top) / std::max(kept[i].bottom - kept[i].top, 1));
        };
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            const long ra = row_of(a), rb = row_of(b);
            return ra != rb ? ra < rb : kept[a].left < kept[b].left;
        });
    }
    int last_row = -1;
    for (size_t k = 0; k < order.size(); ++k) {
        if (HasJapanese(kept[order[k]].line->Text()) && !mark[order[k]]) {
            last_row = static_cast<int>(k);
        }
    }
    Text out;
    for (size_t k = 0; k < order.size(); ++k) {
        const Box& box = kept[order[k]];
        if (!HasJapanese(box.line->Text()) || mark[order[k]]) {
            continue;
        }
        std::vector<Glyph> glyphs;
        for (const Glyph& glyph : box.line->glyphs) {
            if (!Blank(glyph.code)) {
                glyphs.push_back(glyph);
            }
        }
        auto codes = [&] {
            std::u32string text;
            for (const Glyph& glyph : glyphs) {
                text.push_back(glyph.code);
            }
            return text;
        };
        while (!glyphs.empty() && (In(glyphs.back().code, Trailing) || StrayAfterEnd(codes()))) {
            glyphs.pop_back();
        }
        if (static_cast<int>(k) == last_row) {
            const int drop = AfterLastEnd(codes());
            glyphs.resize(glyphs.size() - static_cast<size_t>(drop));
        }
        if (glyphs.empty()) {
            continue;
        }
        TextLine line;
        line.upright = box.line->upright;
        for (const Glyph& glyph : glyphs) {
            line.text.push_back(glyph.code);
            line.boxes.push_back({static_cast<float>(glyph.left) / static_cast<float>(width), static_cast<float>(glyph.top) / static_cast<float>(height),
                                  static_cast<float>(glyph.right - glyph.left) / static_cast<float>(width),
                                  static_cast<float>(glyph.bottom - glyph.top) / static_cast<float>(height)});
        }
        out.lines.push_back(std::move(line));
    }
    return out;
}

namespace {

/// Whether at most `allowed` characters must be put in, taken out or changed to make `a` into `b`.
bool Within(const std::u32string& a, const std::u32string& b, size_t allowed) {
    const size_t apart = a.size() > b.size() ? a.size() - b.size() : b.size() - a.size();
    if (apart > allowed) {
        return false;
    }
    std::vector<size_t> previous(b.size() + 1), current(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) {
        previous[j] = j;
    }
    for (size_t i = 1; i <= a.size(); ++i) {
        current[0] = i;
        size_t best = current[0];
        for (size_t j = 1; j <= b.size(); ++j) {
            current[j] = std::min({previous[j] + 1, current[j - 1] + 1, previous[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
            best = std::min(best, current[j]);
        }
        if (best > allowed) {
            return false;
        }
        std::swap(previous, current);
    }
    return previous[b.size()] <= allowed;
}

} // namespace

bool SameText(const std::u32string& a, const std::u32string& b) {
    if (a == b) {
        return true;
    }
    const size_t shorter = std::min(a.size(), b.size());
    return shorter >= 8 && Within(a, b, std::max<size_t>(1, shorter / 20));
}

bool SameStanding(const std::u32string& a, const std::u32string& b) {
    return SameText(a, b) || Within(a, b, std::min(a.size(), b.size()) / 5);
}

bool WrittenOn(const std::u32string& part, const std::u32string& whole) {
    if (part.empty() || whole.size() <= part.size()) {
        return false;
    }
    if (whole.compare(0, part.size(), part) == 0) {
        return true;
    }
    const size_t sure = part.size() > 2 ? part.size() - 2 : 0;
    return sure >= 3 && Within(part.substr(0, sure), whole.substr(0, sure), sure / 12);
}

std::u32string Text::TakeName() {
    if (lines.size() < 2 || lines[0].upright || lines[1].upright) {
        return {};
    }
    const TextLine& name = lines[0];
    if (name.text.empty() || name.text.size() > 10 || name.boxes.size() != name.text.size()) {
        return {};
    }
    // Quotes, stops, commas and dots belong to what is said. ・ stands inside foreign names.
    if (std::any_of(name.text.begin(), name.text.end(), [](char32_t c) { return In(c, U"。、，．！？!?…‥「」『』（）()―—～〜"); })) {
        return {};
    }
    const auto middle = [](const TextLine& line, size_t which) {
        std::vector<float> all;
        for (const auto& box : line.boxes) {
            all.push_back(box[which]);
        }
        std::nth_element(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(all.size() / 2), all.end());
        return all[all.size() / 2];
    };
    float left = 1, wide = 0, end = 0;
    for (size_t i = 1; i < lines.size(); ++i) {
        if (lines[i].boxes.empty()) {
            return {};
        }
        left = std::min(left, lines[i].boxes.front()[0]);
        end = std::max(end, lines[i].boxes.back()[0] + lines[i].boxes.back()[2]);
        wide = std::max(wide, middle(lines[i], 2));
    }
    const TextLine& first = lines[1];
    const float high = middle(first, 3), name_high = middle(name, 3);
    // On a row of its own, over the text.
    if (wide <= 0 || high <= 0 || name.boxes.front()[1] + name_high * 0.8f > first.boxes.front()[1]) {
        return {};
    }
    const float name_end = name.boxes.back()[0] + name.boxes.back()[2];
    const bool shorter = name_end - name.boxes.front()[0] < (end - left) * 0.6f;
    const bool aside = std::abs(name.boxes.front()[0] - left) > wide * 0.35f;
    const bool other_size = name_high < high * 0.85f || name_high > high * 1.18f;
    if (!shorter || (!aside && !other_size)) {
        return {};
    }
    std::u32string out = name.text;
    lines.erase(lines.begin());
    return out;
}

std::string SourceId(const std::string& utf8) {
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (unsigned char byte : utf8) {
        hash ^= byte;
        hash *= 0x100000001b3ULL;
    }
    char out[24];
    std::snprintf(out, sizeof out, "%llx", static_cast<unsigned long long>(hash));
    return std::string("ocr:") + out;
}

} // namespace Ocr
