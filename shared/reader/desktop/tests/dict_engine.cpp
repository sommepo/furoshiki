// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The dictionary engine against the SQLite database it is to
// replace, with real dictionaries: every row of every dictionary, then the same lookups.
//   READER_COMPARE_SQLITE=library.db READER_COMPARE_ENGINE=folder reader_desktop_tests "[.engine-compare]"
// The ordinary dictionary tests run on the engine too: READER_DICT_BACKEND=engine.

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <queue>
#include <sstream>
#include <catch2/catch_test_macros.hpp>
#include <QFile>
#include <QTemporaryDir>
#include <quazip.h>
#include <quazipfile.h>
#include <zlib.h>
#include "dict/format.h"
#include "dict/json.h"
#include "dict/library.h"
#include "dict/zip_reader.h"
#include "reader/desktop/dictionary.h"
#include "reader/desktop/sqlite_db.h"

using namespace ReaderApp;

namespace {

struct Differences {
    long count = 0;
    void Note(const std::string& what) {
        if (++count <= 30) {
            std::printf("DIFFERENT: %s\n", what.c_str());
        }
    }
};

std::string S(const QString& text) {
    return text.toStdString();
}

} // namespace

TEST_CASE("Dictionary engine: every row and every lookup as SQLite has them", "[.engine-compare]") {
    const QString sqlite_path = qEnvironmentVariable("READER_COMPARE_SQLITE");
    const QString engine_path = qEnvironmentVariable("READER_COMPARE_ENGINE");
    if (sqlite_path.isEmpty() || engine_path.isEmpty()) {
        SKIP("READER_COMPARE_SQLITE and READER_COMPARE_ENGINE name no libraries");
    }
    Differences differences;
    long terms = 0;
    long metas = 0;
    long pictures = 0;
    {
        SqliteDb db;
        db.Open(sqlite_path);
        Dict::Library library(engine_path.toStdString());
        std::map<std::string, std::int64_t> engine_ids;
        for (const Dict::DictionaryInfo& info : library.Dictionaries()) {
            engine_ids[info.title] = info.id;
        }
        SqliteDb::Statement dictionaries(db, "SELECT id, title, styles, scope FROM dictionaries ORDER BY priority, id");
        while (dictionaries.Step()) {
            const qint64 id = dictionaries.Int(0);
            const std::string title = S(dictionaries.Text(1));
            const auto found = engine_ids.find(title);
            if (found == engine_ids.end()) {
                differences.Note("no dictionary " + title);
                continue;
            }
            const std::int64_t engine_id = found->second;
            for (const Dict::DictionaryInfo& info : library.Dictionaries()) {
                if (info.id == engine_id) {
                    if (info.styles != S(dictionaries.Text(2))) {
                        differences.Note(title + ": styles");
                    }
                    if (info.scope != S(dictionaries.Text(3))) {
                        differences.Note(title + ": scope");
                    }
                }
            }
            std::uint32_t at = 0;
            SqliteDb::Statement rows(db, "SELECT expression, reading, def_tags, rules, score, glossary, sequence, "
                                         "term_tags FROM terms WHERE dict = ? ORDER BY id");
            rows.Bind(1, id);
            while (rows.Step()) {
                const Dict::Term term = library.TermAt(engine_id, at);
                const std::string where = title + " term " + std::to_string(at);
                if (term.expression != S(rows.Text(0)) || term.reading != S(rows.Text(1)) ||
                    term.definition_tags != S(rows.Text(2)) || term.rules != S(rows.Text(3)) ||
                    term.score != rows.Int(4) || term.sequence != rows.Int(6) || term.term_tags != S(rows.Text(7))) {
                    differences.Note(where + ": fields (" + term.expression + ")");
                } else if (library.Definition(engine_id, at) != S(DictionaryDatabase::Unpack(rows.Blob(5)))) {
                    differences.Note(where + ": definition (" + term.expression + ")");
                }
                ++at;
                ++terms;
            }
            if (at != library.TermCount(engine_id)) {
                differences.Note(title + ": " + std::to_string(at) + " terms in SQLite, " +
                                 std::to_string(library.TermCount(engine_id)) + " in the engine");
            }
            std::uint32_t item = 0;
            SqliteDb::Statement meta_rows(db, "SELECT expression, mode, data FROM term_meta WHERE dict = ? ORDER BY id");
            meta_rows.Bind(1, id);
            while (meta_rows.Step()) {
                const Dict::Meta meta = library.MetaAt(engine_id, item);
                if (meta.expression != S(meta_rows.Text(0)) || meta.mode != S(meta_rows.Text(1)) ||
                    meta.data != S(meta_rows.Text(2))) {
                    differences.Note(title + " meta " + std::to_string(item));
                }
                ++item;
                ++metas;
            }
            if (item != library.MetaCount(engine_id)) {
                differences.Note(title + ": meta counts");
            }
            std::size_t media = 0;
            SqliteDb::Statement media_rows(db, "SELECT path, data FROM media WHERE dict = ? ORDER BY path");
            media_rows.Bind(1, id);
            while (media_rows.Step()) {
                const std::string path = S(media_rows.Text(0));
                const std::optional<std::string> bytes = library.Media(engine_id, path);
                const QByteArray expected = media_rows.Blob(1);
                if (!bytes || *bytes != std::string(expected.constData(), static_cast<std::size_t>(expected.size()))) {
                    differences.Note(title + " picture " + path);
                }
                ++media;
                ++pictures;
            }
            if (media != library.MediaPaths(engine_id).size()) {
                differences.Note(title + ": picture counts");
            }
        }
    }
    std::printf("rows: %ld terms, %ld metas, %ld pictures checked\n", terms, metas, pictures);

    // The same lookups on both: at every character of the text given (or a few sentences).
    DictionaryDatabase sqlite(sqlite_path);
    DictionaryDatabase engine(QStringLiteral("engine:") + engine_path);
    DictionaryLookup on_sqlite(sqlite);
    DictionaryLookup on_engine(engine);
    QString text = QStringLiteral("吾輩は猫である。名前はまだ無い。どこで生れたかとんと見当がつかぬ。"
                                  "国境の長いトンネルを抜けると雪国であった。食べたかったけど、もう売り切れてしまった。");
    if (const QString file = qEnvironmentVariable("READER_COMPARE_TEXT"); !file.isEmpty()) {
        QFile in(file);
        if (in.open(QIODevice::ReadOnly)) {
            text = QString::fromUtf8(in.readAll());
        }
    }
    long lookups = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QString scan = text.mid(i, 16);
        const QList<LookupResult> a = on_sqlite.Lookup(scan, 24);
        const QList<LookupResult> b = on_engine.Lookup(scan, 24);
        ++lookups;
        const std::string where = "lookup " + S(scan);
        if (a.size() != b.size()) {
            differences.Note(where + ": " + std::to_string(a.size()) + " results against " + std::to_string(b.size()));
            continue;
        }
        for (qsizetype r = 0; r < a.size(); ++r) {
            const LookupResult& x = a[r];
            const LookupResult& y = b[r];
            if (x.expression != y.expression || x.reading != y.reading || x.matched_text != y.matched_text ||
                x.reasons != y.reasons || x.entries.size() != y.entries.size() ||
                x.frequencies.size() != y.frequencies.size() || x.pitches.size() != y.pitches.size()) {
                differences.Note(where + ": result " + std::to_string(r) + " (" + S(x.expression) + " / " +
                                 S(y.expression) + ")");
                break;
            }
            for (qsizetype e = 0; e < x.entries.size(); ++e) {
                const TermEntry& p = x.entries[e];
                const TermEntry& q = y.entries[e];
                if (p.dictionary != q.dictionary || p.glossary_json != q.glossary_json ||
                    p.definition_tags != q.definition_tags || p.score != q.score || p.media != q.media) {
                    differences.Note(where + ": entry " + std::to_string(e) + " of " + S(x.expression));
                    break;
                }
            }
            for (qsizetype f = 0; f < x.frequencies.size(); ++f) {
                if (x.frequencies[f].dictionary != y.frequencies[f].dictionary ||
                    x.frequencies[f].display != y.frequencies[f].display) {
                    differences.Note(where + ": frequency " + std::to_string(f) + " of " + S(x.expression));
                    break;
                }
            }
        }
    }
    std::printf("lookups: %ld compared\n", lookups);
    std::printf("differences: %ld\n", differences.count);
    CHECK(differences.count == 0);
}

// The library's own files: what an opening may remove, what a failed save leaves, a damaged zip,
// and the bytes of the index. Small dictionaries written for the test.

namespace {

namespace fs = std::filesystem;

struct ZipFile {
    QString name;
    QByteArray bytes;
    bool stored = false;
};

/// A zip at `path`. A name ending in '/' makes a folder record.
void WriteZip(const QString& path, const QList<ZipFile>& files, bool zip64 = false) {
    QFile::remove(path);
    QuaZip zip(path);
    zip.setZip64Enabled(zip64);
    REQUIRE(zip.open(QuaZip::mdCreate));
    for (const ZipFile& entry : files) {
        QuaZipFile file(&zip);
        REQUIRE(file.open(QIODevice::WriteOnly, QuaZipNewInfo(entry.name), nullptr, 0, entry.stored ? 0 : Z_DEFLATED,
                          entry.stored ? 0 : Z_DEFAULT_COMPRESSION));
        file.write(entry.bytes);
        file.close();
    }
    zip.close();
    REQUIRE(zip.getZipError() == 0);
}

QByteArray IndexJson(const char* title, const char* revision = "r1") {
    return QByteArray("{\"title\":\"") + title + "\",\"format\":3,\"revision\":\"" + revision + "\"}";
}

/// A dictionary of one term bank (or two), its words made from `word`.
QString SmallDictionary(const QTemporaryDir& folder, const char* title, const char* word, bool two_banks = false,
                        const char* revision = "r1") {
    const QString path = folder.filePath(QString::fromUtf8(title) + QStringLiteral("-") + QString::fromUtf8(revision) +
                                         QStringLiteral(".zip"));
    QList<ZipFile> files{{QStringLiteral("index.json"), IndexJson(title, revision)},
                         {QStringLiteral("term_bank_1.json"),
                          QByteArray("[[\"") + word + "\",\"よみ\",\"n\",\"\",5,[\"first of " + title + "\"],1,\"\"]]"}};
    if (two_banks) {
        files.append({QStringLiteral("term_bank_2.json"),
                      QByteArray("[[\"") + word + "二\",\"よみに\",\"n\",\"\",5,[\"second of " + title + "\"],2,\"\"]]"});
    }
    WriteZip(path, files);
    return path;
}

std::string LibraryFolder(const QTemporaryDir& folder) {
    return folder.filePath(QStringLiteral("library")).toStdString();
}

std::string ReadAll(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

void WriteAll(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

std::vector<std::string> Titles(Dict::Library& library) {
    std::vector<std::string> titles;
    for (const Dict::DictionaryInfo& info : library.Dictionaries()) {
        titles.push_back(info.title);
    }
    return titles;
}

/// Three dictionaries (d1 "One", d2 "Two", d3 "Three"), the second switched off, in the order
/// Three, One, Two.
void MakeLibraryOfThree(const QTemporaryDir& folder) {
    Dict::Library library(LibraryFolder(folder));
    REQUIRE(library.Import(SmallDictionary(folder, "One", "一語").toStdString()).ok);
    REQUIRE(library.Import(SmallDictionary(folder, "Two", "二語").toStdString()).ok);
    REQUIRE(library.Import(SmallDictionary(folder, "Three", "三語").toStdString()).ok);
    REQUIRE(library.SetEnabled(2, false));
    REQUIRE(library.SetOrder({3, 1, 2}));
}

} // namespace

TEST_CASE("Dictionary library: no dictionary folder is removed when library.json is missing or unreadable",
          "[reader][dictionary][library-files]") {
    // What library.json is before the library opens: gone, empty, an object without a list, cut short.
    const char* const cases[] = {nullptr, "", "{}", "{\n  \"format\": 1,\n  \"nextId\": 4,\n  \"dictionaries\": [\n    {\"id\": 3"};
    for (const char* content : cases) {
        QTemporaryDir folder;
        MakeLibraryOfThree(folder);
        const fs::path root = LibraryFolder(folder);
        if (content == nullptr) {
            REQUIRE(fs::remove(root / "library.json"));
        } else {
            WriteAll(root / "library.json", content);
        }
        {
            Dict::Library library(root.string());
            // Every folder is still there and its dictionary listed again, in the order imported.
            CHECK(fs::exists(root / "d1" / "info.json"));
            CHECK(fs::exists(root / "d2" / "info.json"));
            CHECK(fs::exists(root / "d3" / "info.json"));
            CHECK(Titles(library) == std::vector<std::string>{"One", "Two", "Three"});
            CHECK(library.FindTerms({"二語"}).size() == 1);
            // The next import takes a number no folder has.
            const Dict::ImportResult four = library.Import(SmallDictionary(folder, "Four", "四語").toStdString());
            REQUIRE(four.ok);
            CHECK(four.id == 4);
        }
        // The unreadable file was kept beside the new one.
        if (content != nullptr) {
            CHECK(ReadAll(root / "library.json.damaged") == content);
        }
        Dict::Library again(root.string());
        CHECK(Titles(again) == std::vector<std::string>{"One", "Two", "Three", "Four"});
    }
}

TEST_CASE("Dictionary library: a dictionary whose files cannot be read stays listed and returns",
          "[reader][dictionary][library-files]") {
    QTemporaryDir folder;
    MakeLibraryOfThree(folder);
    const fs::path root = LibraryFolder(folder);
    fs::rename(root / "d1" / "info.json", root / "d1" / "info.json.away");
    {
        Dict::Library library(root.string());
        CHECK(Titles(library) == std::vector<std::string>{"Three", "Two"});
        // Another change is saved meanwhile.
        REQUIRE(library.SetEnabled(2, true));
        CHECK(ReadAll(root / "library.json").find("\"d1\"") != std::string::npos);
    }
    {
        Dict::Library library(root.string()); // an opening after that save
        CHECK(fs::exists(root / "d1" / "info.json.away"));
        CHECK(Titles(library) == std::vector<std::string>{"Three", "Two"});
    }
    fs::rename(root / "d1" / "info.json.away", root / "d1" / "info.json");
    Dict::Library library(root.string());
    CHECK(Titles(library) == std::vector<std::string>{"Three", "One", "Two"}); // back at its place
    CHECK(library.FindTerms({"一語"}).size() == 1);
}

TEST_CASE("Dictionary library: an unlisted folder is kept, a recorded removal is finished",
          "[reader][dictionary][library-files]") {
    QTemporaryDir folder;
    MakeLibraryOfThree(folder);
    const fs::path root = LibraryFolder(folder);
    // library.json as a save that stopped listing d2 wrote it, the program stopped before the
    // folder was removed; and d3 unlisted with no record of a removal.
    WriteAll(root / "library.json",
             "{\n  \"format\": 1,\n  \"nextId\": 4,\n  \"dictionaries\": [\n"
             "    {\"id\": 1, \"folder\": \"d1\", \"enabled\": true, \"title\": \"One\"}\n  ],\n"
             "  \"removing\": [\"d2\", \"../outside\", \"notes\"]\n}\n");
    fs::create_directories(root / "notes");
    {
        Dict::Library library(root.string());
        CHECK(Titles(library) == std::vector<std::string>{"One"});
        CHECK_FALSE(fs::exists(root / "d2"));
        CHECK(ReadAll(root / "library.json").find("removing") == std::string::npos); // finished: no longer recorded
        CHECK(fs::exists(root / "d3" / "info.json"));
        CHECK(fs::exists(root / "notes"));
        // The number of the kept folder is passed over.
        WriteAll(root / "library.json",
                 "{\n  \"format\": 1,\n  \"nextId\": 3,\n  \"dictionaries\": [\n"
                 "    {\"id\": 1, \"folder\": \"d1\", \"enabled\": true, \"title\": \"One\"}\n  ]\n}\n");
    }
    Dict::Library library(root.string());
    const Dict::ImportResult five = library.Import(SmallDictionary(folder, "Five", "五語").toStdString());
    REQUIRE(five.ok);
    CHECK(five.id == 4);
    CHECK(fs::exists(root / "d3" / "info.json"));
}

TEST_CASE("Dictionary library: a change that cannot be saved is refused and nothing is removed",
          "[reader][dictionary][library-files]") {
    QTemporaryDir folder;
    MakeLibraryOfThree(folder);
    const fs::path root = LibraryFolder(folder);
    const std::string saved = ReadAll(root / "library.json");
    Dict::Library library(root.string());
    // A folder where the new list is first written: no save can succeed.
    fs::create_directories(root / "library.json.new" / "in the way");

    CHECK_FALSE(library.SetEnabled(1, false));
    CHECK_FALSE(library.SetEnabled(std::vector<std::int64_t>{1, 3}, false));
    CHECK_FALSE(library.SetOrder({1, 2, 3}));
    CHECK_FALSE(library.Delete(3));
    CHECK_FALSE(library.Delete(std::vector<std::int64_t>{1, 2}));
    const Dict::ImportResult added = library.Import(SmallDictionary(folder, "Six", "六語").toStdString());
    CHECK_FALSE(added.ok);
    const Dict::ImportOptions replace{.replace_id = 1};
    CHECK_FALSE(library.Import(SmallDictionary(folder, "One", "一語新", false, "r2").toStdString(), replace).ok);

    // In memory and on disk as last saved.
    CHECK(ReadAll(root / "library.json") == saved);
    const std::vector<Dict::DictionaryInfo> now = library.Dictionaries();
    REQUIRE(now.size() == 3);
    CHECK(Titles(library) == std::vector<std::string>{"Three", "One", "Two"});
    CHECK(now[0].enabled);
    CHECK(now[1].enabled);
    CHECK_FALSE(now[2].enabled);
    CHECK(now[1].revision == "r1");
    for (const char* name : {"d1", "d2", "d3"}) {
        CHECK(fs::exists(root / name / "info.json"));
    }
    CHECK_FALSE(fs::exists(root / "d4"));
    CHECK(library.FindTerms({"一語"}).size() == 1);
    CHECK(library.FindTerms({"三語"}).size() == 1);

    // Once the list can be written, the same changes are made and the folder goes.
    fs::remove_all(root / "library.json.new");
    CHECK(library.SetEnabled(1, false));
    CHECK(library.Delete(3));
    CHECK_FALSE(fs::exists(root / "d3"));
    CHECK(Titles(library) == std::vector<std::string>{"One", "Two"});
    CHECK(ReadAll(root / "library.json").find("removing") == std::string::npos);
    Dict::Library again(root.string());
    CHECK(Titles(again) == std::vector<std::string>{"One", "Two"});
    CHECK_FALSE(again.Dictionaries()[0].enabled);
}

TEST_CASE("Zip: a directory cut short and a wrong checksum are refused", "[reader][dictionary][library-files]") {
    QTemporaryDir folder;
    const QByteArray bank1 = "[[\"古語\",\"こご\",\"n\",\"\",5,[\"old word\"],1,\"\"]]";
    const QByteArray bank2 = "[[\"新語\",\"しんご\",\"n\",\"\",5,[\"new word\"],2,\"\"]]";
    const QString whole = folder.filePath(QStringLiteral("whole.zip"));
    WriteZip(whole, {{QStringLiteral("index.json"), IndexJson("Zipped", "r2")},
                     {QStringLiteral("term_bank_1.json"), bank1},
                     {QStringLiteral("term_bank_2.json"), bank2, true}});
    const auto bytes_of = [](const QString& path) {
        QFile file(path);
        REQUIRE(file.open(QIODevice::ReadOnly));
        return file.readAll();
    };
    const auto write = [](const QString& path, const QByteArray& bytes) {
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(bytes);
    };
    const QByteArray good = bytes_of(whole);
    std::string error;
    {
        Dict::ZipArchive zip;
        REQUIRE(zip.Open(whole.toStdString(), error));
        CHECK(zip.Entries().size() == 3);
    }

    // The third directory record's signature damaged: the directory then reads as two records.
    QByteArray cut = good;
    const QByteArray central("PK\x01\x02", 4);
    int at = -1;
    for (int n = 0; n < 3; ++n) {
        at = cut.indexOf(central, at + 1);
        REQUIRE(at > 0);
    }
    cut[at] = 'X';
    const QString cut_path = folder.filePath(QStringLiteral("cut.zip"));
    write(cut_path, cut);
    {
        Dict::ZipArchive zip;
        CHECK_FALSE(zip.Open(cut_path.toStdString(), error));
    }

    // One byte of the stored bank changed: the directory is whole, the bank's checksum is not.
    QByteArray flipped = good;
    const int data_at = flipped.indexOf(bank2);
    REQUIRE(data_at > 0);
    flipped[data_at + 4] = flipped[data_at + 4] ^ 1;
    const QString flipped_path = folder.filePath(QStringLiteral("flipped.zip"));
    write(flipped_path, flipped);
    {
        Dict::ZipArchive zip;
        REQUIRE(zip.Open(flipped_path.toStdString(), error));
        std::string out;
        CHECK(zip.Read(*zip.Find("term_bank_1.json"), out));
        CHECK_FALSE(zip.Read(*zip.Find("term_bank_2.json"), out));
        CHECK(out.empty());
    }

    // Neither replaces the installed revision.
    const fs::path root = LibraryFolder(folder);
    Dict::Library library(root.string());
    REQUIRE(library.Import(SmallDictionary(folder, "Zipped", "旧語", true).toStdString()).ok);
    const Dict::ImportOptions replace{.replace_id = 1};
    for (const QString& damaged : {cut_path, flipped_path}) {
        const Dict::ImportResult result = library.Import(damaged.toStdString(), replace);
        CHECK_FALSE(result.ok);
        CHECK_FALSE(result.error.empty());
        const std::vector<Dict::DictionaryInfo> now = library.Dictionaries();
        REQUIRE(now.size() == 1);
        CHECK(now[0].revision == "r1");
        CHECK(now[0].terms == 2);
        CHECK(library.FindTerms({"旧語二"}).size() == 1);
        CHECK(fs::exists(root / "d1" / "info.json"));
    }
    // The whole file does.
    REQUIRE(library.Import(whole.toStdString(), replace).ok);
    CHECK(library.Dictionaries()[0].revision == "r2");
    CHECK(library.FindTerms({"新語"}).size() == 1);
}

TEST_CASE("Zip: folder records and ZIP64 archives are read", "[reader][dictionary][library-files]") {
    QTemporaryDir folder;
    const QList<ZipFile> files{{QStringLiteral("Foldered/"), {}},
                               {QStringLiteral("Foldered/index.json"), IndexJson("Foldered")},
                               {QStringLiteral("Foldered/img/"), {}},
                               {QStringLiteral("Foldered/term_bank_1.json"),
                                "[[\"畳語\",\"じょうご\",\"n\",\"\",5,[\"in a folder\"],1,\"\"]]"}};
    for (const bool zip64 : {false, true}) {
        const QString path = folder.filePath(zip64 ? QStringLiteral("folders64.zip") : QStringLiteral("folders.zip"));
        WriteZip(path, files, zip64);
        std::string error;
        Dict::ZipArchive zip;
        REQUIRE(zip.Open(path.toStdString(), error));
        CHECK(zip.Entries().size() == 2); // the files; the folder records are counted and passed by
        std::string out;
        REQUIRE(zip.Read(*zip.Find("Foldered/index.json"), out));
        CHECK(out == IndexJson("Foldered").toStdString());
        QTemporaryDir home;
        Dict::Library library(LibraryFolder(home));
        const Dict::ImportResult result = library.Import(path.toStdString());
        CHECK(result.ok);
        CHECK(result.terms == 1);
    }
}

TEST_CASE("Dictionary library: the index files have the bytes they always had", "[reader][dictionary][library-files]") {
    using namespace Dict::Format;
    QTemporaryDir folder;
    MakeLibraryOfThree(folder);
    const fs::path root = LibraryFolder(folder);
    Dict::Library library(root.string());
    library.Compact();
    // The index as it was built before it was written in sequence: the header, the buckets and
    // the postings copied into one block.
    const auto expected = [&](const char* keys_file) {
        struct Cursor {
            const KeyRecord* at;
            const KeyRecord* end;
            std::uint32_t dictionary;
        };
        const auto later = [](const Cursor& a, const Cursor& b) {
            return a.at->hash != b.at->hash ? a.at->hash > b.at->hash : a.dictionary > b.dictionary;
        };
        std::priority_queue<Cursor, std::vector<Cursor>, decltype(later)> queue(later);
        std::vector<std::string> files;
        const std::vector<Dict::DictionaryInfo> dictionaries = library.Dictionaries();
        files.reserve(dictionaries.size());
        for (const Dict::DictionaryInfo& info : dictionaries) {
            files.push_back(ReadAll(root / info.folder / keys_file));
            const std::string& file = files.back();
            Header header{};
            REQUIRE(file.size() >= sizeof header);
            std::memcpy(&header, file.data(), sizeof header);
            REQUIRE(file.size() >= sizeof header + header.count * sizeof(KeyRecord));
            const auto* records = reinterpret_cast<const KeyRecord*>(file.data() + sizeof header);
            if (header.count > 0) {
                queue.push(Cursor{records, records + header.count, static_cast<std::uint32_t>(info.id)});
            }
        }
        std::vector<Posting> postings;
        std::vector<std::pair<std::uint64_t, std::uint32_t>> groups;
        while (!queue.empty()) {
            Cursor cursor = queue.top();
            queue.pop();
            if (groups.empty() || groups.back().first != cursor.at->hash) {
                groups.emplace_back(cursor.at->hash, static_cast<std::uint32_t>(postings.size()));
            }
            postings.push_back(Posting{cursor.dictionary, cursor.at->item});
            if (++cursor.at < cursor.end) {
                queue.push(cursor);
            }
        }
        std::uint32_t buckets = 16;
        while (buckets < groups.size() + groups.size() / 2) {
            buckets <<= 1;
        }
        std::vector<IndexBucket> table(buckets, IndexBucket{0, 0, 0});
        for (std::size_t g = 0; g < groups.size(); ++g) {
            const std::uint32_t start = groups[g].second;
            const std::uint32_t stop =
                g + 1 < groups.size() ? groups[g + 1].second : static_cast<std::uint32_t>(postings.size());
            std::uint32_t at = static_cast<std::uint32_t>(groups[g].first) & (buckets - 1);
            while (table[at].count != 0) {
                at = (at + 1) & (buckets - 1);
            }
            table[at] = IndexBucket{groups[g].first, start, stop - start};
        }
        IndexHeader header{};
        std::memcpy(header.magic, IndexMagic, 8);
        header.version = Version;
        header.buckets = buckets;
        header.postings = postings.size();
        std::string bytes(sizeof header + table.size() * sizeof(IndexBucket) + postings.size() * sizeof(Posting), '\0');
        std::memcpy(bytes.data(), &header, sizeof header);
        std::memcpy(bytes.data() + sizeof header, table.data(), table.size() * sizeof(IndexBucket));
        if (!postings.empty()) {
            std::memcpy(bytes.data() + sizeof header + table.size() * sizeof(IndexBucket), postings.data(),
                        postings.size() * sizeof(Posting));
        }
        return bytes;
    };
    const std::string terms = ReadAll(root / "terms.idx");
    const std::string metas = ReadAll(root / "metas.idx");
    CHECK(terms.size() > sizeof(IndexHeader) + 16 * sizeof(IndexBucket));
    CHECK(terms == expected("keys.bin"));
    CHECK(metas == expected("meta_keys.bin"));
    CHECK(library.Uncovered() == 0);
    CHECK(library.FindTerms({"三語"}).size() == 1);
}

TEST_CASE("Dictionary library: a meta dictionary's rows say whether it is pitch or frequency",
          "[reader][dictionary][library-files]") {
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const auto meta = [&](const char* title, const QByteArray& rows) {
        const QString path = folder.filePath(QString::fromUtf8(title) + QStringLiteral(".zip"));
        WriteZip(path, {{QStringLiteral("index.json"), IndexJson(title, "r1")},
                        {QStringLiteral("term_meta_bank_1.json"), rows}});
        return path.toStdString();
    };
    const fs::path root = LibraryFolder(folder);
    {
        Dict::Library library(root.string());
        // Neither title nor description says pitch: the rows do.
        REQUIRE(library.Import(meta("NHK", R"([["橋","pitch",{"reading":"はし","pitches":[{"position":1}]}],)"
                                           R"(["箸","pitch",{"reading":"はし","pitches":[{"position":0}]}]])")).ok);
        REQUIRE(library.Import(meta("Counts", R"([["橋","freq",120],["箸","freq",900]])")).ok);
        REQUIRE(library.Import(SmallDictionary(folder, "Words", "語").toStdString()).ok);
        const std::vector<Dict::DictionaryInfo> now = library.Dictionaries();
        REQUIRE(now.size() == 3);
        CHECK(now[0].meta_mode == "pitch");
        CHECK(now[1].meta_mode == "freq");
        CHECK(now[2].meta_mode.empty());
    }
    // Opened again from its files, as an older import is.
    Dict::Library again(root.string());
    CHECK(again.Dictionaries()[0].meta_mode == "pitch");
    CHECK(again.Dictionaries()[1].meta_mode == "freq");
}

TEST_CASE("Zip: a deflated bank whose recorded CRC is wrong is still read", "[reader][dictionary][library-files]") {
    // As in two published pitch dictionaries (NHK 2016, 大辞泉): term_meta_bank_1.json inflates to
    // its stated size and is valid, but the CRC in both headers is another file's.
    QTemporaryDir folder;
    const QByteArray bank = R"([["橋","pitch",{"reading":"はし","pitches":[{"position":1}]}]])";
    const QString path = folder.filePath(QStringLiteral("wrong-crc.zip"));
    WriteZip(path, {{QStringLiteral("index.json"), IndexJson("WrongCrc", "r1")},
                    {QStringLiteral("term_meta_bank_1.json"), bank}});
    QFile file(path);
    REQUIRE(file.open(QIODevice::ReadOnly));
    QByteArray bytes = file.readAll();
    file.close();
    const quint32 crc = static_cast<quint32>(crc32(0L, reinterpret_cast<const Bytef*>(bank.constData()), bank.size()));
    const QByteArray right(reinterpret_cast<const char*>(&crc), 4);
    const quint32 other = crc ^ 0x5A5A5A5Au;
    const QByteArray wrong(reinterpret_cast<const char*>(&other), 4);
    REQUIRE(bytes.count(right) >= 2); // the local header, the central directory, any data descriptor
    bytes.replace(right, wrong);
    REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(bytes);
    file.close();

    std::string error;
    Dict::ZipArchive zip;
    REQUIRE(zip.Open(path.toStdString(), error));
    std::string out;
    REQUIRE(zip.Read(*zip.Find("term_meta_bank_1.json"), out));
    CHECK(out == bank.toStdString());

    Dict::Library library(LibraryFolder(folder));
    const Dict::ImportResult result = library.Import(path.toStdString());
    CHECK(result.ok);
    CHECK(library.Dictionaries().at(0).meta_mode == "pitch");
}

TEST_CASE("Dictionary JSON: a value ends where a byte-by-byte reading says", "[reader][dictionary][library-files]") {
    const auto plain = [](const std::string& text) -> std::ptrdiff_t {
        int depth = 0;
        bool in_string = false;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (in_string) {
                if (c == '\\') {
                    ++i;
                } else if (c == '"') {
                    in_string = false;
                }
            } else if (c == '"') {
                in_string = true;
            } else if (c == '[' || c == '{') {
                ++depth;
            } else if ((c == ']' || c == '}') && --depth == 0) {
                return static_cast<std::ptrdiff_t>(i) + 1;
            }
        }
        return -1;
    };
    std::uint32_t state = 7;
    const auto random = [&state](std::uint32_t below) {
        state = state * 1664525u + 1013904223u;
        return (state >> 8) % below;
    };
    int whole = 0;
    for (int round = 0; round < 40000; ++round) {
        std::string text = "[";
        const std::uint32_t pieces = random(60);
        for (std::uint32_t i = 0; i < pieces; ++i) {
            switch (random(6)) {
            case 0: text += "{\"a\":"; break;
            case 1: text += "["; break;
            case 2: text += random(2) != 0 ? "]" : "}"; break;
            case 3: text += "\"" + std::string(random(70), 'x') + std::string(random(4) * 2, '\\') + "\\\"]}\""; break;
            case 4: text += "\"\xE6\x97\xA5[{" + std::string(random(6) * 2, '\\') + "\""; break;
            default: text += ",12 "; break;
            }
        }
        text += random(4) != 0 ? std::string(70, ']') : std::string();
        const std::ptrdiff_t expected = plain(text);
        std::ptrdiff_t found = -1;
        // A copy of its own length, so that a read past the end is one past an allocation.
        const std::vector<char> copy(text.begin(), text.end());
        try {
            found = Dict::Json::ValueEnd(copy.data(), copy.data() + copy.size()) - copy.data();
        } catch (const Dict::Json::Malformed&) {
        }
        whole += found > 0 ? 1 : 0;
        if (found != expected) {
            FAIL(text << ": " << found << " instead of " << expected);
        }
    }
    REQUIRE(whole > 20000);
}

TEST_CASE("Library: another revision takes the installed dictionary's place", "[reader][dictionary][library-files]") {
    QTemporaryDir folder;
    const fs::path root = fs::path(folder.path().toStdString()) / "library";
    Dict::Library library(root.string());
    REQUIRE(library.Import(SmallDictionary(folder, "One", "一語").toStdString()).ok);
    REQUIRE(library.Import(SmallDictionary(folder, "Two", "二語").toStdString()).ok);
    REQUIRE(library.SetEnabled(1, false));

    const std::string later = SmallDictionary(folder, "One", "一語新", false, "r2").toStdString();
    const Dict::ImportResult refused = library.Import(later);
    CHECK_FALSE(refused.ok);
    CHECK(refused.already_there);
    CHECK(refused.same_title_id == 1);
    CHECK(refused.newer);
    CHECK(library.Dictionaries()[0].revision == "r1");

    const Dict::ImportResult replaced = library.Import(later, {.replace_same_title = true});
    REQUIRE(replaced.ok);
    CHECK_FALSE(replaced.already_there);
    CHECK(replaced.older_edition_id == 0);
    CHECK(Titles(library) == std::vector<std::string>{"One", "Two"});
    CHECK(library.Dictionaries()[0].revision == "r2");
    CHECK_FALSE(library.Dictionaries()[0].enabled);

    // The same revision again is not another one; a title that is not installed is imported.
    const Dict::ImportResult same = library.Import(later);
    CHECK(same.already_there);
    CHECK_FALSE(same.newer);
    CHECK(library.Import(SmallDictionary(folder, "Three", "三語").toStdString(), {.replace_same_title = true}).ok);
    CHECK(Titles(library) == std::vector<std::string>{"One", "Two", "Three"});
}

TEST_CASE("Library: a later edition with its date in the title", "[reader][dictionary][library-files]") {
    CHECK(Dict::TitleWithoutDate("Jitendex.org [2026-11-23]") == "Jitendex.org");
    CHECK(Dict::TitleWithoutDate("JMdict (2026.11.23)") == "JMdict");
    CHECK(Dict::TitleWithoutDate("JMdict 20261123") == "JMdict");
    CHECK(Dict::TitleWithoutDate("大辞林 第四版") == "大辞林 第四版");
    CHECK(Dict::TitleWithoutDate("Words 12345678") == "Words 12345678");
    CHECK(Dict::TitleWithoutDate("2026-11-23") == "2026-11-23");
    CHECK(Dict::TitleWithoutDate("") == "");

    QTemporaryDir folder;
    const fs::path root = fs::path(folder.path().toStdString()) / "library";
    Dict::Library library(root.string());
    REQUIRE(library.Import(SmallDictionary(folder, "Words [2025-06-01]", "一語").toStdString()).ok);
    REQUIRE(library.Import(SmallDictionary(folder, "Two", "二語").toStdString()).ok);
    const Dict::ImportResult later = library.Import(SmallDictionary(folder, "Words [2026-11-23]", "一語新").toStdString());
    REQUIRE(later.ok);
    CHECK(later.older_edition_id == 1);
    REQUIRE(library.TakePlace(later.id, later.older_edition_id));
    CHECK(Titles(library) == std::vector<std::string>{"Words [2026-11-23]", "Two"});
    CHECK_FALSE(fs::exists(root / "d1"));
    CHECK_FALSE(library.TakePlace(later.id, 99));
    CHECK_FALSE(library.TakePlace(later.id, later.id));
    Dict::Library again(root.string());
    CHECK(Titles(again) == std::vector<std::string>{"Words [2026-11-23]", "Two"});
}
