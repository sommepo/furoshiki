// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QRegularExpression>
#include <catch2/catch_test_macros.hpp>
#include "reader/desktop/anki.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/tests/test_util.h"

using namespace ReaderApp;

namespace {

/// A card about 食べた in a made-up line, with what two made-up dictionaries say of 食べる.
CardContext WordCard() {
    CardContext card;
    card.line.text = Q(u"昨日、<魚>を食べた。\nおいしかった");
    card.line.speaker = Q(u"成歩堂");
    card.line.ruby = {{0, 2, Q(u"きのう")}};
    card.game_title = Q(u"Test & Game");
    LookupResult word;
    word.expression = Q(u"食べる");
    word.reading = Q(u"たべる");
    word.matched_text = Q(u"食べた");
    word.reasons = {QStringLiteral("past")};
    TermEntry first;
    first.dictionary = QStringLiteral("Dict A");
    first.definition_tags = QStringLiteral("v1 vt");
    first.glossary_json = QStringLiteral("[\"to eat\",\"to live on\"]");
    TermEntry second;
    second.dictionary = QStringLiteral("Dict B");
    second.definition_tags = QStringLiteral("v1");
    second.glossary_json = Q(u"[\"食物を口に入れる\"]");
    word.entries = {first, second};
    word.frequencies = {Frequency{QStringLiteral("F1"), QStringLiteral("800"), 800.0, true},
                        Frequency{QStringLiteral("F2"), QStringLiteral("1500"), 1500.0, true}};
    word.pitches = {PitchAccent{QStringLiteral("P"), Q(u"たべる"), {2, 0}},
                    PitchAccent{QStringLiteral("P2"), Q(u"たべる"), {2}}};
    card.word = word;
    card.word_first = 7;
    card.word_last = 9;
    return card;
}

QString One(const QString& text, const CardContext& card) {
    return CardBuilder::Build({{QStringLiteral("f"), text}}, card).value(QStringLiteral("f"));
}

} // namespace

TEST_CASE("CardBuilder: markers of a word card", "[reader][cards]") {
    const CardContext card = WordCard();
    REQUIRE(One(QStringLiteral("{expression}"), card) == Q(u"食べる"));
    REQUIRE(One(QStringLiteral("{reading}"), card) == Q(u"たべる"));
    REQUIRE(One(QStringLiteral("{furigana}"), card) == Q(u"食[た]べる"));
    REQUIRE(One(QStringLiteral("{furigana-html}"), card) == Q(u"<ruby>食<rt>た</rt></ruby>べる"));
    REQUIRE(One(QStringLiteral("{sentence}"), card) ==
            Q(u"昨日、&lt;魚&gt;を<b>食べた</b>。おいしかった"));
    REQUIRE(One(QStringLiteral("{sentence-plain}"), card) ==
            Q(u"昨日、&lt;魚&gt;を食べた。おいしかった"));
    REQUIRE(One(QStringLiteral("{sentence-furigana}"), card) ==
            Q(u"昨日[きのう]、&lt;魚&gt;を食べた。おいしかった"));
    REQUIRE(One(QStringLiteral("{speaker} / {source}"), card) == Q(u"成歩堂 / Test &amp; Game"));
    // The game's page, as {url} is the page's address in Yomitan; nothing without a game.
    REQUIRE(One(QStringLiteral("{url}"), card).isEmpty());
    CardContext addressed = card;
    addressed.game_url = SourceAddress::Of(TestOtherGame);
    if (*Reader::ConsoleTraits::GamePage == '\0') {
        // A console whose games have no page: {url} stays empty, as without a game; a made-up
        // address shows what {url} does with one.
        REQUIRE(addressed.game_url.isEmpty());
        REQUIRE(One(QStringLiteral("{url}"), addressed).isEmpty());
        addressed.game_url = QStringLiteral("https://example.com/game");
    }
    REQUIRE_FALSE(addressed.game_url.isEmpty());
    REQUIRE(One(QStringLiteral("{url}"), addressed) == addressed.game_url);
    REQUIRE(One(QStringLiteral("<a href=\"{url}\">{source}</a>"), addressed) ==
            QStringLiteral("<a href=\"") + addressed.game_url + Q(u"\">Test &amp; Game</a>"));
    REQUIRE(One(QStringLiteral("{frequencies}"), card) == QStringLiteral("F1: 800<br>F2: 1500"));
    REQUIRE(One(QStringLiteral("{frequency-rank}"), card) == QStringLiteral("1043"));
    REQUIRE(One(QStringLiteral("{pitch-positions}"), card) == QStringLiteral("2, 0"));
    REQUIRE(One(QStringLiteral("{part-of-speech}"), card) == QStringLiteral("v1, vt"));
    REQUIRE(One(QStringLiteral("{inflection}"), card) == QStringLiteral("past"));
    REQUIRE(One(QStringLiteral("{matched-text}"), card) == Q(u"食べた"));
    REQUIRE(One(QStringLiteral("{glossary-plain}"), card) ==
            Q(u"to eat; to live on<br>食物を口に入れる"));
}

TEST_CASE("CardBuilder: cloze parts, the pitch graph, one frequency list, kanji", "[reader][cards]") {
    const CardContext card = WordCard();
    REQUIRE(One(QStringLiteral("{cloze-prefix}|{cloze-body}|{cloze-suffix}"), card) == Q(u"昨日、&lt;魚&gt;を|食べた|。おいしかった"));
    CardContext sentence = card;
    sentence.word.reset();
    sentence.word_first = sentence.word_last = -1;
    REQUIRE(One(QStringLiteral("{cloze-prefix}|{cloze-body}|{cloze-suffix}"), sentence) == Q(u"昨日、&lt;魚&gt;を食べた。おいしかった||"));
    REQUIRE(One(QStringLiteral("{single-frequency-f2}"), card) == QStringLiteral("1500"));
    REQUIRE(One(QStringLiteral("{single-frequency-none}"), card).isEmpty());
    REQUIRE(CardBuilder::SingleFrequencyMarker(QStringLiteral("JPDB v2")) == QStringLiteral("single-frequency-jpdb-v2"));
    REQUIRE(One(QStringLiteral("{kanji}"), card) == Q(u"食"));
    REQUIRE(One(QStringLiteral("{dictionary}"), card) == QStringLiteral("Dict A"));
    REQUIRE(One(QStringLiteral("{glossary-brief}"), card).contains(QStringLiteral("<li data-dictionary=\"Dict A\">")));
    REQUIRE_FALSE(One(QStringLiteral("{glossary-brief}"), card).contains(QStringLiteral("<i>(")));
    REQUIRE(One(QStringLiteral("{glossary-no-dictionary}"), card).contains(QStringLiteral("<i>(v1, vt)</i>")));
    // きょ is one mora; たべる with a drop after the second: low, high, low, and low after the word.
    REQUIRE(CardBuilder::MoraCount(Q(u"きょう")) == 2);
    const QString graph = CardBuilder::PitchGraph(Q(u"たべる"), 2);
    REQUIRE(graph.contains(QStringLiteral("points=\"10,21 32,7 54,21 76,21\"")));
    REQUIRE(graph.contains(QStringLiteral("currentColor")));
    REQUIRE(CardBuilder::PitchGraph(Q(u"さくら"), 0).contains(QStringLiteral("points=\"10,21 32,7 54,7 76,7\"")));
    REQUIRE(CardBuilder::PitchGraph(Q(u"ねこ"), 1).contains(QStringLiteral("points=\"10,7 32,21 54,21\"")));
    REQUIRE(CardBuilder::PitchGraph(QString(), 1).isEmpty());
    // Each pattern once: 2 and 0.
    REQUIRE(One(QStringLiteral("{pitch-graph}"), card).count(QStringLiteral("<svg")) == 2);
}

TEST_CASE("CardBuilder: the glossary keeps Yomitan's structure", "[reader][cards]") {
    const CardContext card = WordCard();
    const QString all = One(QStringLiteral("{glossary}"), card);
    REQUIRE(all.startsWith(
        QStringLiteral("<div style=\"text-align: left;\" class=\"yomitan-glossary\"><ol>")));
    REQUIRE(all.contains(QStringLiteral("<li data-dictionary=\"Dict A\"><i>(v1, vt, Dict A)</i> "
                                        "<ul><li>to eat</li><li>to live on</li></ul></li>")));
    REQUIRE(all.contains(QStringLiteral("data-dictionary=\"Dict B\"")));
    const QString first = One(QStringLiteral("{glossary-first}"), card);
    REQUIRE(first.contains(QStringLiteral("Dict A")));
    REQUIRE_FALSE(first.contains(QStringLiteral("Dict B")));
}

TEST_CASE("CardBuilder: media, text around markers and unknown markers", "[reader][cards]") {
    CardContext card = WordCard();
    REQUIRE(One(QStringLiteral("{screenshot}{audio}"), card).isEmpty());
    card.screenshot_name = QStringLiteral("a\"b.jpg");
    card.audio_name = QStringLiteral("clip.ogg");
    REQUIRE(One(QStringLiteral("<div>{screenshot}</div> {audio}"), card) ==
            QStringLiteral("<div><img src=\"a&quot;b.jpg\"></div> [sound:clip.ogg]"));
    // A typo stays visible on the card rather than silently empty.
    REQUIRE(One(QStringLiteral("{expresion} {expression}"), card) == Q(u"{expresion} 食べる"));
    REQUIRE(One(QStringLiteral("no markers }{ here"), card) ==
            QStringLiteral("no markers }{ here"));
}

TEST_CASE("CardBuilder: a card of the sentence alone", "[reader][cards]") {
    CardContext card = WordCard();
    card.word.reset();
    card.word_first = -1;
    card.word_last = -1;
    // The line stands in for the word, so that a note type made for words still gets a note.
    REQUIRE(One(QStringLiteral("{expression}"), card) ==
            Q(u"昨日、&lt;魚&gt;を食べた。おいしかった"));
    REQUIRE(One(QStringLiteral("{furigana}"), card) ==
            Q(u"昨日[きのう]、&lt;魚&gt;を食べた。おいしかった"));
    REQUIRE(One(QStringLiteral("{reading}{glossary}{frequencies}{inflection}"), card).isEmpty());
    REQUIRE(One(QStringLiteral("{sentence}"), card) ==
            Q(u"昨日、&lt;魚&gt;を食べた。おいしかった"));
}

TEST_CASE("CardBuilder: which media a mapping asks for", "[reader][cards]") {
    REQUIRE(CardBuilder::NeedsScreenshot({QStringLiteral("{sentence}<br>{screenshot}")}));
    REQUIRE_FALSE(CardBuilder::NeedsScreenshot({QStringLiteral("{sentence}")}));
    REQUIRE(CardBuilder::NeedsAudio({QStringLiteral("x"), QStringLiteral("{audio}")}));
    REQUIRE(CardBuilder::MarkersIn({QStringLiteral("{a-b} {c}{c}")}) ==
            QSet<QString>{QStringLiteral("a-b"), QStringLiteral("c")});
}

TEST_CASE("CardBuilder: mappings are stored and suggested", "[reader][cards]") {
    const QMap<QString, QString> mapping{{QStringLiteral("Word"), QStringLiteral("{expression}")},
                                         {Q(u"文"), QStringLiteral("{sentence}")}};
    REQUIRE(CardBuilder::ParseMapping(CardBuilder::MappingToJson(mapping)) == mapping);
    REQUIRE(CardBuilder::ParseMapping(QString()).isEmpty());
    REQUIRE(CardBuilder::ParseMapping(QStringLiteral("broken")).isEmpty());

    const auto suggested = CardBuilder::SuggestMapping(
        {QStringLiteral("Expression"), QStringLiteral("Expression Furigana"),
         QStringLiteral("Expression_Reading"), QStringLiteral("Sentence"),
         QStringLiteral("SentenceAudio"), QStringLiteral("Picture"),
         QStringLiteral("MainDefinition"), QStringLiteral("FreqSort"),
         QStringLiteral("Pitch-Position"), QStringLiteral("Misc Info"), QStringLiteral("Hint")});
    REQUIRE(suggested.value(QStringLiteral("Expression")) == QStringLiteral("{expression}"));
    REQUIRE(suggested.value(QStringLiteral("Expression Furigana")) == QStringLiteral("{furigana}"));
    REQUIRE(suggested.value(QStringLiteral("Expression_Reading")) == QStringLiteral("{reading}"));
    REQUIRE(suggested.value(QStringLiteral("Sentence")) == QStringLiteral("{sentence}"));
    REQUIRE(suggested.value(QStringLiteral("SentenceAudio")) == QStringLiteral("{audio}"));
    REQUIRE(suggested.value(QStringLiteral("Picture")) == QStringLiteral("{screenshot}"));
    REQUIRE(suggested.value(QStringLiteral("MainDefinition")) == QStringLiteral("{glossary}"));
    REQUIRE(suggested.value(QStringLiteral("FreqSort")) == QStringLiteral("{frequency-rank}"));
    REQUIRE(suggested.value(QStringLiteral("Pitch-Position")) ==
            QStringLiteral("{pitch-positions}"));
    REQUIRE(suggested.value(QStringLiteral("Misc Info")) == QStringLiteral("{source}"));
    REQUIRE(ReaderApp::CardBuilder::SuggestMapping({QStringLiteral("Source URL")})
                .value(QStringLiteral("Source URL")) == QStringLiteral("{url}"));
    REQUIRE(suggested.contains(QStringLiteral("Hint")));
    REQUIRE(suggested.value(QStringLiteral("Hint")).isEmpty());
}

TEST_CASE("CardBuilder: the lines before, and the line in English", "[reader][cards]") {
    CardContext card = WordCard();
    REQUIRE(One(QStringLiteral("{context}|{previous-sentence}|{translation}"), card) ==
            QStringLiteral("||"));
    card.before = {Q(u"一つ目"), Q(u"二つ<目>\nの行")};
    card.translation = QStringLiteral("I ate fish & rice.");
    REQUIRE(One(QStringLiteral("{context}"), card) == Q(u"一つ目<br>二つ&lt;目&gt;の行"));
    REQUIRE(One(QStringLiteral("{previous-sentence}"), card) == Q(u"二つ&lt;目&gt;の行"));
    REQUIRE(One(QStringLiteral("{translation}"), card) == QStringLiteral("I ate fish &amp; rice."));
}

TEST_CASE("CardBuilder: a first setup's deck and note type", "[reader][cards]") {
    using namespace ReaderApp;
    // A deck named for mining before any other; never Default while there is another; Default
    // when it is all a new collection has.
    REQUIRE(CardBuilder::ChooseDeck({QStringLiteral("Default"), QStringLiteral("Core 2k"), Q(u"日本語::Mining deck")}) == Q(u"日本語::Mining deck"));
    REQUIRE(CardBuilder::ChooseDeck({QStringLiteral("Default"), Q(u"日本語::Vocab")}) == Q(u"日本語::Vocab"));
    REQUIRE(CardBuilder::ChooseDeck({QStringLiteral("Default")}) == QStringLiteral("Default"));
    REQUIRE(CardBuilder::ChooseDeck({}).isEmpty());

    // The definitions chosen in the popup come first, and are the only ones where one is asked for.
    CardContext card;
    ReaderApp::LookupResult word;
    word.expression = Q(u"猫");
    for (const auto& [dictionary, gloss] : {std::pair{"A", "one"}, std::pair{"A", "two"}, std::pair{"B", "three"}, std::pair{"C", "four"}}) {
        ReaderApp::TermEntry entry;
        entry.dictionary = QString::fromUtf8(dictionary);
        entry.glossary_json = QStringLiteral("[\"%1\"]").arg(QString::fromUtf8(gloss));
        word.entries.append(entry);
    }
    card.dictionary_categories = {{QStringLiteral("A"), QStringLiteral("bilingual")}, {QStringLiteral("B"), QStringLiteral("exclude")},
                                  {QStringLiteral("C"), QStringLiteral("monolingual")}};
    const auto one = [&](const char* marker) {
        QString text = CardBuilder::Build({{QStringLiteral("F"), QString::fromUtf8(marker)}}, card).value(QStringLiteral("F"));
        return text.remove(QRegularExpression(QStringLiteral("<[^>]*>")));
    };
    card.word = word;
    REQUIRE(one("{glossary-first}") == QStringLiteral("(A) one(A) two"));
    card.word = CardBuilder::Pick(word, {2});
    REQUIRE(one("{glossary-first}") == QStringLiteral("(B) three"));
    REQUIRE(one("{popup-selection-text}") == QStringLiteral("(B) three"));
    REQUIRE(one("{glossary}") == QStringLiteral("(B) three(A) one(A) two(C) four"));
    REQUIRE(one("{monolingual-definition-fallback}") == QStringLiteral("(B) three"));
    REQUIRE(one("{monolingual-definition}") == QStringLiteral("(C) four"));
    card.word = CardBuilder::Pick(word, {1});
    REQUIRE(one("{bilingual-definition}") == QStringLiteral("(A) two"));

    // A game's own deck, inside the usual one, and where a word is then looked for.
    REQUIRE(CardBuilder::GameDeck(QStringLiteral("Mining"), QStringLiteral(" Fate::stay  night")) == QStringLiteral("Mining::Fate:stay night"));
    REQUIRE(CardBuilder::ScopeOf(QStringLiteral("Mining::CLANNAD"), QStringLiteral("Mining")) == QStringLiteral("Mining"));
    REQUIRE(CardBuilder::ScopeOf(QStringLiteral("Other"), QStringLiteral("Mining")) == QStringLiteral("Other"));

    const QStringList types{QStringLiteral("Basic"), QStringLiteral("Cloze"), QStringLiteral("Lapis"), QStringLiteral("Sentence cards")};
    const auto fields = [](const QString& type) {
        return type == QStringLiteral("Lapis")            ? QStringList{QStringLiteral("Expression"), QStringLiteral("ExpressionReading"), QStringLiteral("MainDefinition"), QStringLiteral("Sentence")}
               : type == QStringLiteral("Sentence cards") ? QStringList{QStringLiteral("Word"), QStringLiteral("Sentence"), QStringLiteral("Picture")}
               : type == QStringLiteral("Cloze")          ? QStringList{QStringLiteral("Text"), QStringLiteral("Back Extra")}
                                                          : QStringList{QStringLiteral("Front"), QStringLiteral("Back")};
    };
    // The note type most of the deck's notes are.
    REQUIRE(CardBuilder::ChooseNoteType(types, [](const QString& type) -> qsizetype { return type == QStringLiteral("Sentence cards") ? 40 : type == QStringLiteral("Lapis") ? 3 : 0; }, fields) ==
            QStringLiteral("Sentence cards"));
    // An empty deck: the first whose field names say where the word goes.
    const QString in_empty = CardBuilder::ChooseNoteType(types, [](const QString&) -> qsizetype { return 0; }, fields);
    REQUIRE_FALSE(in_empty.isEmpty());
    REQUIRE(CardBuilder::SuggestMapping(fields(in_empty)).values().join(QLatin1Char(' ')).contains(QStringLiteral("{expression}")));
    // No field names indicate a word field, so leave the selection empty.
    REQUIRE(CardBuilder::ChooseNoteType({QStringLiteral("Cloze")}, [](const QString&) -> qsizetype { return 0; }, fields).isEmpty());
}

TEST_CASE("CardBuilder: pitch patterns by name", "[reader][cards]") {
    // The name of one drop, as Yomitan names it.
    REQUIRE(CardBuilder::PitchCategory(Q(u"さくら"), 0, false) == QStringLiteral("heiban"));
    REQUIRE(CardBuilder::PitchCategory(Q(u"ねこ"), 1, false) == QStringLiteral("atamadaka"));
    REQUIRE(CardBuilder::PitchCategory(Q(u"たまご"), 2, false) == QStringLiteral("nakadaka"));
    REQUIRE(CardBuilder::PitchCategory(Q(u"おとこ"), 3, false) == QStringLiteral("odaka"));
    // きょ is one mora: 今日 (きょう, 2 morae) with a drop after the second is odaka.
    REQUIRE(CardBuilder::PitchCategory(Q(u"きょう"), 2, false) == QStringLiteral("odaka"));
    // っ and ー are a mora each: がっこう has four.
    REQUIRE(CardBuilder::PitchCategory(Q(u"がっこう"), 3, false) == QStringLiteral("nakadaka"));
    REQUIRE(CardBuilder::PitchCategory(Q(u"たべる"), 2, true) == QStringLiteral("kifuku"));
    REQUIRE(CardBuilder::PitchCategory(Q(u"あける"), 0, true) == QStringLiteral("heiban"));
    REQUIRE(CardBuilder::PitchCategory(Q(u"ねこ"), -1, false).isEmpty());

    // On a card: each pattern once, with a comma and no space; a verb by its entries' word class.
    CardContext card = WordCard();
    REQUIRE(One(QStringLiteral("{pitch-categories}"), card) == QStringLiteral("nakadaka,heiban"));
    card.word->entries[0].rules = QStringLiteral("v1");
    REQUIRE(One(QStringLiteral("{pitch-categories}"), card) == QStringLiteral("kifuku,heiban"));
    REQUIRE(One(QStringLiteral("{pitch-accent-categories}"), card) == QStringLiteral("kifuku,heiban"));
    // A noun that takes する is named as a noun.
    card.word->entries[0].rules = QStringLiteral("vs");
    card.word->entries[0].definition_tags = QStringLiteral("n vs");
    REQUIRE(One(QStringLiteral("{pitch-categories}"), card) == QStringLiteral("nakadaka,heiban"));
    card.word.reset();
    REQUIRE(One(QStringLiteral("{pitch-categories}"), card).isEmpty());
    REQUIRE(CardBuilder::SuggestMapping({QStringLiteral("PitchCategories")}).value(QStringLiteral("PitchCategories")) ==
            QStringLiteral("{pitch-categories}"));
}

TEST_CASE("CardBuilder: one dictionary's definitions", "[reader][cards]") {
    REQUIRE(CardBuilder::SingleGlossaryMarker(QStringLiteral("JMdict (English)")) == QStringLiteral("single-glossary-jmdict-english"));
    REQUIRE(CardBuilder::SingleGlossaryMarker(QStringLiteral("Jitendex.org [2025-06-01]")) ==
            QStringLiteral("single-glossary-jitendexorg-2025-06-01"));
    REQUIRE(CardBuilder::SingleGlossaryMarker(Q(u"明鏡国語辞典　第三版")) == Q(u"single-glossary-明鏡国語辞典-第三版"));
    REQUIRE(CardBuilder::SingleGlossaryMarker(QStringLiteral("()")).isEmpty());
    const auto offered = CardBuilder::SingleGlossaryMarkers({QStringLiteral("Dict A"), QStringLiteral("Dict B"), QStringLiteral("dict_a")});
    REQUIRE(offered.size() == 2);
    REQUIRE(offered[0].first == QStringLiteral("single-glossary-dict-a"));

    CardContext card = WordCard();
    card.word->entries[1].dictionary = Q(u"明鏡国語辞典　第三版");
    const QString first = One(QStringLiteral("{single-glossary-dict-a}"), card);
    REQUIRE(first.contains(QStringLiteral("to eat")));
    REQUIRE(first.contains(QStringLiteral("<i>(v1, vt, Dict A)</i>")));
    REQUIRE_FALSE(first.contains(Q(u"食物")));
    // A title with digits and Japanese in it is a marker too.
    const QString second = One(Q(u"a {single-glossary-明鏡国語辞典-第三版} b"), card);
    REQUIRE(second.startsWith(QStringLiteral("a <div")));
    REQUIRE(second.endsWith(QStringLiteral("</div> b")));
    REQUIRE(second.contains(Q(u"食物を口に入れる")));
    REQUIRE_FALSE(second.contains(QStringLiteral("to eat")));
    // Without the dictionary's name, and without anything before the definitions.
    REQUIRE(One(QStringLiteral("{single-glossary-dict-a-no-dictionary}"), card).contains(QStringLiteral("<i>(v1, vt)</i> ")));
    const QString brief = One(QStringLiteral("{single-glossary-dict-a-brief}"), card);
    REQUIRE(brief.contains(QStringLiteral("to eat")));
    REQUIRE_FALSE(brief.contains(QStringLiteral("<i>(")));
    // A dictionary that has nothing for this word leaves the field empty.
    REQUIRE(One(QStringLiteral("{single-glossary-dict-c}"), card).isEmpty());
    REQUIRE(One(QStringLiteral("x{single-glossary-dict-c}y"), card) == QStringLiteral("xy"));
    REQUIRE(CardBuilder::MarkersIn({Q(u"{single-glossary-明鏡国語辞典-第三版}{audio}")}).contains(QStringLiteral("audio")));
}

TEST_CASE("CardBuilder: a marker stays with a dictionary whose title has its date", "[reader][cards]") {
    CardContext card = WordCard();
    card.word->entries[0].dictionary = QStringLiteral("Jitendex.org [2026-11-23]");
    card.word->frequencies[0].dictionary = QStringLiteral("Freq [2026-11-23]");
    for (const char* suffix : {"", "-brief", "-no-dictionary"}) {
        const QString said = One(QStringLiteral("{single-glossary-jitendexorg-2026-10-23%1}").arg(QLatin1String(suffix)), card);
        CHECK(said.contains(QStringLiteral("to eat")));
        CHECK_FALSE(said.contains(Q(u"食物")));
    }
    CHECK(One(QStringLiteral("{single-frequency-freq-2026-10-23}"), card) == QStringLiteral("800"));
    CHECK(One(QStringLiteral("{single-glossary-dict-b-2026-10-23}"), card).contains(Q(u"食物")));
    CHECK(One(QStringLiteral("{single-glossary-dict-2026-10-23}"), card).isEmpty());
    // Both are installed, and the one meant has nothing for this word.
    card.dictionary_titles = {QStringLiteral("Jitendex.org [2026-10-23]"), QStringLiteral("Jitendex.org [2026-11-23]")};
    CHECK(One(QStringLiteral("{single-glossary-jitendexorg-2026-10-23}"), card).isEmpty());
    CHECK(One(QStringLiteral("{single-glossary-jitendexorg-2026-09-23}"), card).contains(QStringLiteral("to eat")));
}

TEST_CASE("CardBuilder: definitions by a dictionary's category", "[reader][cards]") {
    CardContext card = WordCard();
    // No dictionary has a category: the markers are known and empty, {glossary} as before.
    REQUIRE(One(QStringLiteral("x{monolingual-definition}{bilingual-definition-fallback}y"), card) == QStringLiteral("xy"));
    card.dictionary_categories = {{QStringLiteral("Dict A"), QStringLiteral("bilingual")},
                                  {QStringLiteral("Dict B"), QStringLiteral("monolingual")}};
    const QString mono = One(QStringLiteral("{monolingual-definition}"), card);
    REQUIRE(mono.contains(Q(u"食物を口に入れる")));
    REQUIRE_FALSE(mono.contains(QStringLiteral("to eat")));
    REQUIRE(mono.startsWith(QStringLiteral("<div style=\"text-align: left;\" class=\"yomitan-glossary\"><ol><li data-dictionary=\"Dict B\">")));
    const QString both = One(QStringLiteral("{bilingual-definition}"), card);
    REQUIRE(both.contains(QStringLiteral("to eat")));
    REQUIRE_FALSE(both.contains(Q(u"食物")));
    REQUIRE(One(QStringLiteral("{bilingual-definition-no-dictionary}"), card).contains(QStringLiteral("<i>(v1, vt)</i> ")));
    REQUIRE_FALSE(One(QStringLiteral("{bilingual-definition-brief}"), card).contains(QStringLiteral("<i>(")));
    // The other category stands in only for the "-fallback" forms.
    card.dictionary_categories.remove(QStringLiteral("Dict B"));
    REQUIRE(One(QStringLiteral("{monolingual-definition}"), card).isEmpty());
    REQUIRE(One(QStringLiteral("{monolingual-definition-fallback}"), card).contains(QStringLiteral("to eat")));
    REQUIRE_FALSE(One(QStringLiteral("{monolingual-definition-fallback-brief}"), card).contains(QStringLiteral("<i>(")));
    REQUIRE(One(QStringLiteral("{monolingual-definition-fallback-no-dictionary}"), card).contains(QStringLiteral("<i>(v1, vt)</i> ")));
    // Without an explicit category, detect it from the dictionary title; "none" disables detection.
    REQUIRE(CardBuilder::CategoryOfTitle(QStringLiteral("JMdict (English)")) == QStringLiteral("bilingual"));
    REQUIRE(CardBuilder::CategoryOfTitle(QStringLiteral("Jitendex.org [2025-01-01]")) == QStringLiteral("bilingual"));
    REQUIRE(CardBuilder::CategoryOfTitle(Q(u"大辞林 第四版")) == QStringLiteral("monolingual"));
    REQUIRE(CardBuilder::CategoryOfTitle(Q(u"明鏡国語辞典 第三版")) == QStringLiteral("monolingual"));
    REQUIRE(CardBuilder::CategoryOfTitle(QStringLiteral("JMnedict")).isEmpty());
    REQUIRE(CardBuilder::CategoryOfTitle(Q(u"旺文社漢字典 第四版")).isEmpty());
    REQUIRE(CardBuilder::CategoryOfTitle(Q(u"日本語文法辞典(全集)")).isEmpty());
    REQUIRE(CardBuilder::CategoryOfTitle(QStringLiteral("Dict A")).isEmpty());
    card.dictionary_categories.clear();
    card.word->entries[1].dictionary = Q(u"大辞林");
    REQUIRE(One(QStringLiteral("{monolingual-definition}"), card).contains(Q(u"食物を口に入れる")));
    REQUIRE(One(QStringLiteral("{bilingual-definition-fallback}"), card).contains(Q(u"食物を口に入れる")));
    card.dictionary_categories = {{Q(u"大辞林"), QStringLiteral("none")}};
    REQUIRE(One(QStringLiteral("{monolingual-definition}"), card).isEmpty());
    card.word->entries[1].dictionary = QStringLiteral("Dict B");
    // A dictionary kept off cards: in no field but its own.
    card.dictionary_categories = {{QStringLiteral("Dict A"), QStringLiteral("exclude")}};
    REQUIRE_FALSE(One(QStringLiteral("{glossary}"), card).contains(QStringLiteral("to eat")));
    REQUIRE(One(QStringLiteral("{glossary}"), card).contains(Q(u"食物")));
    REQUIRE(One(QStringLiteral("{glossary-first}"), card).contains(Q(u"食物")));
    REQUIRE_FALSE(One(QStringLiteral("{glossary-plain}"), card).contains(QStringLiteral("to eat")));
    REQUIRE(One(QStringLiteral("{single-glossary-dict-a}"), card).contains(QStringLiteral("to eat")));
}

TEST_CASE("CardBuilder: tags with the game, the console and the speaker", "[reader][cards]") {
    CardContext card = WordCard();
    card.console = QStringLiteral("PlayStation 2");
    const QStringList tags{QStringLiteral("furoshiki"), QStringLiteral("{source}"), QStringLiteral("{console}"),
                           QStringLiteral("by::{speaker}"), QStringLiteral("furoshiki")};
    CHECK(CardBuilder::Tags(tags, card) ==
          QStringList{QStringLiteral("furoshiki"), QStringLiteral("Test_&_Game"), QStringLiteral("PlayStation_2"), Q(u"by::成歩堂")});
    // A marker with nothing for this card: its tag is left out.
    card.line.speaker.clear();
    card.console.clear();
    CHECK(CardBuilder::Tags(tags, card) == QStringList{QStringLiteral("furoshiki"), QStringLiteral("Test_&_Game")});
    CHECK(CardBuilder::Build({{QStringLiteral("F"), QStringLiteral("{console}")}}, WordCard()).value(QStringLiteral("F")).isEmpty());
}

TEST_CASE("CardBuilder: definitions from names dictionaries", "[reader][cards]") {
    CardContext card = WordCard();
    // No names dictionary among them: empty, and {glossary} as before.
    REQUIRE(One(QStringLiteral("{name-glossary}"), card).isEmpty());
    // Detected by title (JMnedict), explicit kind override, or a game-scoped names dictionary.
    card.word->entries[1].dictionary = QStringLiteral("JMnedict");
    QString names = One(QStringLiteral("{name-glossary}"), card);
    REQUIRE(names.contains(Q(u"食物")));
    REQUIRE_FALSE(names.contains(QStringLiteral("to eat")));
    card.dictionary_kinds = {{QStringLiteral("JMnedict"), QStringLiteral("word")}, {QStringLiteral("Dict A"), QStringLiteral("name")}};
    names = One(QStringLiteral("{name-glossary}"), card);
    REQUIRE(names.contains(QStringLiteral("to eat")));
    REQUIRE_FALSE(names.contains(Q(u"食物")));
    card.dictionary_kinds.clear();
    card.word->entries[1].dictionary = QStringLiteral("Dict B");
    card.word->entries[1].scoped = true;
    REQUIRE(One(QStringLiteral("{name-glossary}"), card).contains(Q(u"食物")));
    REQUIRE(One(QStringLiteral("{glossary}"), card).contains(Q(u"食物")));
    // A scoped names dictionary whose title contains "English" is not auto-classified as bilingual.
    card.word->entries[1].dictionary = Q(u"名前 · Ace Attorney English");
    REQUIRE(One(QStringLiteral("{bilingual-definition}"), card).isEmpty());
}

TEST_CASE("CardBuilder: supplementary-plane kanji in {kanji}", "[reader][cards]") {
    CardContext card = WordCard();
    // U+20B9F (𠮟) is a Joyo kanji in CJK Extension B (a UTF-16 surrogate pair in QString).
    card.word->expression = QString::fromUtf8("\xF0\xA0\xAE\x9F\xE3\x82\x8B\xF0\xA0\xAE\x9F");
    REQUIRE(One(QStringLiteral("{kanji}"), card) == QString::fromUtf8("\xF0\xA0\xAE\x9F"));
}

TEST_CASE("CardBuilder: updating an existing card finds notes with Allow duplicates and keeps combined audio fields",
          "[reader][cards]") {
    REQUIRE(ShouldFindExisting(Duplicates::Allow, true));
    REQUIRE_FALSE(ShouldFindExisting(Duplicates::Allow, false));
    REQUIRE(ShouldFindExisting(Duplicates::RefuseInDeck, false));
    REQUIRE(ShouldFindExisting(Duplicates::RefuseAnywhere, false));

    const QMap<QString, QString> templates{
        {QStringLiteral("Expression"), QStringLiteral("{expression}")},
        {QStringLiteral("Sentence"), QStringLiteral("{sentence}")},
        {QStringLiteral("Audio"), QStringLiteral("{audio}{word-audio}")},
        {QStringLiteral("WordAudio"), QStringLiteral("{word-audio}")},
        {QStringLiteral("WrappedWordAudio"), QStringLiteral("<span>{word-audio}</span>")},
        {QStringLiteral("Picture"), QStringLiteral("{screenshot}")},
    };
    CardContext card = WordCard();
    card.audio_name = QStringLiteral("clip.ogg");
    const QMap<QString, QString> updated = CardBuilder::UpdateFields(templates, card, QStringLiteral("Expression"));
    REQUIRE_FALSE(updated.contains(QStringLiteral("Expression")));
    REQUIRE(updated.contains(QStringLiteral("Sentence")));
    REQUIRE(updated.value(QStringLiteral("Audio")) == QStringLiteral("[sound:clip.ogg]"));
    REQUIRE_FALSE(updated.contains(QStringLiteral("WordAudio")));
    REQUIRE_FALSE(updated.contains(QStringLiteral("WrappedWordAudio")));
    REQUIRE_FALSE(updated.contains(QStringLiteral("Picture")));

    // With a pronunciation fetched for the update, the field for it alone is still left as it is.
    card.word_audio_name = QStringLiteral("reader_word_fedcba9876543210.mp3");
    const QMap<QString, QString> fetched = CardBuilder::UpdateFields(templates, card, QStringLiteral("Expression"));
    REQUIRE(fetched.value(QStringLiteral("Audio")) == QStringLiteral("[sound:clip.ogg][sound:reader_word_fedcba9876543210.mp3]"));
    REQUIRE_FALSE(fetched.contains(QStringLiteral("WordAudio")));
    REQUIRE_FALSE(fetched.contains(QStringLiteral("WrappedWordAudio")));
    card.word_audio_name.clear();

    // When neither audio nor word audio is present, the combined field renders blank and is skipped.
    card.audio_name.clear();
    const QMap<QString, QString> no_audio = CardBuilder::UpdateFields(templates, card, QStringLiteral("Expression"));
    REQUIRE_FALSE(no_audio.contains(QStringLiteral("Audio")));
}

TEST_CASE("CardBuilder: updating a field that holds the line's clip and the pronunciation keeps the pronunciation",
          "[reader][cards]") {
    const QMap<QString, QString> templates{
        {QStringLiteral("Expression"), QStringLiteral("{expression}")},
        {QStringLiteral("Audio"), QStringLiteral("{audio}{word-audio}")},
    };
    CardContext card = WordCard();
    card.audio_name = QStringLiteral("reader_home_1765500000000.ogg");
    const QString key = QStringLiteral("Expression");
    const QString audio = QStringLiteral("Audio");

    // The note plays an older clip and the word's recording: the new clip replaces the old one
    // and the recording stays, also under the name Anki gave it.
    QMap<QString, QString> held{{audio, QStringLiteral("[sound:reader_home_1700000000000.ogg][sound:reader_word_0123456789abcdef.mp3]")}};
    REQUIRE(CardBuilder::KeptWordAudio(templates, held) == QStringLiteral("reader_word_0123456789abcdef.mp3"));
    REQUIRE(CardBuilder::UpdateFields(templates, card, key, held).value(audio) ==
            QStringLiteral("[sound:reader_home_1765500000000.ogg][sound:reader_word_0123456789abcdef.mp3]"));
    held[audio] = QStringLiteral("[sound:flycast_reader_1700000000000_ab12.m4a][sound:reader_word_0123456789abcdef_1.mp3]");
    REQUIRE(CardBuilder::UpdateFields(templates, card, key, held).value(audio) ==
            QStringLiteral("[sound:reader_home_1765500000000.ogg][sound:reader_word_0123456789abcdef_1.mp3]"));

    // A recording fetched for this update is the one written.
    card.word_audio_name = QStringLiteral("reader_word_fedcba9876543210.mp3");
    REQUIRE(CardBuilder::UpdateFields(templates, card, key, held).value(audio) ==
            QStringLiteral("[sound:reader_home_1765500000000.ogg][sound:reader_word_fedcba9876543210.mp3]"));
    card.word_audio_name.clear();

    // A sound that is neither a line clip of the app nor its recording may be a pronunciation
    // from elsewhere: the field is left as it is.
    held[audio] = QStringLiteral("[sound:reader_home_1700000000000.ogg][sound:forvo_neko.mp3]");
    REQUIRE(CardBuilder::KeptWordAudio(templates, held).isEmpty());
    REQUIRE_FALSE(CardBuilder::UpdateFields(templates, card, key, held).contains(audio));

    // Only a line clip, or nothing: the new clip is written.
    held[audio] = QStringLiteral("[sound:reader_home_1700000000000.ogg]");
    REQUIRE(CardBuilder::UpdateFields(templates, card, key, held).value(audio) ==
            QStringLiteral("[sound:reader_home_1765500000000.ogg]"));
    REQUIRE(CardBuilder::UpdateFields(templates, card, key, {}).value(audio) ==
            QStringLiteral("[sound:reader_home_1765500000000.ogg]"));

    // The field picker names the marker without a provider.
    bool found = false;
    for (const auto& [marker, description] : CardBuilder::Markers()) {
        if (marker == QStringLiteral("word-audio")) {
            found = true;
            REQUIRE(description == QStringLiteral("Word pronunciation"));
        }
    }
    REQUIRE(found);
}

TEST_CASE("CardBuilder: templates of popular note types", "[reader][cards]") {
    const QStringList lapis{QStringLiteral("Expression"), QStringLiteral("ExpressionFurigana"), QStringLiteral("ExpressionReading"),
                            QStringLiteral("ExpressionAudio"), QStringLiteral("SelectionText"), QStringLiteral("MainDefinition"),
                            QStringLiteral("DefinitionPicture"), QStringLiteral("Sentence"), QStringLiteral("SentenceFurigana"),
                            QStringLiteral("SentenceAudio"), QStringLiteral("Picture"), QStringLiteral("Glossary"),
                            QStringLiteral("Hint"), QStringLiteral("IsWordAndSentenceCard"), QStringLiteral("IsClickCard"),
                            QStringLiteral("IsSentenceCard"), QStringLiteral("IsAudioCard"), QStringLiteral("PitchPosition"),
                            QStringLiteral("PitchCategories"), QStringLiteral("Frequency"), QStringLiteral("FreqSort"),
                            QStringLiteral("MiscInfo")};
    REQUIRE(CardBuilder::KnownNoteType(lapis) == QStringLiteral("Lapis"));
    const auto made = CardBuilder::SuggestMapping(lapis);
    REQUIRE(made.keys().size() == lapis.size());
    REQUIRE(made.value(QStringLiteral("SelectionText")).isEmpty());
    REQUIRE(made.value(QStringLiteral("SentenceFurigana")).isEmpty());
    REQUIRE(made.value(QStringLiteral("MainDefinition")) == QStringLiteral("{glossary-first}"));
    REQUIRE(made.value(QStringLiteral("ExpressionAudio")) == QStringLiteral("{word-audio}"));
    REQUIRE(made.value(QStringLiteral("FreqSort")) == QStringLiteral("{frequency-harmonic-rank}"));
    REQUIRE(made.value(QStringLiteral("IsSentenceCard")).isEmpty());

    QStringList kiku = lapis;
    kiku << QStringLiteral("RelatedExpression") << QStringLiteral("SentenceTranslation");
    REQUIRE(CardBuilder::KnownNoteType(kiku) == QStringLiteral("Kiku"));
    REQUIRE(CardBuilder::SuggestMapping(kiku).value(QStringLiteral("SentenceTranslation")) == QStringLiteral("{translation}"));
    REQUIRE(CardBuilder::KnownNoteType({QStringLiteral("word"), QStringLiteral("definition"), QStringLiteral("selectionText"),
                                        QStringLiteral("dictionaryPreference")}) == QStringLiteral("Senren"));
    REQUIRE(CardBuilder::KnownNoteType({QStringLiteral("Word"), QStringLiteral("PrimaryDefinition"), QStringLiteral("WordReadingHiragana"),
                                        QStringLiteral("PAPositions")}) == QStringLiteral("JPMN"));
    REQUIRE(CardBuilder::KnownNoteType({QStringLiteral("Expression"), QStringLiteral("Sentence")}).isEmpty());
}

TEST_CASE("CardBuilder: Yomitan's names for markers", "[reader][cards]") {
    const CardContext card = WordCard();
    REQUIRE(One(QStringLiteral("{furigana-plain}"), card) == One(QStringLiteral("{furigana}"), card));
    REQUIRE(One(QStringLiteral("{sentence-furigana-plain}"), card) == One(QStringLiteral("{sentence-furigana}"), card));
    REQUIRE(One(QStringLiteral("{document-title}"), card) == QStringLiteral("Test &amp; Game"));
    REQUIRE(One(QStringLiteral("{popup-selection-text}"), card).isEmpty());
    REQUIRE(One(QStringLiteral("{pitch-accent-positions}"), card) ==
            QStringLiteral("<ol><li><span class=\"pronunciation-downstep-notation\" data-downstep-position=\"2\">[2]</span></li>"
                           "<li><span class=\"pronunciation-downstep-notation\" data-downstep-position=\"0\">[0]</span></li></ol>"));
    REQUIRE(One(QStringLiteral("{frequency-harmonic-rank}"), card) == One(QStringLiteral("{frequency-rank}"), card));
    CardContext sentence = card;
    sentence.word.reset();
    REQUIRE(One(QStringLiteral("{frequency-harmonic-rank}"), sentence) == QStringLiteral("9999999"));
    REQUIRE(One(QStringLiteral("{pitch-accent-positions}"), sentence).isEmpty());
}

TEST_CASE("CardBuilder: {audio} in a field for the word's sound, as Yomitan's guides have it", "[reader][cards]") {
    const QMap<QString, QString> set_up{{QStringLiteral("ExpressionAudio"), QStringLiteral("{audio}")},
                                        {QStringLiteral("Word Audio"), QStringLiteral(" {audio} ")},
                                        {QStringLiteral("Audio"), QStringLiteral("{audio}")},
                                        {QStringLiteral("SentenceAudio"), QStringLiteral("{audio}")},
                                        {QStringLiteral("VocabAudio"), QStringLiteral("{audio}{word-audio}")}};
    const auto made = CardBuilder::YomitanWordAudio(set_up);
    REQUIRE(made.value(QStringLiteral("ExpressionAudio")) == QStringLiteral("{word-audio}"));
    REQUIRE(made.value(QStringLiteral("Word Audio")) == QStringLiteral("{word-audio}"));
    REQUIRE(made.value(QStringLiteral("Audio")) == QStringLiteral("{audio}"));
    REQUIRE(made.value(QStringLiteral("SentenceAudio")) == QStringLiteral("{audio}"));
    REQUIRE(made.value(QStringLiteral("VocabAudio")) == QStringLiteral("{audio}{word-audio}"));
}

TEST_CASE("CardBuilder: escapes Anki cloze syntax in substituted values but keeps template clozes", "[reader][cards]") {
    CardContext card = WordCard();
    card.word->entries[0].glossary_json = QStringLiteral("[\"If A, then {{c1::B}} and {{C2::C}}\"]");
    const QString glossary = One(QStringLiteral("{glossary}"), card);
    REQUIRE(glossary.contains(QStringLiteral("&#123;&#123;c1::B}}")));
    REQUIRE(glossary.contains(QStringLiteral("&#123;&#123;C2::C}}")));
    REQUIRE_FALSE(glossary.contains(QStringLiteral("{{c1::")));

    const QString templated = One(QStringLiteral("{{c1::{cloze-body}}}"), card);
    REQUIRE(templated.startsWith(QStringLiteral("{{c1::")));
}

TEST_CASE("CardBuilder: a marker put in one field and taken out of the others", "[reader][cards]") {
    const QString scene = QStringLiteral("{scene}");
    const QStringList fields{QStringLiteral("Word"), QStringLiteral("Sentence"), QStringLiteral("Misc")};
    QMap<QString, QString> to{{fields[0], QStringLiteral("{expression}")}, {fields[1], QStringLiteral("{sentence}")}, {fields[2], QString()}};
    const QMap<QString, QString> before = to;
    REQUIRE(CardBuilder::FieldWith(to, fields, scene).isEmpty());
    CardBuilder::PlaceMarker(to, scene, fields[2]);
    REQUIRE(to.value(fields[2]) == scene);
    CardBuilder::PlaceMarker(to, scene, fields[1]);
    REQUIRE(to.value(fields[1]) == QStringLiteral("{sentence}<br>{scene}"));
    REQUIRE(to.value(fields[2]).isEmpty());
    REQUIRE(CardBuilder::FieldWith(to, fields, scene) == fields[1]);
    // The same field again changes nothing.
    CardBuilder::PlaceMarker(to, scene, fields[1]);
    REQUIRE(to.value(fields[1]) == QStringLiteral("{sentence}<br>{scene}"));
    // A card without a link has no empty line in its place.
    CardContext card = WordCard();
    const QString plain = One(QStringLiteral("{sentence}"), card);
    REQUIRE(One(to.value(fields[1]), card) == plain);
    card.scene_url = QStringLiteral("furoshiki://scene/1");
    REQUIRE(One(to.value(fields[1]), card) == plain + QStringLiteral("<br><a href=\"furoshiki://scene/1\">Open scene</a>"));
    CardBuilder::PlaceMarker(to, scene, {});
    REQUIRE(to == before);
}
