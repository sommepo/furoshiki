// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The picture scroll's page, and the font that it carries.

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <catch2/catch_test_macros.hpp>
#include "backlog/picture_scroll.h"
#include "text/font_subset.h"

using namespace PictureScroll;

namespace {
const std::string Png = "\x89PNG picture";
const Colours Dark{"#0b0e14", "#d7dbe4", "#8089a0", "#7fb0ff"};

std::string Page(std::vector<Line> lines, std::size_t most = MostBytes) {
    const std::string html = Html("題", {2026, 12, 29}, Dark, std::move(lines), {}, most);
    return html.substr(html.find("</header>") + 9);
}

bool Has(const std::string& page, std::string_view part) {
    return page.find(part) != std::string::npos;
}

int Times(const std::string& page, std::string_view part) {
    int count = 0;
    for (std::size_t at = page.find(part); at != std::string::npos; at = page.find(part, at + part.size())) {
        ++count;
    }
    return count;
}

std::string Font() {
    std::ifstream in(READER_FONTS_DIR "/ZenOldMincho-Regular.ttf", std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
} // namespace

TEST_CASE("PictureScroll: a line's words, the game's own line breaks gone", "[scroll]") {
    CHECK(Has(Page({{.text = u"その町には\n灯台がある"}}), "<p>その町には灯台がある</p>"));
    CHECK(Has(Page({{.text = u"Good\nbye"}}), "<p>Good bye</p>"));
    // Up to two digits and !? stand upright. A longer run lies on its side, as Latin words do.
    CHECK(Has(Page({{.text = u"12月に100回!?"}}), "<p><span class=\"up\">12</span>月に100回<span class=\"up\">!?</span></p>"));
    CHECK(Has(Page({{.text = u"PS2だ"}}), "<p>PS2だ</p>"));
    // A game's text is text, wherever it stands.
    const std::string page = Page({{.speaker = "<b>", .text = u"</p><script>go()</script>&"}});
    CHECK(Has(page, "&lt;b&gt;"));
    CHECK(Has(page, "&lt;/p&gt;&lt;script&gt;go()&lt;/script&gt;&amp;"));
    CHECK(Html("<i>", {}, {"red;}", "", "", ""}, {}).find("red;") == std::string::npos);
}

TEST_CASE("PictureScroll: readings on the words looked up only, in the form the line has", "[scroll]") {
    const auto read = [](const char16_t* text, std::vector<Word> words) {
        const std::string page = Page({{.text = text, .words = std::move(words)}});
        const std::size_t from = page.find("<p>") + 3;
        return page.substr(from, page.find("</p>") - from);
    };
    CHECK(read(u"もう食べたの？", {{2, 4, "食べる", "たべる"}}) == "もう<ruby>食<rt>た</rt></ruby>べたの？");
    CHECK(read(u"灯\n台だ", {{0, 2, "灯台", "とうだい"}}) == "<ruby>灯台<rt>とうだい</rt></ruby>だ");
    // Written in kana, or with other kanji than the dictionary's: no reading.
    CHECK(read(u"たべた", {{0, 2, "食べる", "たべる"}}) == "たべた");
    CHECK(read(u"喰べた", {{0, 2, "食べる", "たべる"}}) == "喰べた");
    // 来る is read by what follows it.
    CHECK(read(u"来た", {{0, 1, "来る", "くる"}}) == "<ruby>来<rt>き</rt></ruby>た");
    CHECK(read(u"来ない", {{0, 2, "来る", "くる"}}) == "<ruby>来<rt>こ</rt></ruby>ない");
    // Looked up twice, and a shorter word in a longer one: one reading over each character.
    CHECK(read(u"灯台守", {{0, 2, "灯台守", "とうだいもり"}, {0, 1, "灯台", "とうだい"}, {0, 2, "灯台守", "とうだいもり"}}) ==
          "<ruby>灯台守<rt>とうだいもり</rt></ruby>");
    CHECK(read(u"人", {{4, 9, "人", "ひと"}, {-1, 0, "人", "ひと"}}) == "人");
}

TEST_CASE("PictureScroll: speakers, voices, choices and scenes", "[scroll]") {
    const std::string page = Page({{.speaker = "母", .text = u"一つ目", .picture = Png, .voice = "Ogg"},
                                   {.speaker = "母", .text = u"二つ目"},
                                   {.text = u"地の文"},
                                   {.text = u"はい\nいいえ", .choice = true},
                                   {.speaker = "見知らぬ老人たち", .text = u"三つ目", .picture = "no picture"}});
    CHECK(Times(page, "<figure>") == 1);
    CHECK(page.find("<figure>") < page.find("一つ目"));
    CHECK(Has(page, "<div class=\"line turn voiced\" role=\"button\" tabindex=\"0\" data-voice=\"1\"><span class=\"who\">母</span><p>一つ目"));
    CHECK(Has(page, "<script type=\"text/plain\" id=\"v1\">T2dn</script>"));
    // The name stands where the speaker changes.
    CHECK(Has(page, "<div class=\"line\"><p>二つ目"));
    CHECK(Has(page, "<div class=\"line turn\"><p>地の文"));
    CHECK(Has(page, "<div class=\"line turn choice\"><p>はい<br>いいえ</p>"));
    CHECK(Has(page, "<span class=\"who long\">見知らぬ老人たち</span>"));
}

TEST_CASE("PictureScroll: a line that was read again is there once", "[scroll]") {
    const std::string page = Page({{.source = "a", .text = u"最初の行です"}, {.source = "b", .text = u"次の行"},
                                   {.source = "a", .text = u"最初の行です", .words = {{0, 1, "最初", "さいしょ"}}, .voice = "Ogg"},
                                   {.source = "c", .text = u"次の行"}, {.text = u" \n"}});
    CHECK(Times(page, "の行です") == 1);
    CHECK(Has(page, "voiced")); // what the second time had
    CHECK(Has(page, "<ruby>最初<rt>さいしょ</rt></ruby>"));
    CHECK(Times(page, "<p>次の行") == 2); // the game says it is another one
    CHECK(Times(page, "<p>") == 3);
    // Without the game's word for it: again at once, or the same longer words soon after.
    CHECK(Times(Page({{.text = u"……"}, {.text = u"……"}, {.text = u"なに？"}, {.text = u"……"}}), "……") == 2);
    CHECK(Times(Page({{.text = u"長いほうの行です"}, {.text = u"なに？"}, {.text = u"長いほうの行です"}}), "長い") == 1);
}

TEST_CASE("PictureScroll: a very long session leaves the oldest voices out first", "[scroll]") {
    const std::vector<Line> lines{{.text = u"一", .picture = Png, .voice = std::string(300, 'x')}, {.text = u"二", .voice = std::string(300, 'y')}};
    CHECK(Times(Page(lines), "class=\"line turn voiced\"") + Times(Page(lines), "class=\"line voiced\"") == 2);
    const std::string cut = Page(lines, 500);
    CHECK(Times(cut, "data-voice") == 1);
    CHECK(cut.find("data-voice") > cut.find("<p>一"));
    CHECK(Times(cut, "<figure>") == 1);
    CHECK(Times(Page(lines, 0), "<figure>") == 0);
    CHECK(Times(Page(lines, 0), "<p>") == 2);
}

TEST_CASE("PictureScroll: the page may not load anything", "[scroll]") {
    const std::string html = Html("題", {2026, 12, 29}, Dark, {{.text = u"人", .picture = Png, .voice = "Ogg"}});
    CHECK(Has(html, "default-src 'none'"));
    CHECK_FALSE(Has(html, "http:"));
    CHECK_FALSE(Has(html, "https:"));
    CHECK(Has(html, "<time>二〇二六年十二月二十九日</time>"));
    CHECK(InKanji({1999, 10, 1}) == "一九九九年十月一日");
    CHECK(InKanji({2030, 1, 20}) == "二〇三〇年一月二十日");
}

TEST_CASE("PictureScroll: another scene, not another face", "[scroll]") {
    std::string dark(static_cast<std::size_t>(Side) * Side * 3, '\x20'), light(dark.size(), '\x90');
    CHECK_FALSE(OtherScene(dark, {})); // of one colour: between two scenes
    CHECK_FALSE(OtherScene(light, dark));
    for (std::size_t at = 0; at < dark.size(); at += 9) {
        dark[at] = '\x40';
        light[at] = '\x70';
    }
    CHECK(OtherScene(dark, {})); // the first
    CHECK_FALSE(OtherScene(dark, dark));
    CHECK(OtherScene(light, dark));
    std::string person = dark;
    std::fill_n(person.begin(), person.size() * 2 / 5, '\xC0');
    CHECK_FALSE(OtherScene(person, dark));
    CHECK_FALSE(OtherScene("cut short", dark));
    // The same room without its light.
    std::string out = dark;
    std::transform(out.begin(), out.end(), out.begin(), [](char one) { return static_cast<char>(one / 3); });
    std::fill_n(out.begin(), out.size() / 5, '\x30');
    CHECK(OtherScene(out, dark));
    // One lit thing on black.
    std::string black(dark.size(), '\0');
    std::fill_n(black.begin(), black.size() / 10, '\xF0');
    CHECK_FALSE(OtherScene(black, {}));
}

TEST_CASE("PictureScroll: pictures fade into dark and light paper", "[scroll]") {
    const auto page = [](const char* paper) { return Html("t", {2026, 1, 2}, {paper, "#808080", "#808080", "#808080"}, {}); };
    CHECK(page("#17224d").find("--blend: lighten;") != std::string::npos);
    CHECK(page("#f4f1ea").find("--blend: multiply;") != std::string::npos);
    CHECK(page("not a colour").find("--blend: multiply;") != std::string::npos);
    CHECK(page(PaperColours().paper.c_str()).find("--blend: multiply;") != std::string::npos);
    CHECK(page(DarkColours().paper.c_str()).find("--blend: lighten;") != std::string::npos);
}

TEST_CASE("FontSubset: only the characters asked for", "[scroll]") {
    const std::string font = Font();
    if (font.empty()) {
        SKIP("the program's fonts are not here");
    }
    const std::string small = Text::FontSubset(font, {U'灯', U'台', U'、', U'𠮷'});
    REQUIRE_FALSE(small.empty());
    CHECK(small.size() < 200000);
    CHECK(small.size() < Text::FontSubset(font, {U'灯', U'台', U'、', U'海'}).size());
    // The upright 、 has another shape: both are in it.
    CHECK(small.size() > Text::FontSubset(font, {U'灯', U'台'}).size());
    // It is a font again.
    CHECK(Text::FontSubset(small, {U'灯', U'台', U'、', U'𠮷'}) == small);
    CHECK(Text::FontSubset(font.substr(0, font.size() / 2), {U'灯'}).empty());
    CHECK(Text::FontSubset("OTTO", {U'灯'}).empty());
    CHECK(Text::FontSubset({}, {U'灯'}).empty());
    CHECK(Html("題", {}, Dark, {{.text = u"灯台"}}, font).find("data:font/ttf") != std::string::npos);
    CHECK(Html("題", {}, Dark, {{.text = u"灯台"}}, "no font").find("data:font/ttf") == std::string::npos);
}

TEST_CASE("PictureScroll: a page of made-up lines, to look at", "[.page]") {
    // READER_SCROLL_FOLDER: a folder with a.png and b.png, two scenes. page.html is written there.
    const char* folder = std::getenv("READER_SCROLL_FOLDER");
    if (folder == nullptr) {
        SKIP("READER_SCROLL_FOLDER is not set");
    }
    const auto file = [&](const char* name) {
        std::ifstream in(std::string(folder) + "/" + name, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const std::string html = Html("霧の向こうの灯台", {2026, 12, 29}, Dark,
         {{.text = u"その町の灯台には、もう長いこと明かりが点っていない。\n海から来る風だけが、昔と同じ音を立てていた。",
           .words = {{4, 5, "灯台", "とうだい"}, {19, 22, "点る", "ともる"}}, .picture = file("a.png")},
          {.text = u"――誰もいないはずだった。"},
          {.speaker = "ハルカ", .text = u"ねえ、あれ見て。\n窓のところ、いま何か動かなかった？", .voice = file("a.ogg")},
          {.speaker = "トオル", .text = u"気のせいだろ。ここは10年も前に閉鎖されたんだ。", .words = {{16, 17, "閉鎖", "へいさ"}}, .voice = "Ogg"},
          {.speaker = "ハルカ", .text = u"でも……", .voice = "Ogg"},
          {.speaker = "ハルカ", .text = u"さっきの足音も、気のせいだって言うの!?", .words = {{4, 5, "足音", "あしおと"}}, .voice = "Ogg"},
          {.speaker = "ハルカ", .text = u"ここにいたら、だめな気がする。"},
          {.text = u"トオルは答えなかった。答える代わりに、手にしていた懐中電灯をこちらへ向けて、短く二度、光らせた。"},
          {.text = u"中へ入る\nここで待つ", .choice = true},
          {.speaker = "見知らぬ老人", .text = u"よく来たね。待っていたよ、ずっと。さあ、そこにお座り。話は長くなる。お茶でも飲みながら、ゆっくり聞いておくれ。"
                                                u"わしが子供のころ、この海にはまだ、名前のない島がいくつもあってな……",
           .words = {{2, 3, "来る", "くる"}}, .picture = file("b.png"), .voice = "Ogg"},
          {.speaker = "トオル", .text = u"あなたは……？", .voice = "Ogg"},
          {.speaker = "如月学園二年九組の担任", .text = u"誰かいるのか、そこに。", .voice = "Ogg"},
          {.speaker = "見知らぬ老人", .text = u"わしか。わしは灯台守だよ。もっとも、守る灯はとうに消えてしまったがね。", .words = {{7, 9, "灯台守", "とうだいもり"}}, .voice = "Ogg"},
          {.text = u"老人は静かに笑い、棚の上の埃をかぶったランプに手を伸ばした。", .words = {{13, 13, "埃", "ほこり"}}, .voice = "Ogg"}},
         Font());
    std::ofstream(std::string(folder) + "/page.html", std::ios::binary) << html;
    CHECK(html.size() > 1000);
}
