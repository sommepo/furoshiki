// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>
#include "reader/desktop/json_file.h"

TEST_CASE("A JSON file is written whole and read back", "[json_file]") {
    QTemporaryDir home;
    REQUIRE(home.isValid());
    const QString file = home.filePath(QStringLiteral("a/b/kept.json"));
    CHECK(JsonFile::Read(file).isEmpty());

    REQUIRE(JsonFile::Write(file, QJsonObject{{QStringLiteral("n"), 1}, {QStringLiteral("text"), QStringLiteral("読む")}}));
    REQUIRE(JsonFile::Write(file, QJsonObject{{QStringLiteral("n"), 2}}, QJsonDocument::Compact));
    CHECK(JsonFile::Read(file) == QJsonObject{{QStringLiteral("n"), 2}});
    // Nothing is left beside it.
    CHECK(QFileInfo(file).dir().entryList(QDir::Files | QDir::Hidden) == QStringList{QStringLiteral("kept.json")});
}

TEST_CASE("A damaged or foreign file reads as an empty object", "[json_file]") {
    QTemporaryDir home;
    const QString file = home.filePath(QStringLiteral("x.json"));
    REQUIRE(JsonFile::WriteBytes(file, "{\"cut\": "));
    CHECK(JsonFile::Read(file).isEmpty());
    REQUIRE(JsonFile::WriteBytes(file, "[1, 2]"));
    CHECK(JsonFile::Read(file).isEmpty());
}

TEST_CASE("A file that cannot be written says so", "[json_file]") {
    QTemporaryDir home;
    const QString in_the_way = home.filePath(QStringLiteral("file"));
    REQUIRE(JsonFile::WriteBytes(in_the_way, "x"));
    CHECK_FALSE(JsonFile::Write(in_the_way + QStringLiteral("/below.json"), QJsonObject{}));
}
