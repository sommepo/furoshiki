// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QTemporaryDir>
#include "reader/desktop/reader_database.h"
#include "reader/desktop/tests/test_util.h"
#include "reader/desktop/voice_book.h"

using namespace ReaderApp;

namespace {

/// Two made-up titles with one actor, and an empty database.
struct Fixture {
    QTemporaryDir folder;
    QString titles{folder.filePath(QStringLiteral("titles"))};
    QString clips{folder.filePath(QStringLiteral("voices"))};
    ReaderDatabase db{QStringLiteral(":memory:")};

    Fixture() {
        Put(QStringLiteral("cast/vndb.json"), R"({"actors": {"s1": "声 一"}, "titles": {"one": {"c1": "s1"}, "two": {"c5": "s1"}}})");
        Put(QStringLiteral("one.json"), R"({"title": "一", "ids": ["GAME1"]})");
        Put(QStringLiteral("two.json"), R"({"title": "二", "ids": ["GAME2"]})");
        Put(QStringLiteral("names/one.json"),
            R"({"entries": [{"id": "c1", "kind": "person", "name": "山田 花子", "family": "山田", "given": "花子", "aliases": [], "spoiler": 0}]})");
        Put(QStringLiteral("names/two.json"),
            R"({"entries": [{"id": "c5", "kind": "person", "name": "鈴木 雪", "family": "鈴木", "given": "雪", "aliases": [], "spoiler": 0}]})");
    }
    void Put(const QString& name, const QByteArray& text) const {
        const QString path = titles + u'/' + name;
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(text);
    }
    qint64 Say(const QString& game, const QString& speaker, const QString& text) {
        TextLine line;
        line.channel = QStringLiteral("dialogue");
        line.speaker = speaker;
        line.text = text;
        line.source_id = text;
        return db.InsertLine(game, line, {});
    }
    std::shared_ptr<const VoiceBook> Book(const QString& game) {
        return VoiceBook::Load(game, game, titles, clips, db);
    }
};

} // namespace

TEST_CASE("VoiceBook: somebody met in another game, with their kept line", "[reader][voices]") {
    Fixture f;
    const QString yuki = Q(u"雪"), hanako = Q(u"花子");
    REQUIRE(f.Book(QStringLiteral("NOBODY")) == nullptr);

    f.Say(QStringLiteral("GAME2"), yuki, Q(u"最初。"));
    const qint64 kept = f.Say(QStringLiteral("GAME2"), yuki, Q(u"二つ\n目。"));
    const auto two = f.Book(QStringLiteral("GAME2"));
    REQUIRE(two->Keep(yuki, kept, "OggS"));
    REQUIRE_FALSE(two->Keep(yuki, kept + 1, "OggS")); // the first stays
    REQUIRE(two->KeptSpeakers() == QStringList{yuki});

    const auto one = f.Book(QStringLiteral("GAME1"));
    // Said once the character has spoken in a game that is known to have voices.
    REQUIRE_FALSE(one->OfPerson(QStringLiteral("c1"), f.db));
    const qint64 own = f.Say(QStringLiteral("GAME1"), hanako, Q(u"はい。"));
    REQUIRE_FALSE(one->OfPerson(QStringLiteral("c1"), f.db));
    REQUIRE(one->Keep(hanako, own, "OggS"));
    const auto card = one->OfPerson(QStringLiteral("c1"), f.db);
    REQUIRE(card);
    REQUIRE(card->actor == Q(u"声 一"));
    REQUIRE_FALSE(card->own_clip.isEmpty());
    REQUIRE(card->heard.size() == 1);
    REQUIRE(card->heard.first().name == yuki);
    REQUIRE(card->heard.first().title == Q(u"二"));
    REQUIRE(card->heard.first().line == Q(u"二つ目。"));
    REQUIRE(QFile::exists(card->ClipAt(0)));
    REQUIRE(card->ClipAt(1).isEmpty());
}

TEST_CASE("VoiceBook: a name as a file's", "[reader][voices]") {
    REQUIRE(VoiceBook::FileNameOf(Q(u" 花子/雪? ")) == Q(u"花子_雪_"));
    REQUIRE(VoiceBook::FileNameOf(QStringLiteral("A. ")) == QStringLiteral("A"));
}
