// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "anki/card_template.h"
#include "testdata/test_data.h"

namespace {

const Anki::NoteFields Note{{"Word", "降る"}, {"Reading", "降[ふ]る"}, {"Line", "明日は雨が<b>降る</b>らしい。"}, {"Empty", " <br><div></div>"},
                            {"Audio", "[sound:line.ogg]"}, {"Picture", "<img src=\"line.webp\">"}};

std::string Front(const std::string& front) {
    return Anki::FillCard({"Card 1", front, ""}, Note, false);
}

} // namespace

TEST_CASE("Card templates: fields and sections", "[anki][template]") {
    REQUIRE(Front("<p>{{Word}}</p>") == "<p>降る</p>");
    REQUIRE(Front("{{ Word }}") == "降る");
    REQUIRE(Front("{{#Word}}a{{/Word}}{{^Word}}b{{/Word}}") == "a");
    REQUIRE(Front("{{#Empty}}a{{/Empty}}{{^Empty}}b{{/Empty}}") == "b");
    REQUIRE(Front("{{#Nothing}}a{{/Nothing}}{{^Nothing}}b{{/Nothing}}") == "b");
    REQUIRE(Front("{{#Word}}1{{#Empty}}2{{/Empty}}3{{/Word}}") == "13");
    REQUIRE(Front("{{#Empty}}1{{#Word}}2{{/Word}}3{{/Empty}}4") == "4");
    // A picture or a sound is something: only breaks and empty blocks are nothing.
    REQUIRE(Front("{{#Picture}}a{{/Picture}}{{#Audio}}b{{/Audio}}") == "ab");
    // What is wrong in a template is seen.
    REQUIRE(Front("{{Wrod}}<") == "{{Wrod}}<");
    REQUIRE(Front("{{Word") == "{{Word");
    REQUIRE(Front("{{Card}}{{Tags}}") == "Card 1");
    REQUIRE(Front("<!-- {{Word}} {{#Word}} -->{{Word}}") == "<!-- {{Word}} {{#Word}} -->降る");
}

TEST_CASE("Card templates: filters", "[anki][template]") {
    REQUIRE(Front("{{furigana:Reading}}") == "<ruby><rb>降</rb><rt>ふ</rt></ruby>る");
    REQUIRE(Front("{{kana:Reading}}") == "ふる");
    REQUIRE(Front("{{kanji:Reading}}") == "降る");
    REQUIRE(Front("{{text:Line}}") == "明日は雨が降るらしい。");
    REQUIRE(Front("{{furigana:Audio}}") == "[sound:line.ogg]");
    REQUIRE(Front("{{some-addon:Word}}") == "降る");
    REQUIRE(Front("{{hint:Word}}") == "<a class=\"hint\">Word</a>");
    REQUIRE(Front("{{hint:Empty}}").empty());
    REQUIRE(Front("{{tts ja_JP:Word}}").empty());
    REQUIRE(Front("{{type:Word}}").find("降る") == std::string::npos);
    // A space parts two words with readings; it goes with the second.
    const Anki::NoteFields two{{"F", "雨[あめ]が 降[ふ]る&nbsp;日[ひ]"}};
    REQUIRE(Anki::FillCard({"", "{{kana:F}}", ""}, two, false) == "あめがふるひ");
    REQUIRE(Anki::FillCard({"", "{{kanji:text:F}}", ""}, two, false) == "雨が降る日");
}

TEST_CASE("Card templates: clozes", "[anki][template]") {
    const Anki::NoteFields note{{"T", "a {{c1::b}} {{c2::c}} {{c1::d::hint}}"}, {"Nested", "{{c1::x {{c2::y}} z}}"}};
    const Anki::CardType type{"Cloze", "{{cloze:T}}|{{cloze:Nested}}", "{{cloze:T}}|{{cloze:Nested}}"};
    REQUIRE(Anki::FillCard(type, note, false) ==
            "a <span class=\"cloze\">[...]</span> <span class=\"cloze-inactive\">c</span> <span class=\"cloze\">[hint]</span>|"
            "<span class=\"cloze\">[...]</span>");
    REQUIRE(Anki::FillCard(type, note, true) ==
            "a <span class=\"cloze\">b</span> <span class=\"cloze-inactive\">c</span> <span class=\"cloze\">d</span>|"
            "<span class=\"cloze\">x <span class=\"cloze-inactive\">y</span> z</span>");
}

TEST_CASE("Card templates: the back and the page", "[anki][template]") {
    const Anki::CardType type{"Card 1", "{{Word}}{{Audio}}", "{{FrontSide}}<hr id=answer>{{Line}}{{Picture}}{{Audio}}"};
    REQUIRE(Anki::FillCard(type, Note, true) == "降る<hr id=answer>明日は雨が<b>降る</b>らしい。<img src=\"line.webp\">[sound:line.ogg]");
    REQUIRE(Anki::FillCard({"", "{{FrontSide}}a", ""}, Note, false) == "a");
    const std::string page = Anki::CardPage(type, ".card{color:red}</STYLE><script>x</script>", Note, true);
    REQUIRE(page.find("class=\"card card1\"") != std::string::npos);
    REQUIRE(page.find("line.webp") == std::string::npos);
    REQUIRE(page.find("[sound:") == std::string::npos);
    REQUIRE(page.find("furoshiki-picture\"></span>") != std::string::npos);
    REQUIRE(page.find("default-src 'none'") != std::string::npos);
    REQUIRE(page.find("</STYLE>") == std::string::npos);
    REQUIRE_FALSE(Anki::HasScript(type));
    REQUIRE(Anki::HasScript({"", "", "<SCRIPT src=x>"}));
    const std::string fields = Anki::FieldsPage(Note);
    REQUIRE(fields.find("<h1>Line</h1><div>明日は雨が<b>降る</b>らしい。</div>") != std::string::npos);
}
