// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <string>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "text/letter_cut.h"
#include "text/open_line.h"
#include "text/told_readings.h"

using namespace OpenLine;

namespace {

constexpr float Em = 40;

/// A line set as games set it: `rows` of letters 40 wide and high, 52 from row to row.
Line Rows(const std::vector<std::u32string>& rows, Box box = {100, 500, 1000, 160}, float left = 140, float top = 515) {
    Line line;
    line.inside = box;
    line.limits = {0, 0, 1280, 720};
    int row = 0;
    for (const std::u32string& text : rows) {
        float x = left;
        for (const char32_t code : text) {
            line.letters.push_back({code, row, {x, top + static_cast<float>(row) * 52, Em, Em}});
            x += Em;
        }
        ++row;
    }
    return line;
}
/// The word of letters `first` to `last`, with a reading over all of it and a meaning.
Word New(int first, int last, float reading, float meaning) {
    return {first, last, {{first, last, reading}}, meaning};
}
bool Apart(const Box& a, const Box& b) {
    return a.Right() <= b.x + 0.5F || b.Right() <= a.x + 0.5F || a.Bottom() <= b.y + 0.5F || b.Bottom() <= a.y + 0.5F;
}
/// What must hold for every line: nothing on top of anything else, all of it in the room, the
/// letters of each row in their order, and each reading and meaning beside its own word.
void Check(const Line& line, const Opened& opened) {
    REQUIRE(opened.letters.size() == line.letters.size());
    std::vector<Box> all;
    for (const Box& letter : opened.letters) {
        // A cell is as high as the letter here: a letter's own shape leaves this much free.
        all.push_back({letter.x, letter.y + 1, letter.width, letter.height - 2});
    }
    for (const Set& set : opened.readings) {
        all.push_back(set.at);
    }
    for (const Set& set : opened.meanings) {
        all.push_back(set.at);
    }
    for (std::size_t a = 0; a < all.size(); ++a) {
        INFO("place " << a << " of " << all.size() << ": " << all[a].x << " " << all[a].y << " " << all[a].width << " " << all[a].height);
        CHECK(all[a].y >= opened.inside.y - 1);
        CHECK(all[a].Bottom() <= opened.inside.Bottom() + 1);
        CHECK(all[a].x >= opened.inside.x - 1);
        CHECK(all[a].Right() <= opened.inside.Right() + 1);
        for (std::size_t b = a + 1; b < all.size(); ++b) {
            INFO("against " << b << ": " << all[b].x << " " << all[b].y << " " << all[b].width << " " << all[b].height);
            CHECK(Apart(all[a], all[b]));
        }
    }
    for (std::size_t i = 1; i < opened.letters.size(); ++i) {
        CHECK(opened.rows[i] >= opened.rows[i - 1]);
        if (opened.rows[i] == opened.rows[i - 1]) {
            CHECK(opened.letters[i].x >= opened.letters[i - 1].Right() - 0.5F);
        }
    }
    for (const Set& set : opened.meanings) {
        const Word& word = line.words[static_cast<std::size_t>(set.word)];
        const Box& first = opened.letters[static_cast<std::size_t>(word.first)];
        const Box& last = opened.letters[static_cast<std::size_t>(word.last)];
        CHECK(first.y == Catch::Approx(last.y));
        CHECK(set.at.y > first.CentreY());
        CHECK(set.at.x < last.Right());
        CHECK(set.at.Right() > first.x);
    }
}

} // namespace

TEST_CASE("OpenLine: one row with room", "[openline]") {
    Line line = Rows({U"その事件をきっかけに"});
    line.words = {{0, 1, {}, 0}, New(2, 3, 3, 8), {4, 4, {}, 0}, {5, 9, {}, 0}};
    const Opened opened = Open(line);
    Check(line, opened);
    REQUIRE(opened.readings.size() == 1);
    REQUIRE(opened.meanings.size() == 1);
    CHECK(opened.scale == 1);
    CHECK_FALSE(opened.in_part);
    CHECK(opened.inside == line.inside);
    // The row begins where it did, and the letters after the word made way.
    CHECK(opened.letters[0].x == line.letters[0].at.x);
    CHECK(opened.letters[4].x > line.letters[4].at.x);
    // Both stand in the middle of their word.
    const float middle = (opened.letters[2].x + opened.letters[3].Right()) / 2;
    CHECK(opened.readings[0].at.CentreX() == Catch::Approx(middle).margin(0.5));
    CHECK(opened.meanings[0].at.CentreX() == Catch::Approx(middle).margin(0.5));
}

TEST_CASE("OpenLine: a short meaning moves nothing sideways", "[openline]") {
    Line line = Rows({U"この校舎の中"});
    line.words = {New(2, 3, 4, 4), New(5, 5, 2, 3)};
    const Opened opened = Open(line);
    Check(line, opened);
    for (std::size_t i = 0; i < line.letters.size(); ++i) {
        CHECK(opened.letters[i].x == Catch::Approx(line.letters[i].at.x));
    }
}

TEST_CASE("OpenLine: a line without a new word stays as it is", "[openline]") {
    Line line = Rows({U"そうだね"});
    line.words = {{0, 1, {}, 0}, {2, 3, {}, 0}};
    const Opened opened = Open(line);
    CHECK(opened.Empty());
    CHECK_FALSE(opened.in_part);
    for (std::size_t i = 0; i < line.letters.size(); ++i) {
        CHECK(opened.letters[i] == line.letters[i].at);
    }
}

TEST_CASE("OpenLine: a word that begins a row keeps the row's edge", "[openline]") {
    Line line = Rows({U"廃校が決まった"});
    line.words = {New(0, 1, 4, 11), {2, 2, {}, 0}, New(3, 6, 1, 6)};
    line.words[2].readings = {{3, 3, 1}};
    const Opened opened = Open(line);
    Check(line, opened);
    CHECK(opened.letters[0].x == line.letters[0].at.x);
    CHECK(opened.meanings[0].at.x == Catch::Approx(line.letters[0].at.x));
}

TEST_CASE("OpenLine: a word split over two rows is whole when open", "[openline]") {
    Line line = Rows({U"昨日その事", U"件があった"});
    line.words = {{0, 1, {}, 0}, {2, 3, {}, 0}, New(4, 5, 3, 5), {6, 6, {}, 0}, {7, 9, {}, 0}};
    const Opened opened = Open(line);
    Check(line, opened);
    REQUIRE(opened.meanings.size() == 1);
    CHECK(opened.rows[4] == 1);
    CHECK(opened.rows[5] == 1);
    CHECK(opened.letters[4].x == line.letters[5].at.x);
    CHECK(opened.letters[5].x == Catch::Approx(opened.letters[4].Right()));
    // A known word that is split stays where the game has it.
    line.words[2] = {4, 5, {}, 0};
    line.words[4] = New(7, 9, 3, 5);
    CHECK(Open(line).rows[4] == 0);
}

TEST_CASE("OpenLine: a line that needs more rows than before", "[openline]") {
    // 22 letters fill the row; four long meanings push the last ones into a second.
    Line line = Rows({U"校舎事件廃校決定教室廊下階段窓側机椅黒板"});
    line.inside = {100, 500, 940, 170};
    for (int i = 0; i < 20; i += 2) {
        line.words.push_back(i < 8 ? New(i, i + 1, 4, 10) : Word{i, i + 1, {}, 0});
    }
    const Opened opened = Open(line);
    Check(line, opened);
    CHECK(opened.meanings.size() == 4);
    CHECK(opened.rows.back() == 1);
    // No word is divided.
    for (const Word& word : line.words) {
        CHECK(opened.rows[static_cast<std::size_t>(word.first)] == opened.rows[static_cast<std::size_t>(word.last)]);
    }
}

TEST_CASE("OpenLine: no row begins with a comma or a small letter", "[openline]") {
    Line line = Rows({U"事件事件事件事件事件事件、ゃ事件事件"});
    line.inside = {100, 480, 740, 200};
    for (int i = 0; i < 12; i += 2) {
        line.words.push_back(New(i, i + 1, 3, 7));
    }
    const Opened opened = Open(line);
    Check(line, opened);
    for (std::size_t i = 1; i < opened.rows.size(); ++i) {
        if (opened.rows[i] != opened.rows[i - 1]) {
            CHECK(line.letters[i].code != U'、');
            CHECK(line.letters[i].code != U'ゃ');
        }
    }
}

TEST_CASE("OpenLine: a box at the edge of the picture grows away from it", "[openline]") {
    Line line = Rows({U"校舎の中", U"事件の夜", U"廃校の朝"}, {100, 560, 1000, 158}, 140, 565);
    line.words = {New(0, 1, 4, 6), New(4, 5, 3, 5), New(8, 9, 4, 6)};
    const Opened low = Open(line);
    Check(line, low);
    CHECK_FALSE(low.in_part);
    CHECK(low.inside.y < line.inside.y);
    CHECK(low.inside.Bottom() == Catch::Approx(line.inside.Bottom()));
    CHECK(low.scale >= 0.8F);
    // The same box at the top of the picture grows downwards.
    for (Letter& letter : line.letters) {
        letter.at.y -= 558;
    }
    line.inside.y -= 558;
    const Opened high = Open(line);
    Check(line, high);
    CHECK(high.inside.y == Catch::Approx(line.inside.y));
    CHECK(high.inside.Bottom() > line.inside.Bottom());
}

TEST_CASE("OpenLine: a full page opens the sentence the player is at", "[openline]") {
    std::vector<std::u32string> rows(13, U"夜の校舎の中を歩いていた。");
    Line line = Rows(rows, {40, 10, 1200, 700}, 60, 20);
    for (int r = 0; r < 13; ++r) {
        line.words.push_back(New(r * 13 + 2, r * 13 + 3, 4, 5));
    }
    line.at = 5 * 13 + 4;
    const Opened opened = Open(line);
    Check(line, opened);
    CHECK(opened.in_part);
    REQUIRE(opened.meanings.size() == 1);
    CHECK(opened.meanings[0].word == 5);
    // Without a place of the player's it is the last sentence.
    line.at = -1;
    CHECK(Open(line).meanings.at(0).word == 12);
}

TEST_CASE("OpenLine: a page without any room stays closed", "[openline]") {
    Line line = Rows(std::vector<std::u32string>(4, U"夜の校舎"), {130, 510, 400, 200}, 140, 512);
    line.limits = line.inside;
    line.inside.height = 196;
    line.words = {New(2, 3, 4, 5)};
    line.least_type = 60;
    const Opened opened = Open(line);
    CHECK(opened.Empty());
    CHECK(opened.in_part);
    CHECK(opened.letters[2] == line.letters[2].at);
}

TEST_CASE("OpenLine: centred text stays centred", "[openline]") {
    Line line = Rows({U"夜の校舎", U"静かな廊下だった"}, {100, 300, 1080, 200});
    float x = 640 - 80;
    for (std::size_t i = 0; i < 4; ++i, x += Em) {
        line.letters[i].at.x = x;
    }
    x = 640 - 160;
    for (std::size_t i = 4; i < 12; ++i, x += Em) {
        line.letters[i].at.x = x;
    }
    for (Letter& letter : line.letters) {
        letter.at.y -= 180;
    }
    line.words = {New(2, 3, 4, 11), New(7, 8, 3, 9)};
    const Opened opened = Open(line);
    Check(line, opened);
    CHECK((opened.letters[4].x + opened.letters[11].Right()) / 2 == Catch::Approx(640).margin(6));
}

TEST_CASE("OpenLine: an answer of a choice never runs into the next one", "[openline]") {
    Line line = Rows({U"校舎事件廃校決定", U"教室廊下"}, {130, 300, 400, 300}, 140, 310);
    line.separate = true;
    line.words = {New(0, 1, 4, 10), New(2, 3, 3, 10), New(4, 5, 4, 10), {6, 7, {}, 0}, {8, 9, {}, 0}, {10, 11, {}, 0}};
    const Opened opened = Open(line);
    Check(line, opened);
    REQUIRE(opened.rows.back() == 2);
    CHECK(opened.rows[7] == 1);
    CHECK(opened.rows[8] == 2);
    CHECK(opened.letters[8].x == line.letters[8].at.x);
}

TEST_CASE("OpenLine: letters far apart come closer before the row is divided", "[openline]") {
    Line line = Rows({U"今でも歩いてる"}, {100, 500, 760, 160});
    for (std::size_t i = 0; i < line.letters.size(); ++i) {
        line.letters[i].at.x = 140 + static_cast<float>(i) * 90;
    }
    line.words = {New(0, 0, 2, 12), {1, 2, {}, 0}, New(3, 4, 2, 14)};
    const Opened opened = Open(line);
    Check(line, opened);
    CHECK(opened.rows.back() == 0);
}

TEST_CASE("OpenLine: columns get their readings only", "[openline]") {
    Line line;
    line.vertical = true;
    line.inside = {200, 50, 900, 600};
    line.limits = {0, 0, 1280, 720};
    // Three columns, 48 from one to the next: too near for a reading between them.
    for (int column = 0; column < 3; ++column) {
        for (int i = 0; i < 6; ++i) {
            line.letters.push_back({U'校', column, {1000 - static_cast<float>(column) * 48, 80 + static_cast<float>(i) * Em, Em, Em}});
        }
    }
    line.words = {New(0, 1, 4, 5), New(8, 9, 3, 5), New(10, 11, 7, 5)};
    const Opened opened = Open(line);
    CHECK(opened.meanings.empty());
    REQUIRE(opened.readings.size() == 3);
    for (const Set& set : opened.readings) {
        const Word& word = line.words[static_cast<std::size_t>(set.word)];
        const Box& letter = opened.letters[static_cast<std::size_t>(word.first)];
        CHECK(set.at.x >= letter.Right() - 0.5F);
        for (const Box& other : opened.letters) {
            CHECK(Apart(set.at, other));
        }
    }
    CHECK(Apart(opened.readings[1].at, opened.readings[2].at));
    for (std::size_t i = 0; i < line.letters.size(); ++i) {
        CHECK(opened.letters[i].y == line.letters[i].at.y);
        CHECK(opened.letters[i].x >= line.inside.x);
    }
}

TEST_CASE("OpenLine: the sentence at a letter", "[openline]") {
    const Line line = Rows({U"「行こう。」彼は言った！？でも"});
    CHECK(SentenceAt(line.letters, 1).last == 5);
    CHECK(SentenceAt(line.letters, 7).first == 6);
    CHECK(SentenceAt(line.letters, 7).last == 12);
    CHECK(SentenceAt(line.letters, -1).first == 13);
}

TEST_CASE("OpenLine: which words get help", "[openline]") {
    Facts word;
    word.found = true;
    word.kanji = true;
    word.rank = 5000;
    CHECK(NeedsHelp(word, 1000, true));
    CHECK_FALSE(NeedsHelp(word, 6000, true));
    word.rank.reset();
    CHECK(NeedsHelp(word, 1000, true)); // no list ranks it
    word.kanji = false;
    CHECK_FALSE(NeedsHelp(word, 1000, true));
    CHECK_FALSE(NeedsHelp(word, 1000, false));
    word.rank = 5000;
    CHECK(NeedsHelp(word, 1000, true));
    word.one_kana = true; // な, not 名
    CHECK_FALSE(NeedsHelp(word, 1000, true));
    word.one_kana = false;
    word.rank.reset();
    // With Anki its word counts, whatever the rank.
    word.anki = true;
    word.is_new = true;
    CHECK(NeedsHelp(word, 1000, true));
    word.is_new = false;
    word.kanji = true;
    word.rank = 90000;
    CHECK_FALSE(NeedsHelp(word, 1000, true));
    word.is_new = true;
    word.function = true;
    CHECK_FALSE(NeedsHelp(word, 1000, true));
    word.function = false;
    word.ignored = true;
    CHECK_FALSE(NeedsHelp(word, 1000, true));
}

TEST_CASE("OpenLine: two or three words of a meaning", "[openline]") {
    CHECK(ShortMeaning("event; affair; incident; case") == "event, affair");
    CHECK(ShortMeaning("school building; schoolhouse") == "school building");
    CHECK(ShortMeaning("to be surprised (by)") == "be surprised");
    CHECK(ShortMeaning("(sound of) footsteps") == "footsteps");
    CHECK(ShortMeaning("abolition of a school; closing a school") == "closing a school");
    CHECK(ShortMeaning("to make up one's mind about the matter at hand") == "make up…");
    CHECK(ShortMeaning("total darkness; pitch dark") == "total darkness");
    CHECK(ShortMeaning("学校の建物。校舎。") == "学校の建物");
    CHECK(ShortMeaning("世間の人々が関心を寄せる出来事、また、もめごと") == "世間の人々が関心を寄…");
    CHECK(ShortMeaning("").empty());
    CHECK(ShortMeaning("⟶うわ").empty()); // to another entry
    CHECK(ShortMeaning("(abbreviation)").empty());
}

TEST_CASE("ToldReadings: what a game printed once", "[openline]") {
    ToldReadings::Book book;
    book.Add("御影が笑った", {{0, 1, "み"}, {1, 1, "かげ"}});
    CHECK(book.Of("御影", {}) == "みかげ");
    CHECK_FALSE(book.Of("影", {"ひかり"}).has_value());
    CHECK_FALSE(book.Of("笑", {}).has_value());
    // A reading for effect: another than the dictionaries', printed once.
    book.Add("本気でやるぞ", {{0, 2, "マジ"}});
    CHECK_FALSE(book.Of("本気", {"ほんき"}).has_value());
    book.Add("本気だ", {{0, 2, "マジ"}});
    CHECK(book.Of("本気", {"ほんき"}) == "マジ");
    // Two readings for one spelling say nothing about the next time.
    book.Add("光が来た", {{0, 1, "ひかる"}});
    CHECK(book.Of("光", {}) == "ひかる");
    book.Add("光が差す", {{0, 1, "ひかり"}});
    CHECK_FALSE(book.Of("光", {}).has_value());
    // Not a reading.
    book.Add("組織の名", {{0, 2, "The Order"}});
    CHECK_FALSE(book.Of("組織", {}).has_value());
}

namespace {
/// A see-through box over a striped picture, with letters made of bars.
struct Drawn {
    int width = 400;
    int height = 120;
    std::vector<std::uint32_t> with;
    std::vector<std::uint32_t> without;
    std::vector<LetterCut::Area> cells;
};
Drawn Picture(int stripes, std::uint32_t ink, int aside = 0) {
    Drawn drawn;
    drawn.with.resize(static_cast<std::size_t>(drawn.width * drawn.height));
    for (int y = 0; y < drawn.height; ++y) {
        for (int x = 0; x < drawn.width; ++x) {
            const auto light = static_cast<std::uint32_t>(20 + (x / 16 + y / 16) % 2 * stripes);
            const bool frame = x < 6 || y < 6 || x >= drawn.width - 6 || y >= drawn.height - 6;
            drawn.with[static_cast<std::size_t>(y * drawn.width + x)] =
                frame ? 0xFF6090FF : 0xFF000000 | (light / 2 << 16) | (light << 8) | std::min(255U, light + 60);
        }
    }
    drawn.without = drawn.with;
    for (int i = 0; i < 6; ++i) {
        const LetterCut::Area cell{60 + i * 40, 40, 36, 36};
        drawn.cells.push_back(cell);
        for (int y = cell.y + 4; y < cell.y + 32; ++y) {
            for (int x = cell.x + 4; x < cell.x + 32; ++x) {
                if ((x - cell.x) % 12 < 4 || (y - cell.y) % 14 < 4) {
                    drawn.with[static_cast<std::size_t>(y * drawn.width + x + aside)] = ink;
                }
            }
        }
    }
    return drawn;
}
int Off(std::uint32_t a, std::uint32_t b) {
    int most = 0;
    for (const int shift : {0, 8, 16}) {
        most = std::max(most, std::abs(static_cast<int>((a >> shift) & 0xFF) - static_cast<int>((b >> shift) & 0xFF)));
    }
    return most;
}
} // namespace

TEST_CASE("LetterCut: letters come off a see-through box and fit back on it", "[openline]") {
    const Drawn drawn = Picture(40, 0xFFF8F8F8);
    const LetterCut::Cut cut = LetterCut::Take(drawn.with.data(), drawn.width, drawn.height, drawn.width, drawn.cells, {},
                                               {0, 0, drawn.width, drawn.height});
    REQUIRE(cut.clean);
    CHECK(Off(cut.ink, 0xFFF8F8F8) < 8);
    long wrong = 0;
    for (std::size_t i = 0; i < drawn.with.size(); ++i) {
        const std::uint32_t alpha = cut.letters[i] >> 24;
        std::uint32_t back = 0xFF000000;
        for (const int shift : {0, 8, 16}) {
            back |= std::min(255U, ((cut.letters[i] >> shift) & 0xFF) + (((cut.ground[i] >> shift) & 0xFF) * (255 - alpha) + 127) / 255) << shift;
        }
        const bool letter = drawn.with[i] != drawn.without[i];
        wrong += Off(back, drawn.with[i]) > (letter ? 6 : 32) ? 1 : 0;
        // The box without them is near to what it was.
        CHECK(Off(cut.ground[i], drawn.without[i]) < 70);
    }
    CHECK(wrong == 0);
    // Inside its frame.
    CHECK(std::abs(cut.inside.y - 6) <= 3);
    CHECK(std::abs(cut.inside.y + cut.inside.height - (drawn.height - 6)) <= 3);
    CHECK(cut.framed.y <= 1);
    CHECK(cut.framed.y + cut.framed.height >= drawn.height - 1);
}

TEST_CASE("LetterCut: a letter beside its cell is not cut through", "[openline]") {
    // Each letter stands 7 pixels to the right of where the cells say, over the next one's edge.
    const Drawn drawn = Picture(40, 0xFFF8F8F8, 7);
    const LetterCut::Cut cut = LetterCut::Take(drawn.with.data(), drawn.width, drawn.height, drawn.width, drawn.cells, {},
                                               {0, 0, drawn.width, drawn.height});
    REQUIRE(cut.clean);
    REQUIRE(cut.places.size() == drawn.cells.size());
    CHECK(std::abs(cut.aside_x - 7) <= 1);
    CHECK(std::abs(cut.aside_y) <= 1);
    for (std::size_t i = 0; i + 1 < cut.places.size(); ++i) {
        const LetterCut::Area& place = cut.places[i];
        INFO("letter " << i << " from " << place.x << ", " << place.width << " wide");
        CHECK(place.x + place.width >= drawn.cells[i].x + 32 + 7);
        CHECK(place.x + place.width <= cut.places[i + 1].x);
        CHECK(cut.places[i + 1].x <= drawn.cells[i + 1].x + 4 + 7);
    }
}

TEST_CASE("LetterCut: how far the game has typed", "[openline]") {
    Drawn drawn = Picture(40, 0xFFF8F8F8);
    for (int y = 0; y < drawn.height; ++y) {
        for (int x = drawn.cells[4].x - 2; x < drawn.width; ++x) {
            const auto at = static_cast<std::size_t>(y * drawn.width + x);
            drawn.with[at] = drawn.without[at];
        }
    }
    const LetterCut::Cut cut = LetterCut::Take(drawn.with.data(), drawn.width, drawn.height, drawn.width, drawn.cells, {},
                                               {0, 0, drawn.width, drawn.height});
    REQUIRE(cut.clean);
    CHECK(cut.written == 4);
}

TEST_CASE("LetterCut: a light thing beside the text stays in the scene", "[openline]") {
    Drawn drawn = Picture(40, 0xFFF8F8F8);
    const auto light = [&](int x, int y) { return x >= 300 && x < 350 && y >= 20 && y < 100; };
    for (int y = 0; y < drawn.height; ++y) {
        for (int x = 0; x < drawn.width; ++x) {
            if (light(x, y)) {
                drawn.with[static_cast<std::size_t>(y * drawn.width + x)] = 0xFF90A0C0;
            }
        }
    }
    const LetterCut::Cut cut = LetterCut::Take(drawn.with.data(), drawn.width, drawn.height, drawn.width, drawn.cells, {},
                                               {0, 0, drawn.width, drawn.height});
    REQUIRE(cut.clean);
    long moved = 0;
    for (int y = 0; y < drawn.height; ++y) {
        for (int x = 0; x < drawn.width; ++x) {
            moved += light(x, y) && cut.letters[static_cast<std::size_t>(y * drawn.width + x)] >> 24 > 40 ? 1 : 0;
        }
    }
    CHECK(moved == 0);
}

TEST_CASE("LetterCut: letters that do not stand out are left alone", "[openline]") {
    CHECK_FALSE([] {
        const Drawn drawn = Picture(40, 0xFF203060);
        return LetterCut::Take(drawn.with.data(), drawn.width, drawn.height, drawn.width, drawn.cells, {}, {0, 0, 400, 120}).clean;
    }());
    // White letters over a picture that is itself half white.
    CHECK_FALSE([] {
        const Drawn drawn = Picture(230, 0xFFF8F8F8);
        return LetterCut::Take(drawn.with.data(), drawn.width, drawn.height, drawn.width, drawn.cells, {}, {0, 0, 400, 120}).clean;
    }());
}
