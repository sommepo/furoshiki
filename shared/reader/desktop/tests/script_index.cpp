// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the PCSX2 Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

// The script store in Qt's types. Its rules are tested in shared/scripts/tests/script_store.cpp:
// here everything has to come through whole, for this console's games.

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

const QByteArray MadeUp = "-- reader: title 作り話\nlocal x = 1\n";
const QByteArray Table = "あいうえお\n";
const QByteArray Names = QByteArray("PK\0made-up\xFF", 11);

QJsonObject FileJson(const QString& name, const QByteArray& bytes) {
    return {{QStringLiteral("file"), name},
            {QStringLiteral("sha256"), Sha256(bytes)},
            {QStringLiteral("size"), bytes.size()}};
}

QByteArray IndexJson() {
    QJsonObject entry = FileJson(TestScriptGame + QStringLiteral(".lua"), MadeUp);
    entry.insert(QStringLiteral("id"), TestScriptGame);
    entry.insert(QStringLiteral("title"), Q(u"作り話"));
    entry.insert(QStringLiteral("reads"), QStringLiteral("The message window"));
    entry.insert(QStringLiteral("version"), QStringLiteral("1.00"));
    entry.insert(QStringLiteral("api"), 2);
    entry.insert(QStringLiteral("data"), QJsonArray{FileJson(TestScriptGame + QStringLiteral(".charset"), Table)});
    entry.insert(QStringLiteral("names"), FileJson(QStringLiteral("names-made-up.zip"), Names));
    QJsonObject engine = FileJson(QStringLiteral("engine-made-up.lua"), MadeUp);
    engine.insert(QStringLiteral("engine"), QStringLiteral("made-up"));
    return QJsonDocument(QJsonObject{{QStringLiteral("format"), 1},
                                     {QStringLiteral("system"), QStringLiteral("PS2")},
                                     {QStringLiteral("scripts"), QJsonArray{entry}},
                                     {QStringLiteral("engines"), QJsonArray{engine}}})
        .toJson();
}

QByteArray Read(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<none>");
}

void WriteTo(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
}

} // namespace

TEST_CASE("Scripts: a list is read, and its script installed and removed", "[reader][scripts]") {
    QString error;
    REQUIRE_FALSE(ParseIndex("not json", &error));
    REQUIRE_FALSE(error.isEmpty());
    const auto index = ParseIndex(IndexJson());
    REQUIRE(index);
    REQUIRE(index->system == QStringLiteral("PS2"));
    REQUIRE(index->engines.size() == 1);
    REQUIRE(IsEngineId(index->engines[0].id));
    REQUIRE(index->entries.size() == 1);
    const Entry entry = index->entries[0];
    REQUIRE(entry.id == TestScriptGame);
    REQUIRE(entry.title == Q(u"作り話"));
    REQUIRE(entry.reads == QStringLiteral("The message window"));
    REQUIRE(entry.version == QStringLiteral("1.00"));
    REQUIRE(entry.api == 2);
    REQUIRE(entry.script.sha256 == Sha256(MadeUp));
    REQUIRE(entry.data.size() == 1);
    REQUIRE(entry.names);

    QTemporaryDir dir;
    const QString path = dir.path() + Q(u"/台本"); // made when first needed
    Folder folder(path);
    const auto state = [&] { return StateOf(entry, folder.Script(entry.id), std::nullopt, folder.Recorded(entry.id)); };
    REQUIRE(state() == State::NotInstalled);
    REQUIRE(StateOf(entry, std::nullopt, Table, {}) == State::Update);
    REQUIRE_FALSE(folder.Install(entry, {{entry.script.file, MadeUp}}, &error)); // without its data file
    REQUIRE_FALSE(error.isEmpty());
    REQUIRE(folder.Install(entry, {{entry.script.file, MadeUp}, {entry.data[0].file, Table}}, &error));
    REQUIRE(state() == State::Installed);
    REQUIRE(folder.Script(entry.id) == MadeUp);
    // The app's own script counts only with its data file beside it.
    REQUIRE(BundledScript(entry, path) == MadeUp);
    REQUIRE(QFile::rename(path + u'/' + entry.data[0].file, path + QStringLiteral("/away")));
    REQUIRE_FALSE(BundledScript(entry, path));
    REQUIRE(QFile::rename(path + QStringLiteral("/away"), path + u'/' + entry.data[0].file));
    REQUIRE(folder.Recorded(entry.id) == Sha256(MadeUp));
    REQUIRE(Read(path + u'/' + entry.data[0].file) == Table);
    REQUIRE(folder.NeedsNames(entry));
    REQUIRE_FALSE(folder.InstallNames(entry, "other", &error));
    REQUIRE(folder.InstallNames(entry, Names, &error));
    REQUIRE_FALSE(folder.NeedsNames(entry));
    REQUIRE(Read(path + QStringLiteral("/names-made-up.zip")) == Names);
    REQUIRE(folder.Remove(entry.id));
    REQUIRE(state() == State::NotInstalled);
    REQUIRE_FALSE(folder.Remove(entry.id));
}

TEST_CASE("Scripts: an install that did not finish is undone when the folder is opened", "[reader][scripts]") {
    QTemporaryDir dir;
    REQUIRE(QDir(dir.path()).mkpath(QStringLiteral(".update/old")));
    const QString lua = TestScriptGame + QStringLiteral(".lua");
    WriteTo(dir.filePath(QStringLiteral(".update/old/") + lua), MadeUp);
    WriteTo(dir.filePath(QStringLiteral(".update/journal.json")),
            QJsonDocument(QJsonObject{{QStringLiteral("files"), QJsonArray{lua}}, {QStringLiteral("done"), false}}).toJson());
    REQUIRE(Folder(dir.path()).Script(TestScriptGame) == MadeUp);
    REQUIRE_FALSE(QFile::exists(dir.filePath(QStringLiteral(".update"))));
}

TEST_CASE("Scripts: installing files the user chose", "[reader][scripts]") {
    QTemporaryDir source, dir;
    Folder folder(dir.path());
    const QString script = source.filePath(TestScriptGame + QStringLiteral(".lua"));
    const QString large = source.filePath(TestScriptGame + QStringLiteral(".bin"));
    const QString stray = source.filePath(QStringLiteral("my script.lua"));
    WriteTo(script, MadeUp);
    WriteTo(large, QByteArray(17 << 20, 'x'));
    WriteTo(stray, MadeUp);
    QString error;
    REQUIRE(folder.InstallFiles({script, large, stray, source.filePath(QStringLiteral("gone.lua"))}, &error) ==
            QStringList{TestScriptGame});
    REQUIRE(error.count(u'\n') == 2);
    REQUIRE(error.contains(QStringLiteral("my script.lua")));
    REQUIRE(error.contains(QStringLiteral("gone.lua")));
    REQUIRE(folder.Script(TestScriptGame) == MadeUp);
    REQUIRE_FALSE(QFile::exists(dir.filePath(TestScriptGame + QStringLiteral(".bin"))));
}
