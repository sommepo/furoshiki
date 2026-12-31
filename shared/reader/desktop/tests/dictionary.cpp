// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cstdio>
#include <list>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QResource>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <quazip.h>
#include <quazipfile.h>
#include "reader/desktop/dictionary.h"
#ifdef READER_DICT_ENGINE
#include "dict/library.h"
#endif
#include "reader/desktop/glossary.h"
#include "reader/desktop/names.h"
#include "reader/desktop/popup_model.h"
#include "reader/desktop/recommended_dictionaries.h"
#include "reader/desktop/scan_text.h"
#include "reader/desktop/settings.h"
#include "reader/lookup/word_split.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "reader/desktop/tests/test_util.h"

using namespace ReaderApp;

namespace {

using Files = QList<std::pair<QString, QString>>;

/// Dictionary import and lookup against small archives written for the test (no real data).
/// SQLite in memory, or the dictionary engine's library in a folder of the test's when
/// READER_DICT_BACKEND=engine.
QString DatabasePath(const QTemporaryDir& folder) {
    if (qEnvironmentVariable("READER_DICT_BACKEND") == QStringLiteral("engine")) {
        return QStringLiteral("engine:") + folder.filePath(QStringLiteral("library"));
    }
    return QStringLiteral(":memory:");
}

bool OnEngine() {
    return qEnvironmentVariable("READER_DICT_BACKEND") == QStringLiteral("engine");
}

struct Fixture {
    QTemporaryDir folder;
    DictionaryDatabase db{DatabasePath(folder)};
    DictionaryImporter importer{db};
    DictionaryLookup lookup{db};

    QString Archive(const QString& name, const Files& files) {
        const QString path = folder.filePath(name);
        QFile::remove(path);
        QuaZip zip(path);
        REQUIRE(zip.open(QuaZip::mdCreate));
        for (const auto& [entry, content] : files) {
            QuaZipFile file(&zip);
            REQUIRE(file.open(QIODevice::WriteOnly, QuaZipNewInfo(entry)));
            file.write(content.toUtf8());
            file.close();
        }
        zip.close();
        return path;
    }

    QString Structured() const {
        return Q(uR"({"type":"structured-content","content":[
        {"tag":"div","style":{"fontWeight":"bold"},"data":{"content":"gloss"},"content":"food"},
        {"tag":"ul","content":[{"tag":"li","content":"item one"},
          {"tag":"li","content":["item ",{"tag":"ruby","content":["二",{"tag":"rt","content":"に"}]}]}]},
        {"tag":"img","path":"x.png"}]})");
    }

    QString Terms() const {
        return Q(uR"json([
        ["食べる","たべる","v1","v1",100,["to eat","to live on"],1,""],
        ["読む","よむ","v5","v5",90,["to read"],2,""],
        ["高い","たかい","adj-i","adj-i",80,["high","expensive"],3,""],
        ["これ","","pn","",70,["this"],4,""],
        ["食べ物","たべもの","n","",60,[)json") +
               Structured() +
               Q(uR"json(],5,""],
        ["名","な","n","",50,["name"],6,""],
        ["名乗る","なのる","v5","v5",50,["to give one's name"],7,""],
        ["マリア","","n","",1,["Maria <the name>"],8,""],
        ["飼う","かう","v5","v5",40,["to keep (a pet)"],9,""],
        ["買う","かう","v5","v5",95,["to buy"],10,""]
    ])json");
    }

    QString Main() {
        return Archive(
            QStringLiteral("main.zip"),
            {
                // Deliberately not first in the archive: the importer must not rely on entry
                // order.
                {QStringLiteral("term_bank_1.json"), Terms()},
                {QStringLiteral("index.json"),
                 Q(uR"({"title":"Test Dict","revision":"r1","format":3,"author":"tests"})")},
                {QStringLiteral("tag_bank_1.json"), Q(uR"([["n","partOfSpeech",0,"noun",0]])")},
            });
    }

    QString FrequencyArchive() {
        return Archive(
            QStringLiteral("freq.zip"),
            {{QStringLiteral("index.json"),
              Q(uR"({"title":"Freq","revision":"1","format":3,"frequencyMode":"rank-based"})")},
             {QStringLiteral("term_meta_bank_1.json"), Q(uR"([
                ["食べる","freq",1500],
                ["読む","freq",{"reading":"よむ","frequency":{"value":800,"displayValue":"800㋕"}}],
                ["読む","freq",{"reading":"どく","frequency":5}],
                ["読む","pitch",{"reading":"よむ","pitches":[{"position":1},{"position":0}]}],
                ["買う","freq","rank 200"]
            ])")}});
    }

    /// A names dictionary for two games (tools/titles.py makes them: docs/titles.md).
    QString Names() {
        return Archive(QStringLiteral("names.zip"),
                       {{QStringLiteral("index.json"),
                         Q(uR"({"title":"名前 · Test","revision":"t-1","format":3,
                               "furoshikiScope":["test-001","TEST-002"],"furoshikiTitle":"test"})")},
                        {QStringLiteral("term_bank_1.json"),
                         Q(uR"([["マリアさん","","名前","",25,["マリア"],1,""],
                ["マリア","","名前","",27,["マリア","Also: 姫"],1,""],
                ["名","めい","名前","",20,["名（めい）"],2,""]])")}});
    }

    /// A monolingual-style dictionary: no word classes at all.
    QString Mono() {
        return Archive(QStringLiteral("mono.zip"),
                       {{QStringLiteral("index.json"),
                         Q(uR"({"title":"Mono","revision":"1","format":3})")},
                        {QStringLiteral("term_bank_1.json"),
                         Q(uR"([["食べる","たべる","","",0,["食物を口に入れる。"],0,""],
                ["た","","","",0,["助動詞。"],0,""]])")}});
    }
};

QStringList Expressions(const QList<LookupResult>& results) {
    QStringList out;
    for (const LookupResult& result : results) {
        out.append(result.expression);
    }
    return out;
}

QStringList DictionariesOf(const LookupResult& result) {
    QStringList out;
    for (const TermEntry& entry : result.entries) {
        out.append(entry.dictionary);
    }
    return out;
}

QStringList Titles(DictionaryDatabase& db) {
    QStringList out;
    for (const DictionaryInfo& info : db.Dictionaries()) {
        out.append(info.title);
    }
    return out;
}

} // namespace

TEST_CASE("Dictionary: terms are imported and progress reported", "[reader][dictionary]") {
    Fixture f;
    QList<std::pair<int, int>> steps;
    const auto result = f.importer.Import(
        f.Main(), [&steps](int done, int total, const QString&) { steps.append({done, total}); });
    REQUIRE(result.ok);
    REQUIRE(result.title == QStringLiteral("Test Dict"));
    REQUIRE(result.terms == 10);
    REQUIRE(result.metas == 0);
    REQUIRE(steps == QList<std::pair<int, int>>{{0, 1}, {1, 1}});
    const QList<DictionaryInfo> all = f.db.Dictionaries();
    REQUIRE(all.size() == 1);
    REQUIRE(all.first().title == QStringLiteral("Test Dict"));
    REQUIRE(all.first().revision == QStringLiteral("r1"));
    REQUIRE(all.first().term_count == 10);
    REQUIRE(all.first().enabled);
}

TEST_CASE("Dictionary: an app's own dictionaries are taken into the shared file once", "[reader][dictionary]") {
    Fixture f;
    // The app's own file from before the apps shared one: two dictionaries, one switched off.
    const QString own = f.folder.filePath(QStringLiteral("own.db"));
    {
        DictionaryDatabase app{own};
        DictionaryImporter importer{app};
        REQUIRE(importer.Import(f.Main()).ok);
        REQUIRE(importer.Import(f.FrequencyArchive()).ok);
        app.SetEnabled(app.Dictionaries().last().id, false);
    }
    // The shared file has the first already, imported in another app.
    const QString shared = f.folder.filePath(QStringLiteral("shared.db"));
    DictionaryDatabase db{shared};
    DictionaryImporter importer{db};
    REQUIRE(importer.Import(f.Main()).ok);
    REQUIRE(db.TakeFrom(own) == 1);
    const QList<DictionaryInfo> all = db.Dictionaries();
    REQUIRE(all.size() == 2);
    REQUIRE(all.at(0).title == QStringLiteral("Test Dict"));
    REQUIRE_FALSE(all.at(1).enabled);
    REQUIRE(all.at(1).meta_count > 0);
    // What came is there to look up once switched on: its rows came along.
    REQUIRE(db.FindMeta({Q(u"食べる")}).isEmpty());
    db.SetEnabled(all.at(1).id, true);
    REQUIRE_FALSE(db.FindMeta({Q(u"食べる")}).isEmpty());
    // A second time nothing comes, and a file that is not there brings nothing.
    REQUIRE(db.TakeFrom(own) == 0);
    REQUIRE(db.TakeFrom(f.folder.filePath(QStringLiteral("none.db"))) == 0);
    REQUIRE(db.Dictionaries().size() == 2);
}

TEST_CASE("Dictionary: duplicates and broken archives are refused", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    const auto again = f.importer.Import(f.Main());
    REQUIRE_FALSE(again.ok);
    REQUIRE(again.error.contains(QStringLiteral("already installed")));
    REQUIRE_FALSE(f.importer
                      .Import(f.Archive(QStringLiteral("empty.zip"),
                                        {{QStringLiteral("readme.txt"), QStringLiteral("hello")}}))
                      .ok);
    REQUIRE_FALSE(f.importer
                      .Import(f.Archive(QStringLiteral("noterms.zip"),
                                        {{QStringLiteral("index.json"),
                                          Q(uR"({"title":"X","format":3})")}}))
                      .ok);
    // A bank that breaks half way leaves nothing behind.
    REQUIRE_FALSE(
        f.importer
            .Import(f.Archive(QStringLiteral("broken.zip"),
                              {{QStringLiteral("index.json"), Q(uR"({"title":"Broken","format":3})")},
                               {QStringLiteral("term_bank_1.json"),
                                Q(uR"([["良い","よい","","adj-i",1,["good"],1,""],["oops)")}}))
            .ok);
    REQUIRE_FALSE(f.importer.Import(f.folder.filePath(QStringLiteral("missing.zip"))).ok);
    REQUIRE(Titles(f.db) == QStringList{QStringLiteral("Test Dict")});
    REQUIRE(f.lookup.Lookup(Q(u"良い")).isEmpty());
}

TEST_CASE("Dictionary engine: one imported again learns where its updates are", "[reader][dictionary]") {
#ifdef READER_DICT_ENGINE
    // Imported before update addresses were kept: a file without them stands in for it. Imported
    // again, it is refused as installed and keeps everything, but now knows its addresses, also
    // when the library is opened again.
    Fixture f;
    const QString bank = Q(uR"([["良い","よい","","adj-i",1,["good"],1,""]])");
    const std::string folder = f.folder.filePath(QStringLiteral("update-library")).toStdString();
    const QString old_zip = f.Archive(QStringLiteral("old.zip"), {{QStringLiteral("index.json"), Q(uR"({"title":"Upd","format":3,"revision":"r1"})")},
                                                                {QStringLiteral("term_bank_1.json"), bank}});
    const QString new_zip = f.Archive(
        QStringLiteral("new.zip"),
        {{QStringLiteral("index.json"),
          Q(uR"({"title":"Upd","format":3,"revision":"r1","isUpdatable":true,"indexUrl":"https://example.org/index.json","downloadUrl":"https://example.org/upd.zip"})")},
         {QStringLiteral("term_bank_1.json"), bank}});
    {
        Dict::Library library(folder);
        REQUIRE(library.Import(old_zip.toStdString()).ok);
        REQUIRE(library.Dictionaries().front().index_url.empty());
        const Dict::ImportResult again = library.Import(new_zip.toStdString());
        REQUIRE_FALSE(again.ok);
        REQUIRE(again.already_there);
        REQUIRE(again.update_address_added);
        REQUIRE(library.Dictionaries().size() == 1);
        REQUIRE(library.Dictionaries().front().index_url == "https://example.org/index.json");
        REQUIRE(library.Dictionaries().front().download_url == "https://example.org/upd.zip");
        REQUIRE_FALSE(library.Import(new_zip.toStdString()).update_address_added); // once
    }
    Dict::Library reopened(folder);
    REQUIRE(reopened.Dictionaries().front().index_url == "https://example.org/index.json");
    REQUIRE(reopened.Dictionaries().front().download_url == "https://example.org/upd.zip");
    REQUIRE_FALSE(reopened.FindTerms({"良い"}).empty());

    // DictionaryImporter::Result must propagate update_address_added so the desktop UI can report it.
    {
        const QString importer_folder = f.folder.filePath(QStringLiteral("importer-update-link"));
        DictionaryDatabase engine_db(QStringLiteral("engine:") + importer_folder);
        DictionaryImporter engine_importer(engine_db);
        REQUIRE(engine_importer.Import(old_zip).ok);
        const DictionaryImporter::Result reimported = engine_importer.Import(new_zip);
        REQUIRE_FALSE(reimported.ok);
        REQUIRE(reimported.already_there);
        REQUIRE(reimported.update_address_added);
        const DictionaryImporter::Result third = engine_importer.Import(new_zip);
        REQUIRE_FALSE(third.ok);
        REQUIRE(third.already_there);
        REQUIRE_FALSE(third.update_address_added);
    }

    // An older info.json without the keys whose description mentions "downloadUrl" / "indexUrl",
    // or one with compact spacing ("indexUrl":""), must still write valid JSON with both URLs.
    const std::string edge_folder = f.folder.filePath(QStringLiteral("update-edge-library")).toStdString();
    const QString tricky_title = Q(uR"(辞書 "indexUrl" & "downloadUrl")");
    const QString old_tricky = f.Archive(
        QStringLiteral("old_tricky.zip"),
        {{QStringLiteral("index.json"),
          Q(uR"({"title":"辞書 \"indexUrl\" & \"downloadUrl\"","format":3,"revision":"r1","description":"downloadUrl"})")},
         {QStringLiteral("term_bank_1.json"), bank}});
    const QString new_tricky = f.Archive(
        QStringLiteral("new_tricky.zip"),
        {{QStringLiteral("index.json"),
          Q(uR"({"title":"辞書 \"indexUrl\" & \"downloadUrl\"","format":3,"revision":"r1","isUpdatable":true,"indexUrl":"https://example.org/t.json","downloadUrl":"https://example.org/t.zip"})")},
         {QStringLiteral("term_bank_1.json"), bank}});
    {
        Dict::Library library(edge_folder);
        REQUIRE(library.Import(old_tricky.toStdString()).ok);
        // Strip indexUrl/downloadUrl from info.json to mimic a pre-0.7.0 import (0.6.1 wrote neither key).
        const QString info_path = QString::fromStdString(edge_folder) + QLatin1Char('/') +
                                  QString::fromStdString(library.Dictionaries().front().folder) +
                                  QStringLiteral("/info.json");
        QFile file(info_path);
        REQUIRE(file.open(QIODevice::ReadOnly));
        QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        obj.remove(QStringLiteral("indexUrl"));
        obj.remove(QStringLiteral("downloadUrl"));
        REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        file.close();

        Dict::Library watcher(edge_folder);
        REQUIRE(watcher.Dictionaries().front().index_url.empty());
        const Dict::ImportResult again = library.Import(new_tricky.toStdString());
        REQUIRE(again.already_there);
        REQUIRE(again.update_address_added);
        REQUIRE(watcher.Dictionaries().front().index_url == "https://example.org/t.json");
        REQUIRE(watcher.Dictionaries().front().download_url == "https://example.org/t.zip");
    }
    Dict::Library edge_reopened(edge_folder);
    REQUIRE(edge_reopened.Dictionaries().front().title == tricky_title.toStdString());
    REQUIRE(edge_reopened.Dictionaries().front().index_url == "https://example.org/t.json");
    REQUIRE(edge_reopened.Dictionaries().front().download_url == "https://example.org/t.zip");
#else
    SKIP("the dictionary engine is not built");
#endif
}

TEST_CASE("Dictionary: a cancelled import leaves the database unchanged", "[reader][dictionary]") {
    Fixture f;
    const auto result = f.importer.Import(f.Main(), {}, [] { return false; });
    REQUIRE_FALSE(result.ok);
    REQUIRE(f.db.Dictionaries().isEmpty());
}

TEST_CASE("Dictionary: inflected words are found, with why", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    const auto past = f.lookup.Lookup(Q(u"食べた。それから"));
    REQUIRE_FALSE(past.isEmpty());
    REQUIRE(past.at(0).expression == Q(u"食べる"));
    REQUIRE(past.at(0).reading == Q(u"たべる"));
    REQUIRE(past.at(0).matched_text == Q(u"食べた"));
    REQUIRE(past.at(0).reasons == QStringList{QStringLiteral("past")});
    const auto progressive = f.lookup.Lookup(Q(u"読んでいる"));
    REQUIRE(progressive.at(0).expression == Q(u"読む"));
    REQUIRE(progressive.at(0).matched_text == Q(u"読んでいる"));
    REQUIRE(progressive.at(0).reasons ==
            QStringList{QStringLiteral("progressive or perfect"), QStringLiteral("-te")});
    const auto imperative = f.lookup.Lookup(Q(u"名乗れ"));
    REQUIRE(Expressions(imperative) == QStringList{Q(u"名乗る"), Q(u"名")});
    REQUIRE(imperative.at(0).matched_text == Q(u"名乗れ"));
    REQUIRE(imperative.at(1).matched_text == Q(u"名"));
}

TEST_CASE("Dictionary: the longest match comes first", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    const auto results = f.lookup.Lookup(Q(u"食べ物を買う"));
    REQUIRE(results.at(0).expression == Q(u"食べ物"));
    // The shorter reading of the same text is still offered after it.
    REQUIRE(std::any_of(results.begin(), results.end(), [](const LookupResult& r) {
        return r.expression == Q(u"食べる") && r.matched_text == Q(u"食べ");
    }));
}

TEST_CASE("Dictionary: a choice's answer is found by itself, a wrapped word whole", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Archive(QStringLiteral("answers.zip"),
                {{QStringLiteral("index.json"), Q(uR"({"title":"Answers","revision":"1","format":3})")},
                 {QStringLiteral("term_bank_1.json"), Q(uR"([
                    ["はい","","int","",5,["yes"],1,""],
                    ["廃位","はいい","n","",5,["dethronement"],2,""],
                    ["住","じゅう","n","",5,["dwelling"],3,""],
                    ["住宅","じゅうたく","n","",5,["housing"],4,""]])")}})).ok);
    TextLine line;
    line.channel = ChannelChoice();
    line.text = Q(u"はい\nいいえ");
    REQUIRE(Expressions(f.lookup.Lookup(ScanText::ForLookup(line, 0, {}).text)) == QStringList{Q(u"はい")});
    line.channel = ChannelDialogue();
    line.text = Q(u"住\n宅が増えてくる。");
    REQUIRE(f.lookup.Lookup(ScanText::ForLookup(line, 0, {}).text).at(0).expression == Q(u"住宅"));
}

TEST_CASE("Dictionary: kana matches by reading, katakana as written", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    const auto by_reading = f.lookup.Lookup(Q(u"たかくない"));
    REQUIRE(by_reading.at(0).expression == Q(u"高い"));
    REQUIRE(by_reading.at(0).matched_text == Q(u"たかくない"));
    // Two words share the reading かう: both are offered, the higher score first.
    REQUIRE(Expressions(f.lookup.Lookup(Q(u"かった"))) == QStringList{Q(u"買う"), Q(u"飼う")});
    REQUIRE(f.lookup.Lookup(Q(u"マリアだ")).at(0).expression == Q(u"マリア"));
    REQUIRE(f.lookup.Lookup(Q(u"マリアだ")).at(0).DisplayReading().isEmpty());
    REQUIRE(f.lookup.Lookup(Q(u"これは")).at(0).expression == Q(u"これ"));
}

TEST_CASE("Dictionary: other spellings of a word are found", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    const auto first = [&f](const char16_t* text) { return f.lookup.Lookup(Q(text)).value(0); };
    // Drawn out for emphasis.
    REQUIRE(first(u"たかーい！").expression == Q(u"高い"));
    REQUIRE(first(u"たかーい！").matched_text == Q(u"たかーい"));
    REQUIRE(first(u"タカーーイ").expression == Q(u"高い"));
    REQUIRE(first(u"たかいぃ").matched_text == Q(u"たかいぃ"));
    // Old kanji and old kana.
    REQUIRE(first(u"讀んだ").expression == Q(u"読む"));
    REQUIRE(first(u"讀んだ").matched_text == Q(u"讀んだ"));
    REQUIRE(first(u"買ふ").expression == Q(u"買う"));
    REQUIRE(first(u"買ひます").expression == Q(u"買う"));
    REQUIRE(first(u"買はず").expression == Q(u"買う"));
    // Half-width kana.
    REQUIRE(first(u"ﾏﾘｱだ").expression == Q(u"マリア"));
    REQUIRE(first(u"ﾀﾍﾞﾙ").expression == Q(u"食べる"));
    // Spoken forms, through the same search.
    REQUIRE(first(u"買うて").expression == Q(u"買う"));
    REQUIRE(first(u"たけえ").expression == Q(u"高い"));
    REQUIRE(first(u"高え").expression == Q(u"高い"));
    REQUIRE(first(u"読みゃ").expression == Q(u"読む"));
}

TEST_CASE("Dictionary: a long vowel mark alone is nobody's reading", "[reader][dictionary]") {
    // Encyclopedias give thousands of articles the reading "ー": a hover on ー in a word read
    // them all, and none is the word under the pointer.
    Fixture f;
    REQUIRE(f.importer
                .Import(f.Archive(QStringLiteral("marks.zip"),
                                  {{QStringLiteral("index.json"), Q(uR"({"title":"Marks","revision":"1","format":3})")},
                                   {QStringLiteral("term_bank_1.json"),
                                    Q(uR"([["伸ばし棒","ー","n","",5,["an article"],1,""],
                ["中黒","・","n","",5,["another article"],2,""],
                ["ー","","n","",1,["long vowel mark"],3,""],
                ["ラーメン","","n","",9,["ramen"],4,""]])")}}))
                .ok);
    REQUIRE(Expressions(f.lookup.Lookup(Q(u"ーメン"))) == QStringList{Q(u"ー")});
    REQUIRE(f.lookup.Lookup(Q(u"・メン")).isEmpty());
    REQUIRE(f.lookup.Lookup(Q(u"ラーメン")).at(0).expression == Q(u"ラーメン"));
}

TEST_CASE("Dictionary: a line is divided into its likeliest words", "[reader][dictionary]") {
    // The cases both apps' tests run: shared/testdata/word_split.json.
    const QJsonArray cases = TestData("word_split")[QStringLiteral("cases")].toArray();
    REQUIRE(!cases.isEmpty());
    for (const QJsonValue& each : cases) {
        const std::u16string text = each[QStringLiteral("text")].toString().toStdU16String();
        std::list<std::u16string> names; // what the matches refer to
        std::vector<ReaderLookup::SplitMatch> matches;
        for (const QJsonValue& term : each[QStringLiteral("terms")].toArray()) {
            const std::u16string& expression = names.emplace_back(term[0].toString().toStdU16String());
            const std::u16string& reading = names.emplace_back(term[1].toString().toStdU16String());
            for (const std::u16string& shown : expression == reading ? std::vector{expression} : std::vector{expression, reading}) {
                for (std::size_t at = text.find(shown); at != std::u16string::npos; at = text.find(shown, at + 1)) {
                    matches.push_back({static_cast<int>(at), static_cast<int>(shown.size()), expression, reading,
                                       term[3].toInteger(), term[4].toInteger(), term[5].toInt(), term[2].toInt() > 0, false});
                }
            }
        }
        std::vector<bool> readable;
        for (const char16_t unit : text) {
            readable.push_back(QChar(unit).isLetterOrNumber() || QChar(unit).isSurrogate());
        }
        QStringList words;
        const ReaderLookup::Tokenizer* tokenizer = ReaderLookup::Tokenizer::BuiltIn();
        REQUIRE(tokenizer != nullptr);
        const bool grammar = each[QStringLiteral("grammar")].toBool();
        for (const ReaderLookup::SplitSpan& span : ReaderLookup::SplitWords(
                 text, matches, readable, 0, grammar ? tokenizer->Read(text) : std::vector<ReaderLookup::Token>{})) {
            words.append(QString::fromStdU16String(text.substr(span.first, span.last - span.first + 1)));
        }
        CAPTURE(each[QStringLiteral("what")].toString().toStdString(), words.join(u'|').toStdString());
        REQUIRE(words == each[QStringLiteral("words")].toVariant().toStringList());
    }
}

TEST_CASE("Dictionary: a popup lists the words that fit the line first", "[reader][dictionary]") {
    // The cases both apps' tests run: `popups` in shared/testdata/word_split.json.
    const QJsonArray cases = TestData("word_split")[QStringLiteral("popups")].toArray();
    REQUIRE(!cases.isEmpty());
    for (const QJsonValue& each : cases) {
        const std::u16string text = each[QStringLiteral("text")].toString().toStdU16String();
        const int at = each[QStringLiteral("at")].toInt();
        std::list<std::u16string> names;
        std::vector<ReaderLookup::SplitMatch> matches;
        for (const QJsonValue& term : each[QStringLiteral("terms")].toArray()) {
            const std::u16string& expression = names.emplace_back(term[0].toString().toStdU16String());
            const std::u16string& reading = names.emplace_back(term[1].toString().toStdU16String());
            const std::size_t length = text.compare(at, expression.size(), expression) == 0 ? expression.size() : reading.size();
            matches.push_back({at, static_cast<int>(length), expression, reading, term[3].toInteger(), term[4].toInteger(), term[5].toInt(),
                               term[2].toInt() > 0, each[QStringLiteral("scoped")].toArray().contains(term[0])});
        }
        QStringList words;
        for (const int index : ReaderLookup::OrderMatches(text, matches, ReaderLookup::Tokenizer::BuiltIn()->Read(text))) {
            words.append(QString::fromUtf16(matches[index].expression.data(), matches[index].expression.size()));
        }
        CAPTURE(each[QStringLiteral("what")].toString().toStdString(), words.join(u'|').toStdString());
        REQUIRE(words == each[QStringLiteral("words")].toVariant().toStringList());
    }
}

TEST_CASE("Tokenizer: short words with their dictionary forms", "[reader][dictionary]") {
    const ReaderLookup::Tokenizer* tokenizer = ReaderLookup::Tokenizer::BuiltIn();
    REQUIRE(tokenizer != nullptr);
    const auto read = [&](const char16_t* line) {
        QStringList out;
        for (const ReaderLookup::Token& token : tokenizer->Read(line)) {
            out.append(QStringLiteral("%1+%2 %3/%4/%5/%6%7")
                           .arg(token.first).arg(token.length)
                           .arg(QString::fromStdU16String(token.shown), QString::fromStdU16String(token.base),
                                QString::fromStdU16String(token.lemma), QString::fromStdU16String(token.reading),
                                token.known ? QString() : QStringLiteral("?")));
        }
        return out;
    };
    // いた after a verb is 居る; a line break and a space are passed over.
    REQUIRE(read(u"住ん\nでいた 板") == QStringList{Q(u"0+2 住ん/住む//すむ"), Q(u"3+1 で/で/て/"), Q(u"4+1 い/いる/居る/"),
                                                    Q(u"5+1 た/た//"), Q(u"7+1 板/板//いた")});
    REQUIRE(read(u"住\n宅") == QStringList{Q(u"0+3 住宅/住宅//じゅうたく")});
    // What the model has no word for: a run of one kind, and a pair of units whole.
    REQUIRE(read(u"Furoshikiで𠮷") == QStringList{Q(u"0+9 Furoshiki/Furoshiki//?"), Q(u"9+1 で/で//"), Q(u"10+2 𠮷/𠮷//?")});
    REQUIRE(read(u"").isEmpty());
    REQUIRE(read(u" \n").isEmpty());
    // Data that is no model, or is cut short, is refused.
    alignas(8) const char other[256] = "FWORDS1";
    REQUIRE(ReaderLookup::Tokenizer::Open(other, sizeof(other)) == nullptr);
    REQUIRE(ReaderLookup::Tokenizer::Open(other, 8) == nullptr);
    REQUIRE(ReaderLookup::Tokenizer::Open(nullptr, 0) == nullptr);
}

TEST_CASE("Dictionary: the words of a line, each with its entry", "[reader][dictionary]") {
    Fixture f;
    const auto term = [](const char16_t* expression, const char16_t* reading, const char16_t* rules) {
        return QStringLiteral(R"(["%1","%2","","%3",1,["%1"],1,""])")
            .arg(QString::fromUtf16(expression), QString::fromUtf16(reading), QString::fromUtf16(rules));
    };
    const QStringList terms{term(u"異花", u"ことはな", u""), term(u"事", u"こと", u""), term(u"は", u"は", u""),
                            term(u"なかなか", u"なかなか", u""), term(u"かな", u"かな", u""), term(u"に", u"に", u""),
                            term(u"難しい", u"むずかしい", u"adj-i"), term(u"住宅", u"じゅうたく", u""),
                            term(u"受ける", u"うける", u"v1"), term(u"など", u"など", u""), term(u"土", u"ど", u"")};
    REQUIRE(f.importer
                .Import(f.Archive(QStringLiteral("line.zip"),
                                  {{QStringLiteral("index.json"), QStringLiteral(R"({"title":"Line","revision":"1","format":3})")},
                                   {QStringLiteral("term_bank_1.json"), u'[' + terms.join(u',') + u']'}}))
                .ok);
    const QString text = Q(u"「ことはなかなかに難しかった住\n宅」");
    const auto words = [&](int from) {
        QStringList out;
        for (const LineWord& word : f.lookup.LineWords(text, from)) {
            out.append(text.mid(word.first, word.last - word.first + 1) + u'=' + word.head.expression);
            REQUIRE((word.head.entries.isEmpty() || word.head.entries.first().glossary_json.contains(word.head.expression)));
        }
        return out;
    };
    const QStringList all{Q(u"こと=事"), Q(u"は=は"), Q(u"なかなか=なかなか"), Q(u"に=に"), Q(u"難しかった=難しい"), Q(u"住\n宅=住宅")};
    REQUIRE(words(0) == all);
    // From a place in the line on, as after a word made shorter by hand.
    REQUIRE(words(static_cast<int>(text.indexOf(Q(u"なかなか")))) == all.mid(2));
    // A lookup finds 受ける here as 受けるな only; the line has it as 受ける too.
    QStringList shorter;
    for (const LineWord& word : f.lookup.LineWords(Q(u"受けるなど"))) {
        shorter.append(QString::number(word.first) + u'=' + word.head.expression);
    }
    REQUIRE(shorter == QStringList{Q(u"0=受ける"), Q(u"3=など")});
    // The same for a popup, whose definitions are read; a length chosen by hand comes first.
    const auto popup = [&](const QString& line_text, int offset, int longest = 0) {
        TextLine line;
        line.text = line_text;
        QStringList out;
        for (const LookupResult& result : f.lookup.LookupInLine(line, offset, ScanText::ForLookup(line, offset, {}, longest), longest)) {
            REQUIRE(result.entries.first().glossary_json.contains(result.expression));
            out.append(result.matched_text + u'=' + result.expression);
        }
        return out;
    };
    REQUIRE(popup(Q(u"受けるなど"), 0) == QStringList{Q(u"受ける=受ける"), Q(u"受けるな=受ける")});
    REQUIRE(popup(Q(u"受けるなど"), 0, 4).first() == Q(u"受けるな=受ける"));
    REQUIRE(popup(Q(u"。"), 0).isEmpty());
    // Kana in the middle of a word are looked up from its beginning; a kanji from itself.
    const auto begins = [](const QString& line_text, const QString& at) {
        TextLine line;
        line.text = line_text;
        return line_text.mid(DictionaryLookup::WordStart(line, static_cast<int>(line_text.indexOf(at))));
    };
    REQUIRE(begins(Q(u"ご注目ください。"), Q(u"ださい")) == Q(u"ください。"));
    REQUIRE(begins(Q(u"でございます。"), Q(u"ざいます")) == Q(u"ございます。"));
    REQUIRE(begins(Q(u"本などを読む"), Q(u"どを")) == Q(u"などを読む"));
    REQUIRE(begins(Q(u"ご注目ください。"), Q(u"目く")) == Q(u"目ください。"));
    REQUIRE(begins(Q(u"。"), Q(u"。")) == Q(u"。"));
}

TEST_CASE("Dictionary: a change to the dictionaries is counted", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    // A change to the dictionaries is counted: what was kept of a hover is not used after it.
    const quint64 before = f.db.Changes();
    REQUIRE(f.importer.Import(f.Names()).ok);
    REQUIRE(f.db.Changes() != before);
    // Also one moved or switched off: the popup's order and what a card gets follow it.
    QList<qint64> ids;
    for (const DictionaryInfo& info : f.db.Dictionaries()) {
        ids.prepend(info.id);
    }
    const quint64 imported = f.db.Changes();
    f.db.SetOrder(ids);
    const quint64 moved = f.db.Changes();
    REQUIRE(moved != imported);
    f.db.SetEnabled(ids.first(), false);
    REQUIRE(f.db.Changes() != moved);
}

TEST_CASE("Dictionary: the scan stops at punctuation", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    REQUIRE(f.lookup.Lookup(QString()).isEmpty());
    REQUIRE(f.lookup.Lookup(Q(u"、食べる")).isEmpty());
    REQUIRE(f.lookup.Lookup(Q(u"…")).isEmpty());
    // 食べる。読む: the scan must not run across the full stop.
    REQUIRE(f.lookup.Lookup(Q(u"食べる。読む")).at(0).matched_text == Q(u"食べる"));
}

TEST_CASE("Dictionary: word classes rule out false deinflections", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    // 名た would be a "past" of an ichidan 名る; 名 is a noun, so only the plain 名 matches.
    const auto results = f.lookup.Lookup(Q(u"名た"));
    REQUIRE(Expressions(results) == QStringList{Q(u"名")});
    REQUIRE(results.at(0).matched_text == Q(u"名"));
    REQUIRE(results.at(0).reasons.isEmpty());
}

TEST_CASE("Dictionary: one without word classes joins confirmed headwords",
          "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    REQUIRE(f.importer.Import(f.Mono()).ok);
    const auto results = f.lookup.Lookup(Q(u"食べた"));
    REQUIRE(results.at(0).expression == Q(u"食べる"));
    REQUIRE(DictionariesOf(results.at(0)) ==
            QStringList{QStringLiteral("Test Dict"), QStringLiteral("Mono")});
    // On its own, the class-less dictionary cannot confirm an inflection...
    for (const DictionaryInfo& info : f.db.Dictionaries()) {
        if (info.title == QStringLiteral("Test Dict")) {
            f.db.SetEnabled(info.id, false);
        }
    }
    const auto alone = f.lookup.Lookup(Q(u"食べた"));
    REQUIRE(std::none_of(alone.begin(), alone.end(),
                         [](const LookupResult& r) { return r.expression == Q(u"食べる"); }));
    // ...but still matches what is written.
    REQUIRE(f.lookup.Lookup(Q(u"食べる")).at(0).expression == Q(u"食べる"));
}

TEST_CASE("Dictionary: frequencies and pitch are those of the right reading",
          "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    const auto imported = f.importer.Import(f.FrequencyArchive());
    REQUIRE(imported.ok);
    REQUIRE(imported.metas == 5);
    const LookupResult yomu = f.lookup.Lookup(Q(u"読む")).at(0);
    REQUIRE(yomu.frequencies.size() == 1);
    REQUIRE(yomu.frequencies.at(0).dictionary == QStringLiteral("Freq"));
    REQUIRE(yomu.frequencies.at(0).display == Q(u"800㋕"));
    REQUIRE(yomu.frequencies.at(0).value == 800.0);
    REQUIRE(yomu.frequencies.at(0).rank_based);
    REQUIRE(yomu.pitches.size() == 1);
    REQUIRE(yomu.pitches.at(0).positions == QList<int>{1, 0});
    const LookupResult taberu = f.lookup.Lookup(Q(u"食べる")).at(0);
    REQUIRE(taberu.frequencies.size() == 1);
    REQUIRE(taberu.frequencies.at(0).display == QStringLiteral("1500"));
    REQUIRE(taberu.frequencies.at(0).value == 1500.0);
    REQUIRE(taberu.pitches.isEmpty());
    const LookupResult kau = f.lookup.Lookup(Q(u"買う")).at(0);
    REQUIRE(kau.frequencies.size() == 1);
    REQUIRE(kau.frequencies.at(0).display == QStringLiteral("rank 200"));
    REQUIRE_FALSE(kau.frequencies.at(0).value.has_value());
    REQUIRE(DictionaryLookup::HarmonicRank(taberu.frequencies) == 1500);
    REQUIRE_FALSE(DictionaryLookup::HarmonicRank(kau.frequencies).has_value());
    REQUIRE(DictionaryLookup::HarmonicRank(
                {Frequency{QStringLiteral("a"), QStringLiteral("800"), 800.0, true},
                 Frequency{QStringLiteral("b"), QStringLiteral("1500"), 1500.0, true}}) == 1043);
    // The rank the popup shows: one list's smallest figure (it ranks the word once per reading),
    // then the mean across lists. Averaging every figure would give 467 and pass a limit of 250.
    const QList<Frequency> basho{Frequency{QStringLiteral("JPDB"), QStringLiteral("242"), 242.0, true},
                                 Frequency{QStringLiteral("JPDB"), QStringLiteral("6500"), 6500.0, true}};
    REQUIRE(DictionaryLookup::HarmonicRank(basho) == 467);
    REQUIRE(DictionaryLookup::ShownRank(basho) == 242);
    REQUIRE(DictionaryLookup::ShownRank(
                {Frequency{QStringLiteral("a"), QStringLiteral("800"), 800.0, true},
                 Frequency{QStringLiteral("a"), QStringLiteral("9000"), 9000.0, true},
                 Frequency{QStringLiteral("b"), QStringLiteral("1500"), 1500.0, true},
                 Frequency{QStringLiteral("c"), QStringLiteral("high"), std::nullopt, false}}) == 1043);
    REQUIRE_FALSE(DictionaryLookup::ShownRank(kau.frequencies).has_value());
}

TEST_CASE("Dictionary: a frequency list may write its numbers as text", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    REQUIRE(f.importer.Import(f.Archive(QStringLiteral("text-numbers.zip"),
                                        {{QStringLiteral("index.json"),
                                          Q(uR"({"title":"Texts","revision":"1","format":3,"frequencyMode":"rank-based"})")},
                                         {QStringLiteral("term_meta_bank_1.json"), Q(uR"([["食べる","freq",{"value":"150"}]])")}})).ok);
    const LookupResult taberu = f.lookup.Lookup(Q(u"食べる")).at(0);
    REQUIRE(taberu.frequencies.size() == 1);
    REQUIRE(taberu.frequencies.at(0).display == QStringLiteral("150"));
    REQUIRE(taberu.frequencies.at(0).value == 150.0);
}

TEST_CASE("Dictionary: of two words of the same length, the more common comes first",
          "[reader][dictionary]") {
    Fixture f;
    // こんにち is listed first and scored the same: the dictionary alone would put it first.
    REQUIRE(f.importer.Import(f.Archive(
                QStringLiteral("today.zip"),
                {{QStringLiteral("index.json"), Q(uR"({"title":"Today","revision":"1","format":3})")},
                 {QStringLiteral("term_bank_1.json"),
                  Q(uR"([["今日","こんじつ","n","",10,["this day"],0,""],
                ["今日","こんにち","n","",10,["these days"],1,""],
                ["今日","きょう","n","",10,["today"],2,""],
                ["今日は","こんにちは","int","",10,["hello"],3,""]])")}}))
                .ok);
    const auto readings = [&f](const QString& text) {
        QStringList out;
        for (const LookupResult& result : f.lookup.Lookup(text)) {
            out.append(result.reading);
        }
        return out;
    };
    const QStringList unsorted = readings(Q(u"今日"));
    REQUIRE(unsorted.indexOf(Q(u"こんにち")) < unsorted.indexOf(Q(u"きょう")));

    REQUIRE(f.importer.Import(f.Archive(
                QStringLiteral("today-freq.zip"),
                {{QStringLiteral("index.json"),
                  Q(uR"({"title":"Today Freq","revision":"1","format":3,"frequencyMode":"rank-based"})")},
                 {QStringLiteral("term_meta_bank_1.json"),
                  Q(uR"([["今日","freq",{"reading":"きょう","frequency":120}],
                ["今日","freq",{"reading":"こんにち","frequency":9000}]])")}}))
                .ok);
    // The more common first; one no frequency dictionary lists (こんじつ) after those it lists.
    REQUIRE(readings(Q(u"今日")) == QStringList{Q(u"きょう"), Q(u"こんにち"), Q(u"こんじつ")});
    // The longer match still comes first, whatever its frequency.
    REQUIRE(readings(Q(u"今日は")).first() == Q(u"こんにちは"));

    f.lookup.sort_by_frequency = false;
    REQUIRE(readings(Q(u"今日")) == unsorted);
}

TEST_CASE("Dictionary: a reading that a frequency list leaves out does not come forward",
          "[reader][dictionary]") {
    int ran = 0;
    for (const QJsonValue& value : TestData("reading_order").value(QStringLiteral("groups")).toArray()) {
        const QJsonObject group = value.toObject();
        const auto json = [](const QJsonArray& rows) {
            return QString::fromUtf8(QJsonDocument(rows).toJson(QJsonDocument::Compact));
        };
        Fixture f;
        QJsonArray terms;
        for (const QJsonValue& term : group.value(QStringLiteral("terms")).toArray()) {
            terms.append(QJsonArray{term[0], term[1], QStringLiteral("n"), QString(), 10,
                                    QJsonArray{QStringLiteral("meaning")}, terms.size() + 1, QString()});
        }
        REQUIRE(f.importer.Import(f.Archive(QStringLiteral("words.zip"),
                                            {{QStringLiteral("index.json"), Q(uR"({"title":"Words","revision":"1","format":3})")},
                                             {QStringLiteral("term_bank_1.json"), json(terms)}}))
                    .ok);
        for (const QJsonValue& list : group.value(QStringLiteral("lists")).toArray()) {
            QJsonArray rows;
            for (const QJsonValue& row : list[QStringLiteral("rows")].toArray()) {
                rows.append(QJsonArray{row[0], QStringLiteral("freq"), row[1]});
            }
            REQUIRE(f.importer.Import(f.Archive(QStringLiteral("list.zip"),
                                                {{QStringLiteral("index.json"),
                                                  Q(uR"({"title":"%1","revision":"1","format":3,"frequencyMode":"rank-based"})")
                                                      .arg(list[QStringLiteral("title")].toString())},
                                                 {QStringLiteral("term_meta_bank_1.json"), json(rows)}}))
                        .ok);
        }
        for (const QJsonValue& one : group.value(QStringLiteral("cases")).toArray()) {
            QStringList want, got;
            for (const QJsonValue& headword : one[1].toArray()) {
                want.append(headword[0].toString() + u' ' + headword[1].toString());
            }
            for (const LookupResult& result : f.lookup.Lookup(one[0].toString())) {
                got.append(result.expression + u' ' + result.reading);
            }
            INFO(group.value(QStringLiteral("what")).toString().toStdString()
                 << ": " << one[0].toString().toStdString() << " gave " << got.join(QStringLiteral(", ")).toStdString());
            CHECK(got.mid(0, want.size()) == want);
            ++ran;
        }
    }
    REQUIRE(ran >= 7);
}

TEST_CASE("Dictionary: order, enabling and deletion are respected", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    REQUIRE(f.importer.Import(f.Mono()).ok);
    const QList<DictionaryInfo> both = f.db.Dictionaries();
    const DictionaryInfo main = both.at(0);
    const DictionaryInfo mono = both.at(1);
    f.db.SetOrder({mono.id, main.id});
    REQUIRE(Titles(f.db) == QStringList{QStringLiteral("Mono"), QStringLiteral("Test Dict")});
    REQUIRE(DictionariesOf(f.lookup.Lookup(Q(u"食べる")).at(0)) ==
            QStringList{QStringLiteral("Mono"), QStringLiteral("Test Dict")});
    f.db.SetEnabled(mono.id, false);
    REQUIRE(DictionariesOf(f.lookup.Lookup(Q(u"食べる")).at(0)) ==
            QStringList{QStringLiteral("Test Dict")});
    REQUIRE(f.db.HasEnabledDictionaries());
    f.db.Delete(main.id);
    REQUIRE(f.lookup.Lookup(Q(u"食べる")).isEmpty());
    REQUIRE_FALSE(f.db.HasEnabledDictionaries());
    REQUIRE(Titles(f.db) == QStringList{QStringLiteral("Mono")});
}

TEST_CASE("Dictionary: a names dictionary is used only for its games, and first",
          "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    REQUIRE(f.importer.Import(f.Names()).ok);
    const QList<DictionaryInfo> all = f.db.Dictionaries();
    REQUIRE(all.at(0).scope.isEmpty());
    REQUIRE(all.at(1).scope == QStringList{QStringLiteral("TEST-001"), QStringLiteral("TEST-002")});

    // No game, or another game: as if the names were not there.
    for (const QString& game : {QString(), QStringLiteral("OTHER-1"), QStringLiteral("TEST-00")}) {
        const QList<LookupResult> none = f.lookup.Lookup(Q(u"マリアさん"), 24, game);
        REQUIRE(Expressions(none) == QStringList{Q(u"マリア")});
        REQUIRE(DictionariesOf(none.at(0)) == QStringList{QStringLiteral("Test Dict")});
        REQUIRE_FALSE(none.at(0).entries.at(0).scoped);
    }

    // Its game (in any case): the names, before the dictionary above them in the order.
    const QList<LookupResult> named = f.lookup.Lookup(Q(u"マリアさん"), 24, QStringLiteral("test-001"));
    REQUIRE(Expressions(named) == QStringList{Q(u"マリアさん"), Q(u"マリア")});
    REQUIRE(named.at(0).entries.at(0).scoped);
    REQUIRE(DictionariesOf(named.at(1)) == QStringList{Q(u"名前 · Test"), QStringLiteral("Test Dict")});

    // A name in its game, a word in any other; and a name wherever only names dictionaries have it.
    const auto is_name = [&f](const QString& word, const QString& game, const QHash<QString, QString>& kinds = {}) {
        return Names::IsName(f.lookup.Lookup(word, 24, game), word, QString(), kinds);
    };
    REQUIRE(is_name(Q(u"マリア"), QStringLiteral("TEST-001")));
    REQUIRE_FALSE(is_name(Q(u"マリア"), QStringLiteral("OTHER-1")));
    REQUIRE(is_name(Q(u"マリア"), {}, {{QStringLiteral("Test Dict"), QStringLiteral("name")}}));
    REQUIRE_FALSE(is_name(Q(u"どこにもない"), QStringLiteral("TEST-001")));

    // A name of the same length as another word comes first; a longer word still wins.
    const QList<LookupResult> same = f.lookup.Lookup(Q(u"名は"), 24, QStringLiteral("TEST-002"));
    REQUIRE(same.size() == 2);
    REQUIRE(same.at(0).reading == Q(u"めい"));
    REQUIRE(same.at(1).reading == Q(u"な"));
    REQUIRE(Expressions(f.lookup.Lookup(Q(u"名乗る"), 24, QStringLiteral("TEST-002"))).first() ==
            Q(u"名乗る"));

    REQUIRE(DictionaryDatabase::ScopeText({Q(u" a-1 "), Q(u"A-1"), Q(u"b")}) == Q(u"|A-1|B|"));
    REQUIRE(DictionaryDatabase::ScopeText({}).isEmpty());
}

TEST_CASE("Names: a game's names dictionary is found, installed once and refreshed",
          "[reader][dictionary][names]") {
    Fixture f;
    const auto pack_zip = [&f](const QString& folder, const QString& revision) {
        QDir().mkpath(f.folder.filePath(folder));
        Files files{
            {QStringLiteral("index.json"),
             Q(uR"({"title":"名前 · Test","revision":")") + revision +
                 Q(uR"(","format":3,"furoshikiScope":["TEST-001"],"furoshikiTitle":"test"})")},
            {QStringLiteral("term_bank_1.json"), Q(uR"([["マリア","","名前","",27,["マリア"],1,""]])")},
        };
        return f.Archive(folder + QStringLiteral("/names-test.zip"), files);
    };
    pack_zip(QStringLiteral("user"), QStringLiteral("r2"));
    pack_zip(QStringLiteral("bundled"), QStringLiteral("r1"));
    // A dictionary that is not a names dictionary is not one, wherever it is.
    QFile::copy(f.Main(), f.folder.filePath(QStringLiteral("bundled/names-other.zip")));

    // Custom folder takes precedence over bundled packs, keeping one pack per title.
    const QList<Names::Pack> both = Names::Find(
        {f.folder.filePath(QStringLiteral("user")), f.folder.filePath(QStringLiteral("bundled"))});
    REQUIRE(both.size() == 1);
    REQUIRE(both.first().revision == QStringLiteral("r2"));
    REQUIRE(both.first().scope == QStringList{QStringLiteral("TEST-001")});
    REQUIRE_FALSE(Names::For(QStringLiteral("OTHER"), both).has_value());

    const QList<Names::Pack> bundled = Names::Find({f.folder.filePath(QStringLiteral("bundled"))});
    const auto old = Names::For(QStringLiteral("test-001"), bundled);
    REQUIRE(old.has_value());
    REQUIRE(Names::Ensure(f.db, *old));
    REQUIRE_FALSE(Names::Ensure(f.db, *old)); // there at its revision: nothing to do
    REQUIRE(f.lookup.Lookup(Q(u"マリア"), 24, QStringLiteral("TEST-001")).at(0).entries.at(0).scoped);

    // Switched off, then a newer revision: replaced, and still off.
    f.db.SetEnabled(f.db.Dictionaries().first().id, false);
    REQUIRE(Names::Ensure(f.db, both.first()));
    const QList<DictionaryInfo> after = f.db.Dictionaries();
    REQUIRE(after.size() == 1);
    REQUIRE(after.first().revision == QStringLiteral("r2"));
    REQUIRE_FALSE(after.first().enabled);
}

TEST_CASE("Dictionary: glossaries are rendered for cards and for the popup",
          "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    const QString plain = f.lookup.Lookup(Q(u"食べる")).at(0).entries.at(0).glossary_json;
    REQUIRE(Glossary::ToPlainText(plain) == QStringLiteral("to eat; to live on"));
    REQUIRE(Glossary::ToHtml(plain, Glossary::Mode::Full) ==
            QStringLiteral("<ul><li>to eat</li><li>to live on</li></ul>"));
    const QString structured = f.lookup.Lookup(Q(u"食べ物")).at(0).entries.at(0).glossary_json;
    const QString full = Glossary::ToHtml(structured, Glossary::Mode::Full);
    REQUIRE(full.contains(QStringLiteral("data-sc-content=\"gloss\"")));
    REQUIRE(full.contains(QStringLiteral("font-weight: bold")));
    REQUIRE(full.contains(Q(u"<ruby>二<rt>に</rt></ruby>")));
    REQUIRE_FALSE(full.contains(QStringLiteral("img")));
    const QString simple = Glossary::ToHtml(structured, Glossary::Mode::Simple);
    REQUIRE(simple.contains(QStringLiteral("<b>food</b>")));
    REQUIRE(simple.contains(Q(u"• item one")));
    REQUIRE_FALSE(simple.contains(Q(u"に")));
    // What is escaped in a plain gloss stays escaped as HTML and comes back as text.
    const QString maria = f.lookup.Lookup(Q(u"マリア")).at(0).entries.at(0).glossary_json;
    REQUIRE(Glossary::ToHtml(maria, Glossary::Mode::Full) ==
            QStringLiteral("Maria &lt;the name&gt;"));
    REQUIRE(Glossary::ToPlainText(maria) == QStringLiteral("Maria <the name>"));
}

TEST_CASE("Dictionary: glossaries survive packing", "[reader][dictionary]") {
    const QString small = QStringLiteral("[\"short\"]");
    REQUIRE(DictionaryDatabase::Unpack(DictionaryDatabase::Pack(small)) == small);
    QString large = QStringLiteral("[");
    for (int i = 0; i < 400; ++i) {
        large += QStringLiteral("\"definition number %1 with some text\",").arg(i);
    }
    large += Q(u"\"終わり\"]");
    const QByteArray packed = DictionaryDatabase::Pack(large);
    REQUIRE(packed.size() < large.toUtf8().size() / 2);
    REQUIRE(packed.at(0) == 1);
    REQUIRE(DictionaryDatabase::Unpack(packed) == large);
    REQUIRE(DictionaryDatabase::Unpack({}) == QStringLiteral("[]"));
}

TEST_CASE("Dictionary: a dictionary's styles.css and pictures come with it, and go with it", "[reader][dictionary]") {
    Fixture f;
    // A picture's bytes are stored as they are; a zip entry is written as text here, so a few
    // letters stand in for an image.
    const QString archive = f.Archive(
        QStringLiteral("styled.zip"),
        {{QStringLiteral("dict/index.json"), Q(uR"({"title":"Styled","revision":"1","format":3})")},
         {QStringLiteral("dict/styles.css"), QStringLiteral("li[data-sc-content=\"sense\"] { color: red; }")},
         {QStringLiteral("dict/img/a.png"), QStringLiteral("PNGDATA")},
         {QStringLiteral("dict/term_bank_1.json"),
          Q(uR"([["絵","え","n","",1,[{"type":"structured-content","content":[{"tag":"img","path":"img/a.png"},"picture"]}],1,""],
                 ["線","せん","n","",1,["line"],2,""]])")},
         {QStringLiteral("dict/term_meta_bank_1.json"),
          Q(uR"([["絵","pitch",{"reading":"え","pitches":[{"position":"HL"}]}],
                 ["線","pitch",{"reading":"せん","pitches":[{"position":"LHH"},{"position":"2 セン"},{"position":"H.L"}]}]])")}});
    const DictionaryImporter::Result result = f.importer.Import(archive);
    REQUIRE(result.ok);
    REQUIRE(result.media == 1);
    REQUIRE(f.db.Styles().value(QStringLiteral("Styled")).contains(QStringLiteral("color: red")));
    const QList<LookupResult> found = f.lookup.Lookup(Q(u"絵"));
    REQUIRE(!found.isEmpty());
    const QString picture = found.first().entries.first().media.value(QStringLiteral("img/a.png"));
    REQUIRE(picture == QStringLiteral("data:image/png;base64,") + QString::fromLatin1(QByteArray("PNGDATA").toBase64()));
    // The forms of text/pitch.h.
    REQUIRE(found.first().pitches.first().positions == QList<int>{1});
    REQUIRE(f.lookup.Lookup(Q(u"線")).first().pitches.first().positions == QList<int>{0, 2});
    REQUIRE(f.lookup.Lookup(Q(u"線")).first().entries.first().media.isEmpty());
    // Switched off, its styles are not handed out; deleted, its pictures go too.
    const qint64 id = f.db.Dictionaries().first().id;
    f.db.SetEnabled(id, false);
    REQUIRE(f.db.Styles().isEmpty());
    f.db.Delete(id);
    if (OnEngine()) {
        // Its folder goes, pictures and all.
        const QStringList left = QDir(f.folder.filePath(QStringLiteral("library")))
                                     .entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden);
        REQUIRE(left.isEmpty());
        return;
    }
    SqliteDb::Statement left(f.db.Db(), "SELECT COUNT(*) FROM media");
    REQUIRE(left.Step());
    REQUIRE(left.Int(0) == 0);
}

// Not run by default: times importing real dictionaries into a file on disk, as the apps do.
//   READER_BENCH_DICTS="a.zip:b.zip" reader_desktop_tests "[.bench]"
TEST_CASE("Dictionary: many dictionaries switched and deleted at once", "[reader][dictionary]") {
    Fixture f;
    REQUIRE(f.importer.Import(f.Main()).ok);
    REQUIRE(f.importer.Import(f.FrequencyArchive()).ok);
    REQUIRE(f.importer.Import(f.Mono()).ok);
    QList<qint64> ids;
    for (const DictionaryInfo& info : f.db.Dictionaries()) {
        ids.append(info.id);
    }
    f.db.SetEnabled(ids.mid(0, 2), false);
    QList<bool> enabled;
    for (const DictionaryInfo& info : f.db.Dictionaries()) {
        enabled.append(info.enabled);
    }
    REQUIRE(enabled == QList<bool>{false, false, true});
    f.db.Delete(ids.mid(1, 2));
    REQUIRE(Titles(f.db) == QStringList{Q(u"Test Dict")});
    REQUIRE(f.lookup.Lookup(Q(u"食べる")).isEmpty()); // switched off
    f.db.SetEnabled(ids.mid(0, 1), true);
    REQUIRE_FALSE(f.lookup.Lookup(Q(u"食べる")).isEmpty());
}

TEST_CASE("Dictionary: the engine's library does not read an older SQLite file, and leaves it",
          "[reader][dictionary]") {
#ifdef READER_DICT_ENGINE
    Fixture f;
    const QString old = f.folder.filePath(QStringLiteral("reader_dict.db"));
    const QString library = f.folder.filePath(QStringLiteral("dictionaries"));
    {
        DictionaryDatabase sqlite(old);
        DictionaryImporter importer(sqlite);
        REQUIRE(importer.Import(f.Main()).ok);
    }
    const qint64 size = QFileInfo(old).size();
    {
        DictionaryDatabase engine(old, library);
        REQUIRE(engine.Engine() != nullptr);
        REQUIRE(engine.Dictionaries().isEmpty());
        DictionaryImporter importer(engine);
        REQUIRE(importer.Import(f.Mono()).ok);
        REQUIRE(engine.Dictionaries().size() == 1);
    }
    REQUIRE(QFileInfo::exists(old));
    REQUIRE(QFileInfo(old).size() == size);
#endif
}

TEST_CASE("Dictionary: import timing of real archives", "[.bench]") {
    const QStringList archives =
        qEnvironmentVariable("READER_BENCH_DICTS").split(u':', Qt::SkipEmptyParts);
    if (archives.isEmpty()) {
        SKIP("READER_BENCH_DICTS names no archives");
    }
    QTemporaryDir folder;
    // READER_BENCH_DB keeps the database where it says, to be looked at afterwards.
    const QString path = qEnvironmentVariableIsSet("READER_BENCH_DB")
                             ? qEnvironmentVariable("READER_BENCH_DB")
                             : folder.filePath(QStringLiteral("bench.db"));
    QFile::remove(path);
    DictionaryDatabase db{path};
    DictionaryImporter importer{db};
    for (const QString& archive : archives) {
        QElapsedTimer timer;
        timer.start();
        const DictionaryImporter::Result result = importer.Import(archive);
        INFO(result.error.toStdString());
        CHECK(result.ok);
        std::printf("%s\n", qPrintable(result.Summary()));
        std::printf("import %s: %lld terms, %lld metas, %lld media, %.2f s\n", qPrintable(result.title),
                    static_cast<long long>(result.terms), static_cast<long long>(result.metas),
                    static_cast<long long>(result.media), timer.elapsed() / 1000.0);
    }
#ifdef READER_DICT_ENGINE
    if (Dict::Library* engine = db.Engine()) {
        QElapsedTimer timer;
        timer.start();
        engine->Compact();
        std::printf("library index: %.2f s\n", timer.elapsed() / 1000.0);
    }
#endif
    // READER_BENCH_KANJI="亜食" prints what the popup would be given for each character.
    for (const uint code : qEnvironmentVariable("READER_BENCH_KANJI").toUcs4()) {
        const QString character = QString::fromUcs4(reinterpret_cast<const char32_t*>(&code), 1);
        std::printf("kanji %s: [%s]\n", qPrintable(character),
                    PopupModel::KanjiText(db.FindKanji(character), db.FindKanjiMeta(character)).constData());
    }
    std::printf("database: %.1f MB\n",
                QFileInfo(path).size() / 1048576.0);
}

TEST_CASE("Dictionary: timing of dividing lines into words", "[.bench]") {
    // READER_BENCH_LIBRARY: a dictionaries folder (use a copy); READER_BENCH_TEXT: a line of text on
    // each row. READER_BENCH_SHOW=1 prints the lines divided.
    const QString library = qEnvironmentVariable("READER_BENCH_LIBRARY");
    QFile file(qEnvironmentVariable("READER_BENCH_TEXT"));
    if (library.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        SKIP("READER_BENCH_LIBRARY and READER_BENCH_TEXT are not set");
    }
    DictionaryDatabase db{QStringLiteral("engine:") + library};
    DictionaryLookup lookup{db};
    std::vector<double> took;
    std::vector<double> one_each;
    for (const QString& text : QString::fromUtf8(file.readAll()).split(u'\n', Qt::SkipEmptyParts)) {
        QElapsedTimer timer;
        timer.start();
        const QList<LineWord> words = lookup.LineWords(text);
        took.push_back(static_cast<double>(timer.nsecsElapsed()) / 1e6);
        // For comparison: a lookup of the longest match at each word alone.
        timer.start();
        for (const LineWord& word : words) {
            (void)lookup.Lookup(text.mid(word.first, DictionaryLookup::MaxScanLength), 1);
        }
        one_each.push_back(static_cast<double>(timer.nsecsElapsed()) / 1e6);
        if (qEnvironmentVariableIsSet("READER_BENCH_SHOW")) {
            QStringList shown;
            for (const LineWord& word : words) {
                shown.append(text.mid(word.first, word.last - word.first + 1));
            }
            std::printf("%s\n", qPrintable(shown.join(u'|')));
        }
    }
    REQUIRE(!took.empty());
    std::sort(took.begin(), took.end());
    std::sort(one_each.begin(), one_each.end());
    std::printf("%zu lines: median %.1f ms, 95%% within %.1f ms, longest %.1f ms; one lookup a word: median %.1f ms\n",
                took.size(), took[took.size() / 2], took[took.size() * 95 / 100], took.back(), one_each[one_each.size() / 2]);
}

TEST_CASE("Dictionary: kanji dictionaries give a character's readings, meanings and stats", "[reader][dictionary]") {
    Fixture f;
    const QString archive = f.Archive(
        QStringLiteral("kanji.zip"),
        {{QStringLiteral("index.json"), Q(uR"({"title":"Kanji Test","revision":"k1","format":3})")},
         {QStringLiteral("kanji_bank_1.json"),
          Q(uR"([["亜","ア","つ.ぐ","jouyou",["Asia","rank next"],{"freq":"1509","grade":"8","strokes":"7"}],
                 ["食","ショク ジキ","く.う た.べる","jouyou",["eat","food"],{"strokes":"9"}]])")},
         {QStringLiteral("kanji_meta_bank_1.json"), Q(uR"([["食","freq",321]])")}});
    const auto result = f.importer.Import(archive);
    if (!OnEngine()) {
        // The SQLite file has no kanji tables: a dictionary of only kanji has nothing for it.
        REQUIRE_FALSE(result.ok);
        REQUIRE(f.db.FindKanji(QStringLiteral("食")).isEmpty());
        return;
    }
    REQUIRE(result.ok);
    const QList<KanjiEntry> found = f.db.FindKanji(QStringLiteral("食"));
    REQUIRE(found.size() == 1);
    REQUIRE(found.first().dictionary == QStringLiteral("Kanji Test"));
    REQUIRE(found.first().onyomi == QStringList{QStringLiteral("ショク"), QStringLiteral("ジキ")});
    REQUIRE(found.first().kunyomi == QStringList{QStringLiteral("く.う"), QStringLiteral("た.べる")});
    REQUIRE(found.first().meanings == QStringList{QStringLiteral("eat"), QStringLiteral("food")});
    REQUIRE(found.first().stats.value(QStringLiteral("strokes")).toString() == QStringLiteral("9"));
    REQUIRE(f.db.FindKanji(QStringLiteral("猫")).isEmpty());
    const QList<TermMeta> frequencies = f.db.FindKanjiMeta(QStringLiteral("食"));
    REQUIRE(frequencies.size() == 1);

    const QByteArray text = PopupModel::KanjiText(found, frequencies);
    const QJsonObject entry = QJsonDocument::fromJson('[' + text + ']').array().first().toObject();
    REQUIRE(entry.value(QStringLiteral("expression")).toString() == QStringLiteral("食"));
    REQUIRE(entry.value(QStringLiteral("kanji")).toObject().value(QStringLiteral("character")).toString() ==
            QStringLiteral("食"));
    REQUIRE(entry.value(QStringLiteral("frequencies")).toArray().first().toObject().value(QStringLiteral("value")) ==
            QStringLiteral("321"));

    // Disabled, it is not asked.
    f.db.SetEnabled(found.first().dictionary_id, false);
    REQUIRE(f.db.FindKanji(QStringLiteral("食")).isEmpty());
}

// A names dictionary among a program's own files (":/reader/names/..."), as Furoshiki has them:
// imported from a copy, since the zip reader maps a file on disk.
//   READER_RESOURCE_RCC=names.rcc READER_RESOURCE_ZIP=:/names/names-x.zip reader_desktop_tests "[.resource]"
TEST_CASE("Dictionary: a zip among the program's files is imported", "[.resource]") {
    const QString rcc = qEnvironmentVariable("READER_RESOURCE_RCC");
    const QString zip = qEnvironmentVariable("READER_RESOURCE_ZIP");
    if (rcc.isEmpty() || zip.isEmpty()) {
        SKIP("READER_RESOURCE_RCC and READER_RESOURCE_ZIP name nothing");
    }
    REQUIRE(QResource::registerResource(rcc));
    Fixture f;
    const auto result = f.importer.Import(zip);
    INFO(result.error.toStdString());
    REQUIRE(result.ok);
    std::printf("%s\n", qPrintable(result.Summary()));
}

TEST_CASE("Dictionary engine: two processes share one library", "[reader][dictionary]") {
#ifdef READER_DICT_ENGINE
    // Android's app and its game process each open the library: what one changes, the other
    // sees at its next call. Two Library objects on one folder stand for them.
    Fixture f;
    const std::string folder = f.folder.filePath(QStringLiteral("shared-library")).toStdString();
    Dict::Library app(folder);
    Dict::Library game(folder);
    const Dict::ImportResult first = app.Import(f.Main().toStdString());
    REQUIRE(first.ok);
    REQUIRE(game.Dictionaries().size() == 1);
    REQUIRE_FALSE(game.FindTerms({"食べる"}).empty());

    // An import in each: different ids, both listed in both.
    const Dict::ImportResult second = game.Import(f.FrequencyArchive().toStdString());
    REQUIRE(second.ok);
    REQUIRE(second.id != first.id);
    REQUIRE(app.Dictionaries().size() == 2);
    app.Compact();
    REQUIRE(game.Uncovered() == 0);

    game.SetEnabled(first.id, false);
    REQUIRE(app.FindTerms({"食べる"}).empty());
    app.SetEnabled(first.id, true);
    app.Delete(second.id);
    REQUIRE(game.Dictionaries().size() == 1);
    REQUIRE_FALSE(game.FindTerms({"食べる"}).empty());

    // A third opening (a process started later) leaves the others' dictionaries alone.
    Dict::Library later(folder);
    REQUIRE(later.Dictionaries().size() == 1);
    REQUIRE_FALSE(app.FindTerms({"食べる"}).empty());
#else
    SKIP("the dictionary engine is not built");
#endif
}

TEST_CASE("Dictionary: failed or cancelled update keeps the old dictionary, order, switch and settings",
          "[reader][dictionary]") {
    const auto run = [](const QString& backend_path) {
        QTemporaryDir folder;
        DictionaryDatabase db(backend_path.isEmpty() ? QStringLiteral(":memory:")
                                                     : QStringLiteral("engine:") + folder.filePath(backend_path));
        DictionaryImporter importer(db);
        DictionaryLookup lookup(db);
        ReaderSettings settings(folder.filePath(QStringLiteral("reader.ini")));
        const auto archive = [&](const QString& name, const Files& files) {
            const QString path = folder.filePath(name);
            QFile::remove(path);
            QuaZip zip(path);
            REQUIRE(zip.open(QuaZip::mdCreate));
            for (const auto& [entry, content] : files) {
                QuaZipFile file(&zip);
                REQUIRE(file.open(QIODevice::WriteOnly, QuaZipNewInfo(entry)));
                file.write(content.toUtf8());
                file.close();
            }
            zip.close();
            return path;
        };

        REQUIRE(importer.Import(archive(QStringLiteral("first.zip"),
                                        {{QStringLiteral("index.json"), Q(uR"({"title":"First","revision":"1","format":3})")},
                                         {QStringLiteral("term_bank_1.json"), Q(uR"([["犬","いぬ","n","",10,["dog"],1,""]])")}}))
                    .ok);
        REQUIRE(importer.Import(archive(QStringLiteral("target-v1.zip"),
                                        {{QStringLiteral("index.json"), Q(uR"({"title":"Target","revision":"1","format":3})")},
                                         {QStringLiteral("term_bank_1.json"), Q(uR"([["猫","ねこ","n","",10,["old cat"],1,""]])")}}))
                    .ok);
        REQUIRE(importer.Import(archive(QStringLiteral("last.zip"),
                                        {{QStringLiteral("index.json"), Q(uR"({"title":"Last","revision":"1","format":3})")},
                                         {QStringLiteral("term_bank_1.json"), Q(uR"([["鳥","とり","n","",10,["bird"],1,""]])")}}))
                    .ok);
        db.Compact();

        const DictionaryInfo target = db.Dictionaries().at(1);
        db.SetEnabled(target.id, false);
        settings.SetDictionaryName(QStringLiteral("Target"), QStringLiteral("T"));
        settings.SetDictionaryCss(QStringLiteral("Target"), QStringLiteral("p{color:red}"));
        settings.SetDictionaryFold(QStringLiteral("Target"), QStringLiteral("folded"));
        settings.SetDictionaryKind(QStringLiteral("Target"), QStringLiteral("word"));
        settings.SetDictionaryCategory(QStringLiteral("Target"), QStringLiteral("bilingual"));
        settings.Sync();

        // 1. Corrupt archive fails: old dictionary, order, switch, terms and settings stay intact.
        const QString broken = archive(QStringLiteral("broken-v2.zip"),
                                       {{QStringLiteral("index.json"), Q(uR"({"title":"Target","revision":"2","format":3})")},
                                        {QStringLiteral("term_bank_1.json"), QStringLiteral(R"([["猫","ねこ")")}});
        const QString fail_err = ApplyDictionaryUpdate(
            db, target.id, target.title, target.revision, broken, {}, {},
            [&](const QString& from, const QString& to) { settings.CarryDictionarySettings(from, to); });
        REQUIRE_FALSE(fail_err.isEmpty());
        REQUIRE_FALSE(QFileInfo::exists(broken));
        const QList<DictionaryInfo> after_fail = db.Dictionaries();
        REQUIRE(after_fail.size() == 3);
        REQUIRE(after_fail.at(0).title == QStringLiteral("First"));
        REQUIRE(after_fail.at(1).title == QStringLiteral("Target"));
        REQUIRE(after_fail.at(2).title == QStringLiteral("Last"));
        REQUIRE(after_fail.at(1).revision == QStringLiteral("1"));
        REQUIRE_FALSE(after_fail.at(1).enabled);
        REQUIRE(settings.DictionaryNames().value(QStringLiteral("Target")).toString() == QStringLiteral("T"));
        REQUIRE(settings.DictionaryFolds().value(QStringLiteral("Target")).toString() == QStringLiteral("folded"));

        // 2. Cancelled mid-import: old dictionary, order, switch, terms and settings stay intact.
        const QString v2 = archive(QStringLiteral("valid-v2.zip"),
                                   {{QStringLiteral("index.json"), Q(uR"({"title":"Target","revision":"2","format":3})")},
                                    {QStringLiteral("term_bank_1.json"), Q(uR"([["猫","ねこ","n","",10,["cat v2"],1,""]])")}});
        const QString cancel_err = ApplyDictionaryUpdate(
            db, target.id, target.title, target.revision, v2, {}, [] { return false; },
            [&](const QString& from, const QString& to) { settings.CarryDictionarySettings(from, to); });
        REQUIRE_FALSE(cancel_err.isEmpty());
        REQUIRE_FALSE(QFileInfo::exists(v2));
        const QList<DictionaryInfo> after_cancel = db.Dictionaries();
        REQUIRE(after_cancel.size() == 3);
        REQUIRE(after_cancel.at(1).title == QStringLiteral("Target"));
        REQUIRE(after_cancel.at(1).revision == QStringLiteral("1"));
        REQUIRE_FALSE(after_cancel.at(1).enabled);

        // 3. Successful same-title update keeps place and switch and replaces entries.
        const QString v2_ok = archive(QStringLiteral("ok-v2.zip"),
                                      {{QStringLiteral("index.json"), Q(uR"({"title":"Target","revision":"2","format":3})")},
                                       {QStringLiteral("term_bank_1.json"), Q(uR"([["猫","ねこ","n","",10,["cat v2"],1,""]])")}});
        REQUIRE(ApplyDictionaryUpdate(
                    db, target.id, target.title, target.revision, v2_ok, {}, {},
                    [&](const QString& from, const QString& to) { settings.CarryDictionarySettings(from, to); })
                    .isEmpty());
        REQUIRE_FALSE(QFileInfo::exists(v2_ok));
        const QList<DictionaryInfo> after_v2 = db.Dictionaries();
        REQUIRE(after_v2.size() == 3);
        REQUIRE(after_v2.at(0).title == QStringLiteral("First"));
        REQUIRE(after_v2.at(1).title == QStringLiteral("Target"));
        REQUIRE(after_v2.at(2).title == QStringLiteral("Last"));
        REQUIRE(after_v2.at(1).revision == QStringLiteral("2"));
        REQUIRE_FALSE(after_v2.at(1).enabled);

        // 4. Successful renamed-title update carries settings and keeps place and switch.
        const QString v3_ok = archive(
            QStringLiteral("ok-v3.zip"),
            {{QStringLiteral("index.json"), Q(uR"({"title":"Target [2026-12-01]","revision":"3","format":3})")},
             {QStringLiteral("term_bank_1.json"), Q(uR"([["猫","ねこ","n","",10,["cat v3"],1,""]])")}});
        REQUIRE(ApplyDictionaryUpdate(
                    db, after_v2.at(1).id, after_v2.at(1).title, after_v2.at(1).revision, v3_ok, {}, {},
                    [&](const QString& from, const QString& to) { settings.CarryDictionarySettings(from, to); })
                    .isEmpty());
        const QList<DictionaryInfo> after_v3 = db.Dictionaries();
        REQUIRE(after_v3.size() == 3);
        REQUIRE(after_v3.at(0).title == QStringLiteral("First"));
        REQUIRE(after_v3.at(1).title == QStringLiteral("Target [2026-12-01]"));
        REQUIRE(after_v3.at(2).title == QStringLiteral("Last"));
        REQUIRE(after_v3.at(1).revision == QStringLiteral("3"));
        REQUIRE_FALSE(after_v3.at(1).enabled);
        db.SetEnabled(after_v3.at(1).id, true);
        const QList<LookupResult> found = lookup.Lookup(Q(u"猫"));
        REQUIRE_FALSE(found.isEmpty());
        REQUIRE(found.first().entries.first().glossary_json.contains(QStringLiteral("cat v3")));
        REQUIRE(settings.DictionaryNames().value(QStringLiteral("Target [2026-12-01]")).toString() == QStringLiteral("T"));
        REQUIRE_FALSE(settings.DictionaryNames().contains(QStringLiteral("Target")));
        REQUIRE(settings.DictionaryFolds().value(QStringLiteral("Target [2026-12-01]")).toString() == QStringLiteral("folded"));
        REQUIRE(settings.DictionaryCategories().value(QStringLiteral("Target [2026-12-01]")) == QStringLiteral("bilingual"));
    };

    run({});
#ifdef READER_DICT_ENGINE
    run(QStringLiteral("engine-lib"));
#endif
}

TEST_CASE("DictionaryLookup: whole-link filtering keeps exact matches and falls back when none match",
          "[reader][dictionary]") {
    LookupResult whole{Q(u"天気予報"), Q(u"てんきよほう"), Q(u"天気予報"), {}, {}, {}, {}};
    LookupResult prefix{Q(u"天気"), Q(u"てんき"), Q(u"天気"), {}, {}, {}, {}};
    const QList<LookupResult> both{whole, prefix};

    const QList<LookupResult> exact = DictionaryLookup::FilterWholeMatch(both, Q(u"天気予報"));
    REQUIRE(exact.size() == 1);
    REQUIRE(exact.first().expression == Q(u"天気予報"));

    // Falls back to prefix matches when the full string has no exact entry.
    const QList<LookupResult> fallback = DictionaryLookup::FilterWholeMatch(both, Q(u"天気予報を"));
    REQUIRE(fallback.size() == 2);
}

TEST_CASE("Settings: the popup stays open unless a time was chosen", "[reader][settings]") {
    QTemporaryDir folder;
    const QString file = folder.filePath(QStringLiteral("reader.ini"));
    const QString key = QStringLiteral("reader_popup_autohide");
    const auto with = [&](int stored) {
        QFile::remove(file);
        QSettings(file, QSettings::IniFormat).setValue(key, stored);
        return ReaderSettings(file).PopupAutoHideSeconds();
    };
    REQUIRE(ReaderSettings(folder.filePath(QStringLiteral("new.ini"))).PopupAutoHideSeconds() == 0);
    REQUIRE(with(15) == 0);  // the former default, which a settings page may have stored
    REQUIRE(with(30) == 30); // chosen
    QSettings(file, QSettings::IniFormat).setValue(key, 15);
    REQUIRE(ReaderSettings(file).PopupAutoHideSeconds() == 15); // chosen again later
}

TEST_CASE("Settings: ignored words are kept, once each, and can be taken back", "[reader][settings]") {
    QTemporaryDir folder;
    const QString file = folder.filePath(QStringLiteral("reader.ini"));
    {
        ReaderSettings settings(file);
        REQUIRE(settings.IgnoredWords().isEmpty());
        settings.SetIgnored(Q(u"位置"), Q(u"いち"), true);
        settings.SetIgnored(Q(u"位置"), Q(u"いち"), true);
        settings.SetIgnored(Q(u"学園"), Q(u"がくえん"), true);
        settings.SetIgnored(Q(u"ネタ"), QString(), true);
    }
    ReaderSettings settings(file);
    REQUIRE(settings.IgnoredWords() == QStringList{ReaderSettings::IgnoredWord(Q(u"位置"), Q(u"いち")),
                                                   ReaderSettings::IgnoredWord(Q(u"学園"), Q(u"がくえん")),
                                                   ReaderSettings::IgnoredWord(Q(u"ネタ"), QString())});
    settings.SetIgnored(Q(u"位置"), Q(u"いち"), false);
    settings.SetIgnored(Q(u"ない"), QString(), false);
    REQUIRE(settings.IgnoredWords().size() == 2);
    REQUIRE_FALSE(settings.IgnoredWords().contains(ReaderSettings::IgnoredWord(Q(u"位置"), Q(u"いち"))));
}

TEST_CASE("Recommended dictionaries: which are fetched for the installed ones", "[reader][dictionary]") {
    const auto names = [](const QStringList& installed) {
        QStringList out;
        for (const RecommendedDictionary* one : RecommendedToFetch(installed)) {
            out.append(QString::fromLatin1(one->name));
        }
        return out.join(QLatin1Char(' '));
    };
    CHECK(names({}) == QStringLiteral("JMdict KANJIDIC Jiten"));
    CHECK(names({QStringLiteral("JMdict [2026-12-01]")}) == QStringLiteral("KANJIDIC Jiten"));
    // Jitendex has JMdict's words, and is not the frequency list of a similar name.
    CHECK(names({QStringLiteral("Jitendex.org [2026-11-23]")}) == QStringLiteral("KANJIDIC Jiten"));
    CHECK_FALSE(RecommendedInstalled(StarterDictionary(), {QStringLiteral("Jitendex.org [2026-11-23]")}));
    CHECK(names({QStringLiteral("Jiten"), QStringLiteral("KANJIDIC [2026-12-01]")}) == QStringLiteral("JMdict"));
    CHECK(RecommendedSummary(RecommendedToFetch({})) == QStringLiteral("JMdict + KANJIDIC + Jiten · 24 MB"));
    CHECK(RecommendedSummary({}).isEmpty());
}
