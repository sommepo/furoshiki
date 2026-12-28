// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The OCR rules both apps follow, on the cases of shared/testdata/ocr.json: which of an engine's
// lines are read, and when a text area is.

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include "ocr/ocr_text.h"
#include "ocr/ocr_watch.h"
#include "testdata/test_data.h"

namespace {

using Json = nlohmann::json;

std::u32string Points(const Json& text) {
    return Ocr::Utf32(text.get<std::string>());
}

/// `line` of a case, every character a square.
Ocr::Line LineOf(const Json& line) {
    Ocr::Line out;
    out.upright = line[4];
    int x = line[1], y = line[2];
    const int size = line[3];
    for (const char32_t c : Points(line[0])) {
        out.glyphs.push_back({c, x, y, x + size, y + size, 0.9f});
        (out.upright ? y : x) += size;
    }
    return out;
}

/// The lower third of a dark picture of 320 by 180 with what `look` says drawn in it.
Ocr::Signature Look(const std::string& look) {
    constexpr int Width = 320, Height = 180;
    std::vector<uint32_t> pixels(Width * Height, look == "outlined" || look == "marks 0" ? 0xFF808080u : 0xFF101830u);
    const auto fill = [&](int left, int top, int right, int bottom, auto colour) {
        for (int y = top; y < bottom; ++y) {
            for (int x = left; x < right; ++x) {
                pixels[static_cast<std::size_t>(y * Width + x)] = colour(x, y);
            }
        }
    };
    if (look == "outlined") {
        fill(20, 130, 220, 160, [](int x, int y) { return ((x + y) & 1) != 0 ? 0xFFFFFFFFu : 0xFF000000u; });
    } else {
        for (int i = 0; i < look[6] - '0'; ++i) {
            fill(20 + i * 30, 130, 40 + i * 30, 161, [](int, int) { return 0xFFF0F0F0u; });
        }
    }
    if (look.ends_with("hidden")) {
        fill(240, 120, 320, 180, [](int, int) { return 0xFFFFFFFFu; });
    }
    return Ocr::Signature::Of({Width, Height, pixels.data()}, 0, 0.66f, 1, 1);
}

/// The cells of the last quarter of each row, where Look draws the app's own marks.
std::vector<bool> Hidden() {
    std::vector<bool> out;
    for (int i = 0; i < Ocr::Signature::Columns * Ocr::Signature::Rows; ++i) {
        out.push_back(i % Ocr::Signature::Columns >= Ocr::Signature::Columns * 3 / 4);
    }
    return out;
}

} // namespace

TEST_CASE("an engine's lines are made the lines to read", "[ocr]") {
    for (const Json& given : CasesOf(SharedCases("ocr"), "clean")) {
        INFO(given.dump());
        std::vector<Ocr::Line> lines;
        for (const Json& line : given["lines"]) {
            lines.push_back(LineOf(line));
        }
        const Ocr::Text text = Ocr::Clean(lines, given["size"][0], given["size"][1]);
        Json out = Json::array();
        for (const Ocr::TextLine& line : text.lines) {
            out.push_back(Ocr::Utf8(line.text));
            CHECK(line.boxes.size() == line.text.size());
        }
        CHECK(out == given["out"]);
        if (given.contains("first_box")) {
            for (std::size_t i = 0; i < 4; ++i) {
                CHECK(std::abs(text.Boxes().at(0)[i] - given["first_box"][i].get<float>()) < 1e-5f);
            }
        }
    }
}

TEST_CASE("what stands after a sentence's end", "[ocr]") {
    for (const Json& given : CasesOf(SharedCases("ocr"), "stray")) {
        std::u32string text = Points(given[0]);
        while (Ocr::StrayAfterEnd(text)) {
            text.pop_back();
        }
        CHECK(Ocr::Utf8(text) == given[1].get<std::string>());
    }
    for (const Json& given : CasesOf(SharedCases("ocr"), "after_end")) {
        INFO(given.dump());
        CHECK(Ocr::AfterLastEnd(Points(given[0])) == given[1].get<int>());
    }
}

TEST_CASE("one text read twice, Japanese text and a text's name", "[ocr]") {
    for (const Json& given : CasesOf(SharedCases("ocr"), "same")) {
        INFO(given.dump());
        CHECK(Ocr::SameText(Points(given[0]), Points(given[1])) == given[2].get<bool>());
        CHECK(Ocr::SameText(Points(given[1]), Points(given[0])) == given[2].get<bool>());
    }
    for (const Json& given : CasesOf(SharedCases("ocr"), "japanese")) {
        INFO(given.dump());
        CHECK(Ocr::HasJapanese(Points(given[0])) == given[1].get<bool>());
    }
    for (const Json& given : CasesOf(SharedCases("ocr"), "id")) {
        CHECK(Ocr::SourceId(given[0].get<std::string>()) == given[1].get<std::string>());
    }
}

namespace {
/// A row of square characters, `size` high, its first at `left`, in a picture of 1000 by 300.
Ocr::Line RowAt(const std::u32string& text, int left, int top, int size) {
    Ocr::Line line;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const int x = left + static_cast<int>(i) * size;
        Ocr::Glyph glyph;
        glyph.code = text[i];
        glyph.left = x;
        glyph.top = top;
        glyph.right = x + size;
        glyph.bottom = top + size;
        line.glyphs.push_back(glyph);
    }
    return line;
}
} // namespace

TEST_CASE("a speaker's name over the text is no part of it", "[ocr]") {
    const auto name_of = [](std::vector<Ocr::Line> lines) {
        Ocr::Text text = Ocr::Clean(lines, 1000, 300);
        const std::u32string name = text.TakeName();
        CHECK(text.Joined().size() == text.Boxes().size());
        return name;
    };
    CHECK(name_of({RowAt(U"案内人", 20, 60, 36), RowAt(U"続いて画面の右上にご注目ください。", 46, 150, 44), RowAt(U"こちらにあるのがメニューです。", 46, 230, 44)}) == U"案内人");
    // Set in at the same place in the same size, it may be a row of the text.
    CHECK(name_of({RowAt(U"それから", 46, 60, 44), RowAt(U"続いて画面の右上にご注目ください。", 46, 150, 44)}).empty());
    CHECK(name_of({RowAt(U"はい。", 20, 60, 36), RowAt(U"続いて画面の右上にご注目ください。", 46, 150, 44)}).empty());
    CHECK(name_of({RowAt(U"案内人", 20, 60, 36)}).empty());
}

TEST_CASE("a line written further, and a line that still stands", "[ocr]") {
    CHECK(Ocr::WrittenOn(U"あるいはオー", U"あるいはオーナーの方でしょうか。"));
    CHECK(Ocr::WrittenOn(U"あるいはオ一", U"あるいはオーナーの方でしょうか。")); // the last was half drawn
    CHECK_FALSE(Ocr::WrittenOn(U"はい", U"いいえ、違います。"));
    CHECK_FALSE(Ocr::WrittenOn(U"あるいはオーナー", U"あるいは"));
    CHECK(Ocr::SameStanding(U"続いて画面の右上にご注目ください。", U"続いて画面の右上に注目ください。"));
    CHECK_FALSE(Ocr::SameStanding(U"はい", U"いえ"));
}

TEST_CASE("a pointer over the text leaves the line standing", "[ocr]") {
    std::vector<uint32_t> pixels(640 * 240, 0xFF202020);
    const auto draw = [&](int x0, int y0, int x1, int y1, uint32_t colour) {
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                pixels[static_cast<std::size_t>(y * 640 + x)] = colour;
            }
        }
    };
    Ocr::Picture picture;
    picture.width = 640;
    picture.height = 240;
    picture.pixels = pixels.data();
    std::vector<bool> text(64 * 24, false);
    for (int i = 0; i < 20; ++i) {
        draw(40 + i * 28, 100, 60 + i * 28, 120, 0xFFFFFFFF);
        for (int x = (40 + i * 28) / 10; x <= (59 + i * 28) / 10; ++x) {
            text[static_cast<std::size_t>(10 * 64 + x)] = text[static_cast<std::size_t>(11 * 64 + x)] = true;
        }
    }
    const auto look = [&] { return Ocr::Signature::Of(picture, 0, 0, 1, 1); };
    Ocr::Watch watch;
    watch.MarkRead(look());
    draw(200, 90, 240, 140, 0xFF30C060);
    CHECK(watch.StillThere(look(), text));
    draw(0, 90, 640, 140, 0xFF202020);
    draw(40, 100, 90, 120, 0xFFFFFFFF);
    CHECK_FALSE(watch.StillThere(look(), text));
}

TEST_CASE("a look at a text area sees a change in it only", "[ocr]") {
    const Ocr::Signature one = Look("marks 2");
    CHECK(one.ChangedShare(Look("marks 2")) == 0);
    CHECK(one.ChangedShare(Look("marks 3")) > 0.02f);
    // Two areas as one: another shape than one of them, and a change in either is a change.
    const Ocr::Signature both = Ocr::Signature::Joined({one, Look("marks 1")});
    CHECK(both.rows == Ocr::Signature::Rows * 2);
    CHECK(both.ChangedShare(one) == 1);
    CHECK(both.ChangedShare(Ocr::Signature::Joined({one, Look("marks 2")})) > 0.01f);
}

TEST_CASE("when a text area is read", "[ocr]") {
    const std::map<Ocr::Watch::Verdict, std::string> names{{Ocr::Watch::Verdict::Wait, "wait"},
                                                           {Ocr::Watch::Verdict::Changed, "changed"},
                                                           {Ocr::Watch::Verdict::Read, "read"},
                                                           {Ocr::Watch::Verdict::Early, "early"}};
    for (const Json& given : CasesOf(SharedCases("ocr"), "watch")) {
        Ocr::Watch watch{given["settle"], 0.006f, 0.004f, given.value("longest", 4000), given["early"]};
        std::size_t at = 0;
        for (const Json& look : given["looks"]) {
            INFO(given["what"] << ", look " << at);
            const std::string picture = look[0];
            if (picture == "forget") {
                watch.Forget();
            } else {
                CHECK(names.at(watch.See(Look(picture), look[1], picture.ends_with("hidden") ? Hidden() : std::vector<bool>{})) ==
                      look[2].get<std::string>());
            }
            if (given.contains("changing_since")) {
                CHECK(watch.ChangingSince() == given["changing_since"][at].get<int64_t>());
            }
            ++at;
        }
    }
}

TEST_CASE("a read made ahead is used only for the same look", "[ocr]") {
    const Ocr::Watch watch;
    CHECK(watch.Same(Look("marks 3"), Look("marks 3")));
    CHECK_FALSE(watch.Same(Look("marks 3"), Look("marks 4")));
}

namespace {

/// A message window of a game, and lines written into it a letter at a time.
struct MessageWindow {
    static constexpr int Width = 1100, Height = 200;
    enum class Symbol { None, Turning, Bobbing, Blinking };
    std::vector<uint32_t> pixels = std::vector<uint32_t>(static_cast<std::size_t>(Width) * Height);

    void Put(int x, int y) {
        if (x >= 0 && y >= 0 && x < Width && y < Height) {
            pixels[static_cast<std::size_t>(y * Width + x)] = 0xFFF0F0F0u;
        }
    }
    void Letter(int at, unsigned kind) {
        std::mt19937 random(kind);
        const int left = 30 + at % 32 * 32, top = 20 + at / 32 * 50;
        for (int cell = 0; cell < 49; ++cell) {
            if (random() % 5 < 2) {
                for (int i = 0; i < 16; ++i) {
                    Put(left + cell % 7 * 4 + i % 4, top + cell / 7 * 4 + i / 4);
                }
            }
        }
    }
    void Draw(Symbol symbol, int64_t now, int x, int y) {
        constexpr double Round = 6.283185307179586;
        const double angle = static_cast<double>(now % 1000) / 1000 * Round;
        for (int v = -18; v <= 18; ++v) {
            for (int u = -18; u <= 18; ++u) {
                const double along = u * std::cos(angle) + v * std::sin(angle), across = v * std::cos(angle) - u * std::sin(angle);
                if ((symbol == Symbol::Turning && std::abs(along) < 17 && std::abs(across) < 5) ||
                    (symbol == Symbol::Bobbing && v >= -10 && v <= 10 && std::abs(u) <= 10 - v) ||
                    (symbol == Symbol::Blinking && now / 300 % 2 == 0 && std::abs(u) < 12 && std::abs(v) < 12)) {
                    Put(x + u, y + v + (symbol == Symbol::Bobbing ? static_cast<int>(8 * std::sin(angle)) : 0));
                }
            }
        }
    }
};

} // namespace

TEST_CASE("a symbol that moves beside the text does not keep it from being read", "[ocr]") {
    using Symbol = MessageWindow::Symbol;
    using Verdict = Ocr::Watch::Verdict;
    for (const Symbol symbol : {Symbol::None, Symbol::Turning, Symbol::Bobbing, Symbol::Blinking}) {
        for (const bool after_text : {false, true}) { // in the corner, or after the last letter
            for (const int step : {250, 100}) {
                INFO("symbol " << static_cast<int>(symbol) << (after_text ? " after the text" : " in the corner") << ", a look each " << step << " ms");
                std::mt19937 random(static_cast<unsigned>(step));
                MessageWindow window;
                Ocr::Watch watch;
                int64_t began = 0, now = 0;
                int late = 0;
                for (unsigned line = 0; line < 12; ++line) {
                    const int letters = line % 4 == 3 ? 4 : 12 + static_cast<int>(random() % 40);
                    const int64_t written = began + letters * 40, gone = written + 3500 + static_cast<int64_t>(random() % 2000);
                    int reads = 0, half = 0;
                    for (; now < gone; now += step) {
                        std::fill(window.pixels.begin(), window.pixels.end(), 0xFF101830u);
                        const int shown = static_cast<int>(std::min<int64_t>(letters, (now - began) / 40));
                        for (int i = 0; i < shown; ++i) {
                            window.Letter(i, line * 100 + static_cast<unsigned>(i));
                        }
                        if (now >= written) {
                            window.Draw(symbol, now, after_text ? 50 + letters % 32 * 32 : MessageWindow::Width - 40,
                                        after_text ? 35 + letters / 32 * 50 : MessageWindow::Height - 30);
                        }
                        const Verdict verdict = watch.See(
                            Ocr::Signature::Of({MessageWindow::Width, MessageWindow::Height, window.pixels.data()}, 0, 0, 1, 1), now);
                        if (verdict == Verdict::Read) {
                            (shown < letters ? half : reads) += 1;
                            late += now - written > 2000 ? 1 : 0;
                        }
                    }
                    CHECK(reads == 1);
                    CHECK(half == 0);
                    began = gone;
                }
                CHECK(late == 0);
            }
        }
    }
}

TEST_CASE("a film behind the text is read after the longest wait", "[ocr]") {
    std::mt19937 random(5);
    MessageWindow window;
    Ocr::Watch watch;
    std::vector<int64_t> reads;
    for (int64_t now = 0; now < 9000; now += 250) {
        for (int y = 0; y < MessageWindow::Height; y += 20) {
            for (int x = 0; x < MessageWindow::Width; x += 20) {
                const uint32_t grey = random() % 256;
                for (int i = 0; i < 400; ++i) {
                    window.pixels[static_cast<std::size_t>((y + i / 20) * MessageWindow::Width + x + i % 20)] = 0xFF000000u | grey * 0x010101u;
                }
            }
        }
        if (watch.See(Ocr::Signature::Of({MessageWindow::Width, MessageWindow::Height, window.pixels.data()}, 0, 0, 1, 1), now) ==
            Ocr::Watch::Verdict::Read) {
            reads.push_back(now);
        }
    }
    CHECK(reads == std::vector<int64_t>{4000, 8250});
}
