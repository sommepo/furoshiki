// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The card builder without Qt (anki/card_fields.h) beside the desktop's: the same card, field by
// field, for every marker. READER_CARD_GLOSSARIES names a file of glossaries to compare too, one
// JSON array a line.

#include <cstdlib>
#include <QFile>
#include <catch2/catch_test_macros.hpp>
#include "anki/card_fields.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/tests/test_util.h"

using namespace ReaderApp;

namespace {

std::vector<std::string> Strings(const QStringList& list) {
    std::vector<std::string> out;
    for (const QString& one : list) {
        out.push_back(one.toStdString());
    }
    return out;
}

Anki::Card Same(const CardContext& c) {
    Anki::Card out;
    out.line = c.line.text.toStdString();
    for (const auto& ruby : c.line.ruby) {
        out.ruby.push_back({ruby.start, ruby.length, ruby.reading.toStdString()});
    }
    out.first = c.word_first;
    out.last = c.word_last;
    out.title = c.game_title.toStdString();
    out.url = c.game_url.toStdString();
    out.console = c.console.toStdString();
    out.speaker = c.line.speaker.toStdString();
    out.translation = c.translation.toStdString();
    out.before = Strings(c.before);
    out.picture = c.screenshot_name.toStdString();
    out.audio = c.audio_name.toStdString();
    out.word_audio = c.word_audio_name.toStdString();
    out.dictionaries = Strings(c.dictionary_titles);
    for (auto it = c.dictionary_kinds.cbegin(); it != c.dictionary_kinds.cend(); ++it) {
        out.kinds[it.key().toStdString()] = it.value().toStdString();
    }
    for (auto it = c.dictionary_categories.cbegin(); it != c.dictionary_categories.cend(); ++it) {
        out.categories[it.key().toStdString()] = it.value().toStdString();
    }
    if (c.word) {
        Anki::Word word;
        word.expression = c.word->expression.toStdString();
        word.reading = c.word->reading.toStdString();
        word.matched = c.word->matched_text.toStdString();
        word.reasons = Strings(c.word->reasons);
        word.picked = c.word->picked;
        for (const TermEntry& entry : c.word->entries) {
            ReaderLookup::TermEntry one;
            one.dictionary = entry.dictionary.toStdString();
            one.expression = entry.expression.toStdString();
            one.definition_tags = entry.definition_tags.toStdString();
            one.rules = entry.rules.toStdString();
            one.glossary_json = entry.glossary_json.toStdString();
            one.scoped = entry.scoped;
            word.entries.push_back(one);
        }
        for (const Frequency& one : c.word->frequencies) {
            word.frequencies.push_back({one.dictionary.toStdString(), one.display.toStdString(), one.rank_based ? one.value : std::nullopt});
        }
        for (const PitchAccent& one : c.word->pitches) {
            word.pitches.push_back({one.reading.toStdString(), {one.positions.cbegin(), one.positions.cend()}});
        }
        out.word = word;
    }
    return out;
}

void Compare(const QStringList& templates, const CardContext& card) {
    const Anki::Card same = Same(card);
    for (const QString& text : templates) {
        INFO(text.toStdString());
        const QString desktop = CardBuilder::Build({{QStringLiteral("f"), text}}, card).value(QStringLiteral("f"));
        REQUIRE(Anki::BuildFields({{"f", text.toStdString()}}, same).at(0).second == desktop.toStdString());
    }
}

QStringList Templates() {
    QStringList out;
    for (const auto& [marker, about] : CardBuilder::Markers()) {
        out.append(u'{' + marker + u'}');
    }
    for (const char* more : {"{furigana-plain}", "{sentence-furigana-plain}", "{document-title}", "{pitch-accent-graphs}",
                             "{pitch-accent-categories}", "{popup-selection-text}", "{monolingual-definition-brief}",
                             "{bilingual-definition-fallback-no-dictionary}", "{monolingual-definition-fallback-brief}",
                             "{single-glossary-jmdict-english}", "{single-glossary-jmdict-english-brief}", "{single-glossary-kanji-no-dictionary}",
                             "{single-glossary-}", "{single-glossary-nothing}", "{single-frequency-jpdb-v2}", "{single-frequency-none}",
                             "{unknown}", "{Expression}", "{ expression }", "a{expression}b{{expression}}{", "{{c1::{expression}}}", "{}"}) {
        out.append(QString::fromUtf8(more));
    }
    return out;
}

TermEntry Entry(const char16_t* dictionary, const char* tags, const char* rules, const char16_t* glossary) {
    TermEntry out;
    out.dictionary = Q(dictionary);
    out.expression = Q(u"食べる");
    out.definition_tags = QString::fromLatin1(tags);
    out.rules = QString::fromLatin1(rules);
    out.glossary_json = Q(glossary);
    return out;
}

CardContext Card() {
    CardContext card;
    card.line.text = Q(u"昨日、<魚>\nを食べた。\nおいしかった𠮟");
    card.line.speaker = Q(u"成歩堂 & 真宵");
    card.line.ruby = {{0, 2, Q(u"きのう")}, {4, 1, Q(u"さかな")}, {8, 1, Q(u"た")}, {8, 2, Q(u"x")}};
    card.game_title = Q(u"Test & \"Game\"");
    card.game_url = Q(u"https://example.com/?a=1&b=2");
    card.console = Q(u"PlayStation 2");
    card.translation = Q(u"Yesterday I ate <fish>.\nIt was good");
    card.before = {Q(u"一行目\n二"), Q(u"<b>二行目")};
    card.screenshot_name = Q(u"a\"b.webp");
    card.audio_name = Q(u"line.ogg");
    card.word_audio_name = Q(u"word.mp3");
    LookupResult word;
    word.expression = Q(u"食べる");
    word.reading = Q(u"たべる");
    word.matched_text = Q(u"食べた");
    word.reasons = {Q(u"past"), Q(u"<polite>")};
    word.entries = {
        Entry(u"JMdict (English)", "1 v1 vt", "v1", u"[\"to eat {{c1::x}}\",\"to <live> on\\nsalary\"]"),
        Entry(u"JMdict (English)", "2 v1", "v1", u"[{\"type\":\"text\",\"text\":\"plain & simple\"},[\"食べる\",[\"past\"]]]"),
        Entry(u"大辞林 第四版", "", "v1", u"[{\"type\":\"structured-content\",\"content\":[{\"tag\":\"br\"},{\"tag\":\"div\",\"style\":{\"fontWeight\":\"bold\","
              u"\"marginTop\":1.5,\"color\":\"a;b\",\"x1\":2},\"data\":{\"content\":\"見出 a.b\",\"n\":3,\"𠮟\":true},\"lang\":\"ja\",\"content\":\"①たべる\"},"
              u"{\"tag\":\"ol\",\"content\":[{\"tag\":\"li\",\"content\":[\"一\",{\"tag\":\"ul\",\"content\":[{\"tag\":\"li\",\"content\":\"中\"}]}]},"
              u"{\"tag\":\"li\",\"content\":{\"tag\":\"ruby\",\"content\":[\"食\",{\"tag\":\"rt\",\"content\":\"た\"}]}}]},"
              u"{\"tag\":\"table\",\"content\":{\"tag\":\"tr\",\"content\":[{\"tag\":\"th\",\"colSpan\":2,\"content\":\"h\"},{\"tag\":\"td\",\"rowSpan\":3,\"content\":12.5}]}},"
              u"{\"tag\":\"img\",\"path\":\"a.png\"},{\"tag\":\"a\",\"href\":\"?query=x\",\"content\":\"in\"},{\"tag\":\"a\",\"href\":\"https://e.x/?a&b\",\"title\":\"t\","
              u"\"content\":\"out\"},{\"tag\":\"details\",\"content\":[{\"tag\":\"summary\",\"content\":\"s\"},\"d\"]},{\"tag\":\"font\",\"content\":\"f\"}]}]"),
        Entry(u"漢字 Kanji", "", "", u"[\"to eat; food\"]"),
        Entry(u"JMnedict", "", "", u"[\"Taberu\"]"),
        Entry(u"Broken", "n", "", u"[\"cut"),
    };
    word.entries[4].scoped = true;
    word.frequencies = {Frequency{Q(u"JPDB v2"), Q(u"800㋕"), 800.0, true}, Frequency{Q(u"Novels"), Q(u"1500"), 1500.0, true},
                        Frequency{Q(u"Count"), Q(u"12"), 12.0, false}, Frequency{Q(u"Text"), Q(u"top"), std::nullopt, true}};
    word.pitches = {PitchAccent{Q(u"P"), Q(u"たべる"), {2, 0}}, PitchAccent{Q(u"P2"), QString(), {2, 1, 3}}};
    card.word = word;
    card.word_first = 7;
    card.word_last = 9;
    return card;
}

} // namespace

TEST_CASE("Card fields without Qt: every marker as the desktop has it", "[reader][cards][fields]") {
    const QStringList templates = Templates();
    CardContext card = Card();
    Compare(templates, card);
    SECTION("definitions chosen in the popup") {
        card.word = CardBuilder::Pick(*card.word, {2, 0});
        Compare(templates, card);
        Anki::Word word = *Same(Card()).word;
        Anki::Pick(word, {2, 0});
        REQUIRE(word.picked == 2);
        REQUIRE(word.entries.at(0).dictionary == "JMdict (English)");
        REQUIRE(word.entries.at(1).dictionary == Q(u"大辞林 第四版").toStdString());
    }
    SECTION("dictionaries with a kind and a category set") {
        card.dictionary_categories = {{Q(u"JMdict (English)"), Q(u"exclude")}, {Q(u"漢字 Kanji"), Q(u"monolingual")}, {Q(u"大辞林 第四版"), Q(u"none")}};
        card.dictionary_kinds = {{Q(u"漢字 Kanji"), Q(u"name")}, {Q(u"JMnedict"), Q(u"word")}};
        card.dictionary_titles = {Q(u"JMdict (English)"), Q(u"JPDB_v2 (2025-01-01)")};
        Compare(templates, card);
    }
    SECTION("a word in kana, with nothing known of it") {
        card.word->expression = Q(u"タベル");
        card.word->reading.clear();
        card.word->entries.clear();
        card.word->frequencies.clear();
        card.word->pitches.clear();
        Compare(templates, card);
    }
    SECTION("the line alone") {
        card.word.reset();
        card.word_first = card.word_last = -1;
        Compare(templates, card);
        card.line.ruby.clear();
        card.before.clear();
        Compare(templates, card);
    }
    SECTION("a noun that takes する, and a place outside the line") {
        card.word->entries = {Entry(u"D", "n vs", "n vs", u"[]")};
        card.word_last = 400;
        Compare(templates, card);
    }
}

TEST_CASE("Card fields without Qt: furigana, note types and decks as the desktop has them", "[reader][cards][fields]") {
    CardContext card;
    LookupResult word;
    for (const auto& [expression, reading] : std::initializer_list<std::pair<const char16_t*, const char16_t*>>{
             {u"食べ物", u"たべもの"}, {u"お母さん", u"おかあさん"}, {u"ドア押し", u"どあおし"}, {u"引っ越し", u"ひっこし"},
             {u"今日", u"きょう"}, {u"聞き手", u"ききて"}, {u"歯ブラシ", u"はぶらし"}, {u"大人", u"x"}, {u"買い", u"か"}, {u"𠮟る", u"しかる"}}) {
        word.expression = Q(expression);
        word.reading = Q(reading);
        card.word = word;
        Compare({QStringLiteral("{furigana}"), QStringLiteral("{furigana-html}"), QStringLiteral("{kanji}"), QStringLiteral("{reading}")}, card);
    }
    for (const char* fields : {"Expression RelatedExpression MainDefinition IsSentenceCard SentenceTranslation Picture Other",
                               "Expression ExpressionFurigana ExpressionReading ExpressionAudio SelectionText MainDefinition IsSentenceCard FreqSort Hint",
                               "word reading dictionaryPreference selectionText definition wordAudio", "Key Word PrimaryDefinition WordReadingHiragana PAPositions PASilence",
                               "Front Back", "Vocab-Kanji Sentence_Audio Source_URL Audio Meaning Freq Pitch link Nothing"}) {
        const QStringList names = QString::fromLatin1(fields).split(u' ');
        const auto desktop = CardBuilder::SuggestMapping(names);
        const Anki::Fields ours = Anki::SuggestFields(Strings(names));
        REQUIRE(Anki::KnownNoteType(Strings(names)) == CardBuilder::KnownNoteType(names).toStdString());
        REQUIRE(ours.size() == static_cast<std::size_t>(names.size()));
        for (const auto& [field, marker] : ours) {
            INFO(field);
            REQUIRE(marker == desktop.value(QString::fromStdString(field)).toStdString());
        }
    }
    for (const char16_t* title : {u"JMdict (English)", u"大辞林 第四版", u"JPDB_v2 (2025-01-01)", u"[JA-EN] Ｘ・Ｙ  z"}) {
        REQUIRE(Anki::DictionaryMarker(Q(title).toStdString()) == CardBuilder::SingleGlossaryMarkers({Q(title)}).at(0).first.toStdString());
    }
    for (const QStringList& decks : {QStringList{}, {"Default"}, {"Default", "A"}, {"A", "My Mining"}}) {
        REQUIRE(Anki::ChooseDeck(Strings(decks)) == CardBuilder::ChooseDeck(decks).toStdString());
    }
    REQUIRE(Anki::ChooseNoteType({{"Basic", 2, {}}, {"Lapis", 9, {}}}) == "Lapis");
    REQUIRE(Anki::ChooseNoteType({{"Cloze", 0, {"Text"}}, {"Basic", 0, {"Front", "Back"}}}) == "Basic");
    REQUIRE(Anki::ChooseNoteType({{"Cloze", 0, {"Text"}}}).empty());
    REQUIRE(Anki::MarkersIn("{sentence}<br>{url}{sentence}{x y}") == std::vector<std::string>{"sentence", "url"});
}

TEST_CASE("Card fields without Qt: the definitions of real dictionaries", "[reader][cards][fields]") {
    const char* path = std::getenv("READER_CARD_GLOSSARIES");
    if (!path) {
        SKIP("READER_CARD_GLOSSARIES names no file");
    }
    QFile file(QString::fromLocal8Bit(path));
    REQUIRE(file.open(QIODevice::ReadOnly));
    CardContext card = Card();
    int count = 0;
    while (!file.atEnd()) {
        card.word->entries = {Entry(u"D", "", "", u"[]")};
        card.word->entries[0].glossary_json = QString::fromUtf8(file.readLine());
        Compare({QStringLiteral("{glossary}"), QStringLiteral("{glossary-plain}")}, card);
        ++count;
    }
    REQUIRE(count > 0);
}
