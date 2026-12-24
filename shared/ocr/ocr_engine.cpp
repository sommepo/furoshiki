// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_engine.h"

#include <algorithm>

#include "../text/unicode.h"

namespace Ocr {

std::u32string Line::Text() const {
    std::u32string out;
    for (const Glyph& glyph : glyphs) {
        out.push_back(glyph.code);
    }
    return out;
}

std::string Utf8(const std::u32string& text) {
    std::string out;
    for (const char32_t c : text) {
        ::Text::Append(out, c);
    }
    return out;
}

std::u32string Utf32(const std::string& text) {
    std::u32string out;
    for (std::size_t at = 0; at < text.size();) {
        if (const char32_t c = ::Text::Next(text, at); c != 0xFFFD) {
            out.push_back(c);
        }
    }
    return out;
}

void ShareBox(const std::u32string& text, double left, double top, double right, double bottom, bool upright,
              float confidence, std::vector<Glyph>& out) {
    std::u32string kept;
    for (char32_t c : text) {
        if (c != U' ' && c != U'\u3000' && c != U'\t' && c != U'\n' && c != U'\r') {
            kept.push_back(c);
        }
    }
    if (kept.empty()) {
        return;
    }
    const double share = static_cast<double>(kept.size());
    for (size_t i = 0; i < kept.size(); ++i) {
        double l = left, t = top, r = right, b = bottom;
        if (upright) {
            t = top + (bottom - top) * static_cast<double>(i) / share;
            b = top + (bottom - top) * static_cast<double>(i + 1) / share;
        } else {
            l = left + (right - left) * static_cast<double>(i) / share;
            r = left + (right - left) * static_cast<double>(i + 1) / share;
        }
        Glyph glyph;
        glyph.code = kept[i];
        glyph.left = static_cast<int>(l);
        glyph.top = static_cast<int>(t);
        glyph.right = std::max(glyph.left + 1, static_cast<int>(r));
        glyph.bottom = std::max(glyph.top + 1, static_cast<int>(b));
        glyph.confidence = confidence;
        out.push_back(glyph);
    }
}

} // namespace Ocr
