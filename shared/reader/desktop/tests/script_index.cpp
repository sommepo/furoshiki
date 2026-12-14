// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the PCSX2 Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include "reader/desktop/script_index.h"
#include "reader/desktop/tests/test_util.h"

using namespace ReaderApp;
using namespace ReaderApp::Scripts;

namespace {

const QByteArray MadeUp = "-- reader: no hooks\n-- reader: title 作り話\n"
                          "-- reader: reads The message window\n"
                          "-- reader: version " + QByteArray(Reader::ConsoleTraits::Test::ScriptGame) +
                          "\nlocal x = 1\n";
const QByteArray MadeUpNewer = MadeUp + "local y = 2\n";
const QByteArray Table = "あいうえお\n";

QJsonObject FileJson(const QString& name, const QByteArray& bytes) {
    return {{QStringLiteral("file"), name},
            {QStringLiteral("sha256"), Sha256(bytes)},
            {QStringLiteral("size"), bytes.size()}};
}

QByteArray IndexJson(const QByteArray& script, bool with_table = false, int api = 1) {
    QJsonObject entry = FileJson((TestScriptGame + QStringLiteral(".lua")), script);
    entry.insert(QStringLiteral("id"), TestScriptGame);
    entry.insert(QStringLiteral("title"), Q(u"作り話"));
    entry.insert(QStringLiteral("reads"), QStringLiteral("The message window"));
    entry.insert(QStringLiteral("version"), TestScriptGame);
    entry.insert(QStringLiteral("api"), api);
    if (with_table) {
        entry.insert(QStringLiteral("data"),
                     QJsonArray{FileJson((TestScriptGame + QStringLiteral(".charset")), Table)});
    }
    return QJsonDocument(QJsonObject{{QStringLiteral("format"), 1},
                                     {QStringLiteral("system"), QString::fromLatin1(Reader::ConsoleTraits::ScriptSystem)},
                                     {QStringLiteral("scripts"), QJsonArray{entry}}})
        .toJson();
}

Entry EntryOf(const QByteArray& json) {
    const auto index = ParseIndex(json);
    REQUIRE(index.has_value());
    REQUIRE(index->entries.size() == 1);
    return index->entries.first();
}

void WriteTo(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

} // namespace

TEST_CASE("Scripts: the published list is read", "[reader][scripts]") {
    const Entry entry = EntryOf(IndexJson(MadeUp, true));
    REQUIRE(entry.id == TestScriptGame);
    REQUIRE(entry.title == Q(u"作り話"));
    REQUIRE(entry.script.file == (TestScriptGame + QStringLiteral(".lua")));
    REQUIRE(entry.script.sha256 == Sha256(MadeUp));
    REQUIRE(entry.script.size == MadeUp.size());
    REQUIRE(entry.data.size() == 1);
    REQUIRE(entry.data.first().file == (TestScriptGame + QStringLiteral(".charset")));

    QString error;
    REQUIRE_FALSE(ParseIndex("not json", &error).has_value());
    REQUIRE_FALSE(error.isEmpty());
    // A format from a later app is refused, not half read.
    REQUIRE_FALSE(ParseIndex(R"({"format": 2, "scripts": []})", &error).has_value());

    // An entry whose file is not its game's script, or a path, is passed over.
    QJsonObject root = QJsonDocument::fromJson(IndexJson(MadeUp)).object();
    QJsonArray scripts = root.value(QStringLiteral("scripts")).toArray();
    QJsonObject wrong = scripts.first().toObject();
    wrong.insert(QStringLiteral("file"), (QStringLiteral("../") + TestScriptGame + QStringLiteral(".lua")));
    QJsonObject other = scripts.first().toObject();
    other.insert(QStringLiteral("id"), TestOtherScriptGame);
    root.insert(QStringLiteral("scripts"), QJsonArray{wrong, other});
    const auto index = ParseIndex(QJsonDocument(root).toJson());
    REQUIRE(index.has_value());
    REQUIRE(index->entries.isEmpty());
}

TEST_CASE("Scripts: a list's engine scripts are read and installed as scripts are", "[reader][scripts]") {
    const QByteArray source = "-- reader: no hooks\n-- reader: engine made-up\n-- reader: modules A B\nlocal x = 1\n";
    QJsonObject root = QJsonDocument::fromJson(IndexJson(MadeUp)).object();
    QJsonObject engine{{QStringLiteral("engine"), QStringLiteral("made-up")},
                       {QStringLiteral("reads"), QStringLiteral("Dialogue")},
                       {QStringLiteral("api"), 1},
                       {QStringLiteral("file"), QStringLiteral("engine-made-up.lua")},
                       {QStringLiteral("sha256"), Sha256(source)},
                       {QStringLiteral("size"), source.size()}};
    // One whose file is not named after it, and one whose name is not an engine's, are passed over.
    QJsonObject misnamed = engine;
    misnamed.insert(QStringLiteral("file"), QStringLiteral("engine-other.lua"));
    QJsonObject capitals = engine;
    capitals.insert(QStringLiteral("engine"), QStringLiteral("Made_Up"));
    root.insert(QStringLiteral("engines"), QJsonArray{engine, misnamed, capitals});
    const auto index = ParseIndex(QJsonDocument(root).toJson());
    REQUIRE(index.has_value());
    REQUIRE(index->entries.size() == 1); // the game's script is still the only game
    REQUIRE(index->engines.size() == 1);
    const Entry entry = index->engines.first();
    REQUIRE(entry.id == QStringLiteral("engine-made-up"));
    REQUIRE(IsEngineId(entry.id));
    REQUIRE_FALSE(IsEngineId(QStringLiteral("engine-")));
    REQUIRE_FALSE(IsEngineId(TestScriptGame));

    QTemporaryDir dir;
    Folder folder(dir.path());
    REQUIRE(StateOf(entry, folder.Script(entry.id), std::nullopt, folder.Recorded(entry.id)) == State::NotInstalled);
    REQUIRE(StateOf(entry, std::nullopt, source, {}) == State::Installed); // the app comes with it
    QString error;
    REQUIRE(folder.Install(entry, {{entry.script.file, source}}, &error));
    REQUIRE(QFile::exists(dir.filePath(QStringLiteral("engine-made-up.lua"))));
    REQUIRE(StateOf(entry, folder.Script(entry.id), std::nullopt, folder.Recorded(entry.id)) == State::Installed);
}

TEST_CASE("Scripts: which files a script may be or ask for", "[reader][scripts]") {
    REQUIRE(IdOfFile((TestScriptGame + QStringLiteral(".lua"))) == TestScriptGame);
    REQUIRE(IdOfFile((TestScriptGame + QStringLiteral(".charset"))) == TestScriptGame);
    REQUIRE(IdOfFile((TestScriptGame + QStringLiteral(".table.bin"))) == TestScriptGame);
    REQUIRE_FALSE(IdOfFile(QStringLiteral(".installed.json")).has_value());
    REQUIRE_FALSE(IdOfFile((TestScriptGame + QStringLiteral("..lua"))).has_value());
    REQUIRE_FALSE(IdOfFile((QStringLiteral("../") + TestScriptGame + QStringLiteral(".lua"))).has_value());
    REQUIRE_FALSE(IdOfFile(TestScriptGame).has_value());
    REQUIRE_FALSE(IdOfFile(QStringLiteral("notes.txt")).has_value());
}

TEST_CASE("Scripts: the API a script needs", "[reader][scripts]") {
    REQUIRE(ApiOf(QString::fromUtf8(MadeUp)) == 1);
    REQUIRE(ApiOf(QStringLiteral("-- reader: title x\n-- reader: api 3\nlocal x\n")) == 3);
    // Only the comments at the top say anything.
    REQUIRE(ApiOf(QStringLiteral("local x\n-- reader: api 3\n")) == 1);
}

TEST_CASE("Scripts: how the list's script compares with what the app has", "[reader][scripts]") {
    const Entry entry = EntryOf(IndexJson(MadeUpNewer));
    const QString old_sha = Sha256(MadeUp);
    REQUIRE(StateOf(entry, std::nullopt, std::nullopt, {}) == State::NotInstalled);
    REQUIRE(StateOf(entry, MadeUpNewer, std::nullopt, {}) == State::Installed);
    REQUIRE(StateOf(entry, std::nullopt, MadeUpNewer, {}) == State::Installed);
    // The app comes with an older one; one installed from the list earlier, unchanged.
    REQUIRE(StateOf(entry, std::nullopt, MadeUp, {}) == State::Update);
    REQUIRE(StateOf(entry, MadeUp, std::nullopt, old_sha) == State::Update);
    // Local custom script, or an index-installed script that was modified locally.
    REQUIRE(StateOf(entry, MadeUp, std::nullopt, {}) == State::Own);
    REQUIRE(StateOf(entry, MadeUp + "-- mine\n", std::nullopt, old_sha) == State::Own);
    REQUIRE(StateOf(entry, MadeUp + "-- mine\n", MadeUpNewer, {}) == State::Own);
    REQUIRE(StateOf(EntryOf(IndexJson(MadeUp, false, Api + 1)), std::nullopt, std::nullopt, {}) ==
            State::TooNew);
}

TEST_CASE("Scripts: installing from the list, updating, removing", "[reader][scripts]") {
    QTemporaryDir dir;
    const QString path = dir.path() + QStringLiteral("/profiles"); // made when first needed
    Folder folder(path);
    const Entry entry = EntryOf(IndexJson(MadeUp, true));
    QString error;

    // A file that is not the one the list names is refused, and nothing is written.
    REQUIRE_FALSE(folder.Install(entry,
                                 {{(TestScriptGame + QStringLiteral(".lua")), MadeUpNewer},
                                  {(TestScriptGame + QStringLiteral(".charset")), Table}},
                                 &error));
    REQUIRE_FALSE(error.isEmpty());
    REQUIRE_FALSE(folder.Script(TestScriptGame).has_value());
    // So is a list without the data file fetched.
    REQUIRE_FALSE(folder.Install(entry, {{(TestScriptGame + QStringLiteral(".lua")), MadeUp}}, &error));

    REQUIRE(folder.Install(entry,
                           {{(TestScriptGame + QStringLiteral(".lua")), MadeUp},
                            {(TestScriptGame + QStringLiteral(".charset")), Table}},
                           &error));
    REQUIRE(folder.Script(TestScriptGame) == MadeUp);
    REQUIRE(QFile::exists(path + (QStringLiteral("/") + TestScriptGame + QStringLiteral(".charset"))));
    REQUIRE(folder.Recorded(TestScriptGame) == Sha256(MadeUp));
    REQUIRE(StateOf(entry, folder.Script(entry.id), std::nullopt, folder.Recorded(entry.id)) ==
            State::Installed);

    // The list moves on: an update, and installing it.
    const Entry newer = EntryOf(IndexJson(MadeUpNewer));
    REQUIRE(StateOf(newer, folder.Script(entry.id), std::nullopt, folder.Recorded(entry.id)) ==
            State::Update);
    REQUIRE(folder.Install(newer, {{(TestScriptGame + QStringLiteral(".lua")), MadeUpNewer}}, &error));
    REQUIRE(folder.Script(entry.id) == MadeUpNewer);

    // Removing takes the script and what came with it from the list.
    REQUIRE(folder.Install(entry,
                           {{(TestScriptGame + QStringLiteral(".lua")), MadeUp},
                            {(TestScriptGame + QStringLiteral(".charset")), Table}},
                           &error));
    REQUIRE(folder.Remove(entry.id));
    REQUIRE_FALSE(folder.Script(entry.id).has_value());
    REQUIRE_FALSE(QFile::exists(path + (QStringLiteral("/") + TestScriptGame + QStringLiteral(".charset"))));
    REQUIRE(folder.Recorded(entry.id).isEmpty());
    REQUIRE_FALSE(folder.Remove(entry.id));
}

TEST_CASE("Scripts: an update that fails or stops half way leaves the old script with its old data",
          "[reader][scripts]") {
    QTemporaryDir dir;
    const QString path = dir.path() + QStringLiteral("/profiles");
    const QString lua = path + u'/' + TestScriptGame + QStringLiteral(".lua");
    const QString table = path + u'/' + TestScriptGame + QStringLiteral(".charset");
    const QString record = path + QStringLiteral("/.installed.json");
    const auto read = [](const QString& file) {
        QFile in(file);
        return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray("<none>");
    };
    // The list's first revision installed, then the table changed by the user.
    const QByteArray old_table = "かきくけこ\n";
    QJsonObject old_list = QJsonDocument::fromJson(IndexJson(MadeUp, true)).object();
    {
        QJsonArray scripts = old_list.value(QStringLiteral("scripts")).toArray();
        QJsonObject script = scripts[0].toObject();
        script.insert(QStringLiteral("data"), QJsonArray{FileJson(TestScriptGame + QStringLiteral(".charset"), old_table)});
        scripts[0] = script;
        old_list.insert(QStringLiteral("scripts"), scripts);
    }
    const Entry old_entry = EntryOf(QJsonDocument(old_list).toJson());
    const Entry new_entry = EntryOf(IndexJson(MadeUpNewer, true));
    const QHash<QString, QByteArray> new_files{{TestScriptGame + QStringLiteral(".lua"), MadeUpNewer},
                                               {TestScriptGame + QStringLiteral(".charset"), Table}};
    QString error;
    {
        Folder folder(path);
        REQUIRE(folder.Install(old_entry,
                               {{TestScriptGame + QStringLiteral(".lua"), MadeUp},
                                {TestScriptGame + QStringLiteral(".charset"), old_table}},
                               &error));
    }
    const QByteArray record_before = read(record);
    const auto as_before = [&] {
        const Folder started(path); // a start: what an install left unfinished is undone
        CHECK(read(lua) == MadeUp);
        CHECK(read(table) == old_table);
        CHECK(read(record) == record_before);
        CHECK_FALSE(QFileInfo::exists(path + QStringLiteral("/.update")));
        CHECK(started.Recorded(TestScriptGame) == Sha256(MadeUp));
    };

    SECTION("the script cannot be written after the data was") {
        // The data file is switched in, then the script's own switch fails.
        Folder::test_fault = [](const QString& step) { return step == QStringLiteral("switch:") + TestScriptGame + QStringLiteral(".lua"); };
        Folder folder(path);
        const bool installed = folder.Install(new_entry, new_files, &error);
        Folder::test_fault = nullptr;
        REQUIRE_FALSE(installed);
        REQUIRE_FALSE(error.isEmpty());
        as_before();
    }
    SECTION("the record cannot be written after the files were") {
        REQUIRE(QFile::rename(record, record + QStringLiteral(".aside")));
        REQUIRE(QDir().mkpath(record + QStringLiteral("/in the way")));
        Folder folder(path);
        REQUIRE_FALSE(folder.Install(new_entry, new_files, &error));
        CHECK(read(lua) == MadeUp);
        CHECK(read(table) == old_table);
        REQUIRE(QDir(record).removeRecursively());
        REQUIRE(QFile::rename(record + QStringLiteral(".aside"), record));
        as_before();
    }
    // The program stopped during an update: the folder as each step leaves it, then a start.
    const QString work = path + QStringLiteral("/.update");
    const auto journal = [&](bool done) {
        const QJsonObject before = QJsonDocument::fromJson(record_before).object().value(TestScriptGame).toObject();
        WriteTo(work + QStringLiteral("/journal.json"),
                QJsonDocument(QJsonObject{{QStringLiteral("id"), TestScriptGame},
                                          {QStringLiteral("files"),
                                           QJsonArray{TestScriptGame + QStringLiteral(".charset"),
                                                      TestScriptGame + QStringLiteral(".lua")}},
                                          {QStringLiteral("added"), QJsonArray{}},
                                          {QStringLiteral("record_before"), before},
                                          {QStringLiteral("done"), done}})
                    .toJson());
    };
    const auto stage = [&] {
        REQUIRE(QDir().mkpath(work + QStringLiteral("/new")));
        REQUIRE(QDir().mkpath(work + QStringLiteral("/old")));
        WriteTo(work + QStringLiteral("/new/") + TestScriptGame + QStringLiteral(".charset"), Table);
        WriteTo(work + QStringLiteral("/new/") + TestScriptGame + QStringLiteral(".lua"), MadeUpNewer);
    };
    const auto switch_in = [&](const QString& name) {
        REQUIRE(QFile::rename(path + u'/' + name, work + QStringLiteral("/old/") + name));
        REQUIRE(QFile::rename(work + QStringLiteral("/new/") + name, path + u'/' + name));
    };
    SECTION("stopped while the new files were being staged") {
        stage();
        as_before();
    }
    SECTION("stopped after the data file was switched") {
        stage();
        journal(false);
        switch_in(TestScriptGame + QStringLiteral(".charset"));
        REQUIRE(read(table) == Table);
        as_before();
    }
    SECTION("stopped between a file's two renames") {
        stage();
        journal(false);
        switch_in(TestScriptGame + QStringLiteral(".charset"));
        REQUIRE(QFile::rename(lua, work + QStringLiteral("/old/") + TestScriptGame + QStringLiteral(".lua")));
        as_before();
    }
    SECTION("stopped after the record was written") {
        stage();
        journal(false);
        switch_in(TestScriptGame + QStringLiteral(".charset"));
        switch_in(TestScriptGame + QStringLiteral(".lua"));
        QJsonObject root = QJsonDocument::fromJson(record_before).object();
        root.insert(TestScriptGame, QJsonObject{{QStringLiteral("sha256"), Sha256(MadeUpNewer)},
                                                {QStringLiteral("data"), QJsonArray{TestScriptGame + QStringLiteral(".charset")}}});
        WriteTo(record, QJsonDocument(root).toJson(QJsonDocument::Indented));
        as_before();
    }
    SECTION("stopped once everything was in place") {
        stage();
        journal(false);
        switch_in(TestScriptGame + QStringLiteral(".charset"));
        switch_in(TestScriptGame + QStringLiteral(".lua"));
        journal(true);
        Folder folder(path);
        CHECK(read(lua) == MadeUpNewer);
        CHECK(read(table) == Table);
        CHECK_FALSE(QFileInfo::exists(work));
    }
    SECTION("a new game's files stopped half way are taken out again") {
        // No script of the game before: the files that were new go, nothing is put back.
        REQUIRE(Folder(path).Remove(TestScriptGame));
        stage();
        WriteTo(work + QStringLiteral("/journal.json"),
                QJsonDocument(QJsonObject{{QStringLiteral("id"), TestScriptGame},
                                          {QStringLiteral("files"),
                                           QJsonArray{TestScriptGame + QStringLiteral(".charset"),
                                                      TestScriptGame + QStringLiteral(".lua")}},
                                          {QStringLiteral("added"),
                                           QJsonArray{TestScriptGame + QStringLiteral(".charset"),
                                                      TestScriptGame + QStringLiteral(".lua")}},
                                          {QStringLiteral("done"), false}})
                    .toJson());
        REQUIRE(QFile::rename(work + QStringLiteral("/new/") + TestScriptGame + QStringLiteral(".charset"), table));
        Folder folder(path);
        CHECK_FALSE(QFileInfo::exists(table));
        CHECK_FALSE(QFileInfo::exists(lua));
        CHECK_FALSE(QFileInfo::exists(work));
        CHECK(folder.Recorded(TestScriptGame).isEmpty());
    }
    SECTION("the update itself") {
        Folder folder(path);
        REQUIRE(folder.Install(new_entry, new_files, &error));
        CHECK(read(lua) == MadeUpNewer);
        CHECK(read(table) == Table);
        CHECK(folder.Recorded(TestScriptGame) == Sha256(MadeUpNewer));
        CHECK_FALSE(QFileInfo::exists(work));
    }
}

TEST_CASE("Scripts: a game's names dictionary comes with its script", "[reader][scripts]") {
    QTemporaryDir dir;
    Folder folder(dir.path());
    const QByteArray names = "PK made-up names";
    QJsonObject index = QJsonDocument::fromJson(IndexJson(MadeUp)).object();
    QJsonArray scripts = index.value(QStringLiteral("scripts")).toArray();
    QJsonObject script = scripts.at(0).toObject();
    script.insert(QStringLiteral("names"), FileJson(QStringLiteral("names-made-up.zip"), names));
    scripts[0] = script;
    index.insert(QStringLiteral("scripts"), scripts);
    const Entry entry = EntryOf(QJsonDocument(index).toJson());
    REQUIRE(entry.names.has_value());
    REQUIRE(entry.names->file == QStringLiteral("names-made-up.zip"));
    REQUIRE(folder.NeedsNames(entry));

    // Without the names fetched, the script goes in all the same.
    QString error;
    REQUIRE(folder.Install(entry, {{(TestScriptGame + QStringLiteral(".lua")), MadeUp}}, &error));
    REQUIRE(folder.NeedsNames(entry));
    // Names that are not the list's are refused; the list's are written.
    REQUIRE_FALSE(folder.InstallNames(entry, "other", &error));
    REQUIRE(folder.InstallNames(entry, names, &error));
    REQUIRE_FALSE(folder.NeedsNames(entry));
    REQUIRE(QFile::exists(dir.path() + QStringLiteral("/names-made-up.zip")));

    // A names file that is not one is passed over; the script is still listed.
    script.insert(QStringLiteral("names"), FileJson(QStringLiteral("../names.zip"), names));
    scripts[0] = script;
    index.insert(QStringLiteral("scripts"), scripts);
    REQUIRE_FALSE(EntryOf(QJsonDocument(index).toJson()).names.has_value());
    REQUIRE(IsNamesFile(QStringLiteral("names-steins-gate.zip")));
    REQUIRE_FALSE(IsNamesFile(QStringLiteral("names-Steins.zip")));
    REQUIRE_FALSE(IsNamesFile(QStringLiteral("ULJM05718.zip")));
}

TEST_CASE("Scripts: installing files the user chose", "[reader][scripts]") {
    QTemporaryDir source;
    QTemporaryDir dir;
    Folder folder(dir.path());
    const QString script = source.path() + (QStringLiteral("/") + TestScriptGame + QStringLiteral(".lua"));
    const QString table = source.path() + (QStringLiteral("/") + TestScriptGame + QStringLiteral(".charset"));
    const QString stray = source.path() + QStringLiteral("/my script.lua");
    const QString binary = source.path() + (QStringLiteral("/") + TestOtherScriptGame + QStringLiteral(".lua"));
    WriteTo(script, MadeUp);
    WriteTo(table, Table);
    WriteTo(stray, MadeUp);
    WriteTo(binary, QByteArray("\xff\xfe\x00\x01", 4));

    // Importing a local file over an index-installed script marks it as a custom script.
    const Entry entry = EntryOf(IndexJson(MadeUpNewer));
    QString error;
    REQUIRE(folder.Install(entry, {{(TestScriptGame + QStringLiteral(".lua")), MadeUpNewer}}, &error));

    const QStringList installed = folder.InstallFiles({script, table, stray, binary}, &error);
    REQUIRE(installed == QStringList{TestScriptGame});
    REQUIRE(error.contains(QStringLiteral("my script.lua")));
    REQUIRE(error.contains((TestOtherScriptGame + QStringLiteral(".lua"))));
    REQUIRE(folder.Script(TestScriptGame) == MadeUp);
    REQUIRE(QFile::exists(dir.path() + (QStringLiteral("/") + TestScriptGame + QStringLiteral(".charset"))));
    REQUIRE_FALSE(QFile::exists(dir.path() + (QStringLiteral("/") + TestOtherScriptGame + QStringLiteral(".lua"))));
    REQUIRE(folder.Recorded(TestScriptGame).isEmpty());
    REQUIRE(StateOf(entry, folder.Script(entry.id), std::nullopt, folder.Recorded(entry.id)) ==
            State::Own);
}
