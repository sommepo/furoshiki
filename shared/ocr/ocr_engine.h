// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What every OCR engine of the program answers: the lines of text in a picture, each character with
// its place. meikiocr (meiki_ocr.h), VOCR6 (vocr_ocr.h), Chrome's Screen AI (screen_ai.h), Windows' OneOCR (one_ocr.h)
// and Google Lens (google_lens.h) are engines. Plain C++, no Qt. One read at a time per engine.

#include <cstdint>
#include <string>
#include <vector>

namespace Ocr {

/// A picture as rows of 0xAARRGGBB pixels (a QImage of Format_RGB32 or ARGB32 on a little-endian
/// machine, Android's Bitmap.getPixels).
struct Picture {
    int width{};
    int height{};
    const uint32_t* pixels{};
    int stride{}; ///< pixels from one row to the next; 0: width
    /// The whole frame this picture was cut from, for an engine that reads at the frame's scale
    /// (vocr_ocr.h); 0: the picture is the whole frame.
    int frame_width{};
    int frame_height{};
    [[nodiscard]] uint32_t At(int x, int y) const {
        return pixels[static_cast<size_t>(y) * static_cast<size_t>(stride > 0 ? stride : width) + static_cast<size_t>(x)];
    }
};

/// A character and where it is in the picture, in its pixels.
struct Glyph {
    char32_t code{};
    int left{}, top{}, right{}, bottom{};
    float confidence{};
};

struct Line {
    std::vector<Glyph> glyphs;
    bool upright{};
    [[nodiscard]] std::u32string Text() const;
};

/// UTF-8 of `text`.
[[nodiscard]] std::string Utf8(const std::u32string& text);
/// The code points of UTF-8 `text` (a broken sequence is passed over).
[[nodiscard]] std::u32string Utf32(const std::string& text);

/// The glyphs of `text` given equal shares of the box (left, top, right, bottom) along it: across
/// for a lying line, down for an upright one. For engines that place words, not characters. Blank
/// characters are left out.
void ShareBox(const std::u32string& text, double left, double top, double right, double bottom, bool upright,
              float confidence, std::vector<Glyph>& out);

class Engine {
public:
    virtual ~Engine() = default;
    /// The lines of text in `picture`, from the top. Empty with `error` set when the engine failed.
    virtual std::vector<Line> Read(const Picture& picture, std::string* error = nullptr) = 0;
};

} // namespace Ocr
