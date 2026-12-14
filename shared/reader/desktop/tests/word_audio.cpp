// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

// The word's own sound on a card: where it is asked for, what counts as a recording, and the
// marker and fields it goes into. Nothing here reaches the network: the fetcher is a stand-in.

#include <catch2/catch_test_macros.hpp>
#include "reader/desktop/card_builder.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include "reader/desktop/sqlite_db.h"
#include "reader/desktop/word_audio.h"

using namespace ReaderApp;

TEST_CASE("WordAudio: a word is asked for by its writing and its reading", "[reader][cards]") {
    REQUIRE(WordAudio::Address(QStringLiteral("作り話"), QStringLiteral("つくりばなし")) ==
            QStringLiteral("https://assets.languagepod101.com/dictionary/japanese/audiomp3.php"
                           "?kanji=%E4%BD%9C%E3%82%8A%E8%A9%B1"
                           "&kana=%E3%81%A4%E3%81%8F%E3%82%8A%E3%81%B0%E3%81%AA%E3%81%97"));
    // A word in kana alone, and one whose reading is not known, by what there is.
    REQUIRE(WordAudio::Address(QStringLiteral("はなし"), QStringLiteral("はなし"))
                .endsWith(QStringLiteral("audiomp3.php?kana=%E3%81%AF%E3%81%AA%E3%81%97")));
    REQUIRE(WordAudio::Address(QStringLiteral("ハナシ"), QString())
                .endsWith(QStringLiteral("audiomp3.php?kana=%E3%83%8F%E3%83%8A%E3%82%B7")));
}

TEST_CASE("WordAudio: what is fetched is a recording, or nothing", "[reader][cards]") {
    QByteArray recording(3000, 'x');
    for (int i = 0; i < recording.size(); ++i) {
        recording[i] = static_cast<char>(i % 251);
    }
    REQUIRE(WordAudio::IsRecording(recording));
    REQUIRE_FALSE(WordAudio::IsRecording({}));
    REQUIRE_FALSE(WordAudio::IsRecording(QByteArray(40, 'x'))); // too short to be sound
    REQUIRE(QByteArray{WordAudio::Missing}.size() == 64);

    QString asked;
    const QByteArray got = WordAudio::Fetch(QStringLiteral("作り話"), QStringLiteral("つくりばなし"),
                                            [&](const QString& address) {
                                                asked = address;
                                                return recording;
                                            });
    REQUIRE(got == recording);
    REQUIRE(asked == WordAudio::Address(QStringLiteral("作り話"), QStringLiteral("つくりばなし")));
    // Nothing to be had, or the server not reached: no recording, and no failure.
    REQUIRE(WordAudio::Fetch(QStringLiteral("作り話"), QStringLiteral("つくりばなし"),
                             [](const QString&) { return QByteArray{}; })
                .isEmpty());
    REQUIRE(WordAudio::Fetch(QStringLiteral("作り話"), QStringLiteral("つくりばなし"),
                             [](const QString&) -> QByteArray { throw 1; })
                .isEmpty());
    // No word, nothing asked.
    bool called = false;
    REQUIRE(WordAudio::Fetch(QString(), QString(), [&](const QString&) {
                called = true;
                return recording;
            }).isEmpty());
    REQUIRE_FALSE(called);
}

TEST_CASE("WordAudio: the same word is kept under the same name", "[reader][cards]") {
    const QString name = WordAudio::FileName(QStringLiteral("作り話"), QStringLiteral("つくりばなし"));
    REQUIRE(name.startsWith(QStringLiteral("reader_word_")));
    REQUIRE(name.endsWith(QStringLiteral(".mp3")));
    REQUIRE(name.size() == 12 + 16 + 4);
    REQUIRE(name == WordAudio::FileName(QStringLiteral("作り話"), QStringLiteral("つくりばなし")));
    REQUIRE(name != WordAudio::FileName(QStringLiteral("作り話"), QStringLiteral("つくりはなし")));
}

TEST_CASE("WordAudio: a field for the word's sound gets the marker", "[reader][cards]") {
    const auto guessed = CardBuilder::SuggestMapping(
        {QStringLiteral("Word"), QStringLiteral("WordAudio"), QStringLiteral("SentenceAudio"),
         QStringLiteral("Audio"), QStringLiteral("Notes")});
    REQUIRE(guessed.value(QStringLiteral("WordAudio")) == QStringLiteral("{word-audio}"));
    REQUIRE(guessed.value(QStringLiteral("Audio")) == QStringLiteral("{word-audio}"));
    REQUIRE(guessed.value(QStringLiteral("SentenceAudio")) == QStringLiteral("{audio}"));
    REQUIRE(guessed.value(QStringLiteral("Notes")).isEmpty());
    REQUIRE(CardBuilder::NeedsWordAudio(guessed.values()));
    REQUIRE_FALSE(CardBuilder::NeedsWordAudio({QStringLiteral("{audio}"), QStringLiteral("{expression}")}));

    // An older mapping gets the marker where it left the word's sound empty, and only there.
    const QMap<QString, QString> older{{QStringLiteral("Word"), QStringLiteral("{expression}")},
                                       {QStringLiteral("WordAudio"), QString()},
                                       {QStringLiteral("SentenceAudio"), QStringLiteral("{audio}")},
                                       {QStringLiteral("Hint"), QString()}};
    const auto offered = CardBuilder::OfferWordAudio(older);
    REQUIRE(offered.value(QStringLiteral("WordAudio")) == QStringLiteral("{word-audio}"));
    REQUIRE(offered.value(QStringLiteral("Hint")).isEmpty());
    REQUIRE(offered.value(QStringLiteral("SentenceAudio")) == QStringLiteral("{audio}"));
    REQUIRE(CardBuilder::OfferWordAudio({{QStringLiteral("WordAudio"), QStringLiteral("mine")}})
                .value(QStringLiteral("WordAudio")) == QStringLiteral("mine"));

    CardContext card;
    card.word_audio_name = QStringLiteral("reader_word_0123.mp3");
    REQUIRE(CardBuilder::Build({{QStringLiteral("A"), QStringLiteral("{word-audio}")}}, card)
                .value(QStringLiteral("A")) == QStringLiteral("[sound:reader_word_0123.mp3]"));
}

TEST_CASE("WordAudio: sources are tried in order, a list of recordings is followed, and one had is kept",
          "[reader][cards]") {
    REQUIRE(WordAudio::SourcesOf(QString()) == QStringList{QStringLiteral("jpod")});
    REQUIRE(WordAudio::SourcesOf(QStringLiteral("# mine\n http://localhost:5050/?term={term}&reading={reading} \n\njpod")) ==
            QStringList{QStringLiteral("http://localhost:5050/?term={term}&reading={reading}"), QStringLiteral("jpod")});
    REQUIRE(WordAudio::Allowed(QStringLiteral("https://example.org/a.mp3")));
    REQUIRE(WordAudio::Allowed(QStringLiteral("http://192.168.1.20:5050/x")));
    REQUIRE(WordAudio::Allowed(QStringLiteral("http://172.20.0.3/x")));
    REQUIRE_FALSE(WordAudio::Allowed(QStringLiteral("http://example.org/a.mp3")));
    REQUIRE_FALSE(WordAudio::Allowed(QStringLiteral("file:///etc/passwd")));
    REQUIRE(WordAudio::AddressOf(QStringLiteral("http://localhost:5050/?term={term}&reading={reading}"),
                                 QStringLiteral("話"), QStringLiteral("はなし")) ==
            QStringLiteral("http://localhost:5050/?term=%E8%A9%B1&reading=%E3%81%AF%E3%81%AA%E3%81%97"));
    REQUIRE(WordAudio::AddressOf(QStringLiteral("ftp://x/{term}"), QStringLiteral("話"), QString()).isEmpty());
    REQUIRE(WordAudio::TypeOf(QByteArray("OggS....")) == QStringLiteral("audio/ogg"));
    REQUIRE(WordAudio::TypeOf(QByteArray("ID3.....")) == QStringLiteral("audio/mpeg"));

    const QByteArray recording(4096, 'r');
    QStringList asked;
    const WordAudio::Fetcher fetcher = [&](const QString& address) -> QByteArray {
        asked.append(address);
        if (address.startsWith(QStringLiteral("http://localhost:5050/?term="))) {
            return QByteArrayLiteral("{\"type\":\"audioSourceList\",\"audioSources\":[{\"name\":\"a\",\"url\":\"http://evil.example/x.mp3\"},"
                                     "{\"name\":\"b\",\"url\":\"http://localhost:5050/b.mp3\"}]}");
        }
        if (address == QStringLiteral("http://localhost:5050/b.mp3")) {
            return recording;
        }
        return {};
    };
    QTemporaryDir cache;
    const QStringList sources{QStringLiteral("https://nothing.example/{term}"),
                              QStringLiteral("http://localhost:5050/?term={term}&reading={reading}"), QStringLiteral("jpod")};
    REQUIRE(WordAudio::Recording(QStringLiteral("話"), QStringLiteral("はなし"), sources, cache.path(), fetcher) == recording);
    // The first source had nothing, the list's first address is not one that may be asked, the second is.
    REQUIRE(asked.size() == 3);
    REQUIRE(asked.last() == QStringLiteral("http://localhost:5050/b.mp3"));
    // The second time nothing is asked: the recording is in the folder.
    asked.clear();
    REQUIRE(WordAudio::Recording(QStringLiteral("話"), QStringLiteral("はなし"), sources, cache.path(), fetcher) == recording);
    REQUIRE(asked.isEmpty());
    REQUIRE(WordAudio::Recording(QStringLiteral("無い"), QStringLiteral("ない"), {QStringLiteral("https://nothing.example/{term}")},
                                 cache.path(), fetcher).isEmpty());
    // Pretty-printed JSON with leading whitespace is still parsed as a list, and HTML error pages are not audio.
    const QByteArray html = QByteArray("<!DOCTYPE html><html><body>Not found") + QByteArray(300, ' ') + QByteArray("</body></html>");
    REQUIRE_FALSE(WordAudio::IsRecording(html));
    const QByteArray spaced_json =
        QByteArray("\n  {\"type\":\"audioSourceList\",\"audioSources\":[{\"name\":\"b\",\"url\":\"http://localhost:5050/b.mp3\"}]}") +
        QByteArray(260, ' ');
    const QByteArray got = WordAudio::Recording(QStringLiteral("別"), QStringLiteral("べつ"),
                                                {QStringLiteral("http://localhost:5050/?term={term}")}, {},
                                                [&](const QString& address) {
                                                    return address == QStringLiteral("http://localhost:5050/b.mp3") ? recording : spaced_json;
                                                });
    REQUIRE(got == recording);
}

namespace {

QByteArray Sound(int seed) {
    QByteArray bytes(2000, 'x');
    for (int i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<char>((i * seed) % 251);
    }
    return bytes;
}

// The add-on's entries table, as its db_utils.py makes it.
void MakeEntries(SqliteDb& db) {
    db.Exec("CREATE TABLE entries (id integer PRIMARY KEY NOT NULL, expression text NOT NULL, reading text, "
            "source text NOT NULL, speaker text, display text, file text NOT NULL)");
    SqliteDb::Statement add(db, "INSERT INTO entries (expression, reading, source, file) VALUES (?1, ?2, ?3, ?4)");
    // 雨 in two sets: NHK's comes first whatever order the rows are in.
    add.Bind(1, QStringLiteral("雨")).Bind(2, QStringLiteral("あめ")).Bind(3, QStringLiteral("jpod")).Bind(4, QStringLiteral("あめ - 雨.mp3"));
    add.Run();
    add.Bind(1, QStringLiteral("雨")).Bind(2, QStringLiteral("あめ")).Bind(3, QStringLiteral("nhk16")).Bind(4, QStringLiteral("ame.opus"));
    add.Run();
    // 飴 has the same reading and must not answer for 雨, nor 雨 for it.
    add.Bind(1, QStringLiteral("飴")).Bind(2, QStringLiteral("あめ")).Bind(3, QStringLiteral("jpod")).Bind(4, QStringLiteral("あめ - 飴.mp3"));
    add.Run();
    // A word in kana alone, listed with no reading.
    add.Bind(1, QStringLiteral("けが")).BindNull(2).Bind(3, QStringLiteral("forvo")).Bind(4, QStringLiteral("someone/けが.mp3"));
    add.Run();
}

} // namespace

TEST_CASE("WordAudio: the add-on's android.db is a source on this computer", "[reader][cards]") {
    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("android.db"));
    {
        SqliteDb db;
        db.Open(path);
        MakeEntries(db);
        db.Exec("CREATE TABLE android (id integer PRIMARY KEY NOT NULL, file text NOT NULL, source text NOT NULL, data blob NOT NULL)");
        SqliteDb::Statement add(db, "INSERT INTO android (file, source, data) VALUES (?1, ?2, ?3)");
        add.Bind(1, QStringLiteral("あめ - 雨.mp3")).Bind(2, QStringLiteral("jpod")).BindBlob(3, Sound(3));
        add.Run();
        add.Bind(1, QStringLiteral("ame.opus")).Bind(2, QStringLiteral("nhk16")).BindBlob(3, Sound(5));
        add.Run();
        add.Bind(1, QStringLiteral("あめ - 飴.mp3")).Bind(2, QStringLiteral("jpod")).BindBlob(3, Sound(7));
        add.Run();
        add.Bind(1, QStringLiteral("someone/けが.mp3")).Bind(2, QStringLiteral("forvo")).BindBlob(3, Sound(11));
        add.Run();
        db.Exec("PRAGMA journal_mode=DELETE");
    }
    REQUIRE(WordAudio::LocalCount(path) == 4);
    REQUIRE(WordAudio::FromLocal(path, QStringLiteral("雨"), QStringLiteral("あめ")) == Sound(5));
    REQUIRE(WordAudio::FromLocal(path, QStringLiteral("飴"), QStringLiteral("あめ")) == Sound(7));
    REQUIRE(WordAudio::FromLocal(path, QStringLiteral("けが"), QStringLiteral("けが")) == Sound(11));
    REQUIRE(WordAudio::FromLocal(path, QStringLiteral("けが"), QString()) == Sound(11));
    REQUIRE(WordAudio::FromLocal(path, QStringLiteral("雪"), QStringLiteral("ゆき")).isEmpty());

    // Asked before the web, and nothing goes to the network or the cache for it.
    const QStringList sources = WordAudio::SourcesOf(QString(), path);
    REQUIRE(sources == QStringList{QStringLiteral("local:") + path, QStringLiteral("jpod")});
    QStringList asked;
    QTemporaryDir cache;
    const auto fetcher = [&](const QString& address) {
        asked.append(address);
        return QByteArray();
    };
    REQUIRE(WordAudio::Recording(QStringLiteral("雨"), QStringLiteral("あめ"), sources, cache.path(), fetcher) == Sound(5));
    REQUIRE(asked.isEmpty());
    REQUIRE(QDir(cache.path()).isEmpty());
    // A word the file has not goes on to the next source.
    REQUIRE(WordAudio::Recording(QStringLiteral("雪"), QStringLiteral("ゆき"), sources, cache.path(), fetcher).isEmpty());
    REQUIRE(asked.size() == 1);
    REQUIRE(asked.first().startsWith(QStringLiteral("https://assets.languagepod101.com/")));
}

TEST_CASE("WordAudio: a local file wins over a recording kept from the network, which is kept per source",
          "[reader][cards]") {
    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("android.db"));
    {
        SqliteDb db;
        db.Open(path);
        MakeEntries(db);
        db.Exec("CREATE TABLE android (id integer PRIMARY KEY NOT NULL, file text NOT NULL, source text NOT NULL, data blob NOT NULL)");
        SqliteDb::Statement add(db, "INSERT INTO android (file, source, data) VALUES (?1, ?2, ?3)");
        add.Bind(1, QStringLiteral("ame.opus")).Bind(2, QStringLiteral("nhk16")).BindBlob(3, Sound(5));
        add.Run();
        db.Exec("PRAGMA journal_mode=DELETE");
    }
    const QByteArray online(4096, 'o');
    const QByteArray other(4096, 'p');
    QStringList asked;
    const WordAudio::Fetcher fetcher = [&](const QString& address) -> QByteArray {
        asked.append(address);
        return address.startsWith(QStringLiteral("https://other.example/")) ? other : online;
    };
    QTemporaryDir cache;
    // Played from the network first: kept in the cache.
    REQUIRE(WordAudio::Recording(QStringLiteral("雨"), QStringLiteral("あめ"), {QStringLiteral("jpod")}, cache.path(), fetcher) == online);
    REQUIRE(asked.size() == 1);
    // A local file chosen afterwards answers, not the kept recording, and nothing is asked.
    asked.clear();
    REQUIRE(WordAudio::Recording(QStringLiteral("雨"), QStringLiteral("あめ"), WordAudio::SourcesOf(QString(), path), cache.path(),
                                 fetcher) == Sound(5));
    REQUIRE(asked.isEmpty());
    // Another network source is asked itself: the recording kept from the first is not taken for it.
    REQUIRE(WordAudio::Recording(QStringLiteral("雨"), QStringLiteral("あめ"), {QStringLiteral("https://other.example/{term}")},
                                 cache.path(), fetcher) == other);
    REQUIRE(asked.size() == 1);
    // Each source's own recording comes from the cache the second time.
    asked.clear();
    REQUIRE(WordAudio::Recording(QStringLiteral("雨"), QStringLiteral("あめ"), {QStringLiteral("jpod")}, cache.path(), fetcher) == online);
    REQUIRE(WordAudio::Recording(QStringLiteral("雨"), QStringLiteral("あめ"), {QStringLiteral("https://other.example/{term}")},
                                 cache.path(), fetcher) == other);
    REQUIRE(asked.isEmpty());
}

TEST_CASE("WordAudio: the add-on's entries.db reads the folders beside it", "[reader][cards]") {
    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("entries.db"));
    {
        SqliteDb db;
        db.Open(path);
        MakeEntries(db);
        db.Exec("PRAGMA journal_mode=DELETE");
    }
    QDir(folder.path()).mkpath(QStringLiteral("jpod_files"));
    QDir(folder.path()).mkpath(QStringLiteral("forvo_files/someone"));
    const auto write = [&](const QString& name, const QByteArray& bytes) {
        QFile file(folder.filePath(name));
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(bytes);
    };
    write(QStringLiteral("jpod_files/あめ - 雨.mp3"), Sound(3));
    write(QStringLiteral("forvo_files/someone/けが.mp3"), Sound(11));
    // NHK's file is missing here: the next set in the add-on's order answers.
    REQUIRE(WordAudio::FromLocal(path, QStringLiteral("雨"), QStringLiteral("あめ")) == Sound(3));
    REQUIRE(WordAudio::FromLocal(path, QStringLiteral("けが"), QStringLiteral("けが")) == Sound(11));
    REQUIRE(WordAudio::FromLocal(path, QStringLiteral("飴"), QStringLiteral("あめ")).isEmpty());
}

TEST_CASE("WordAudio: a file that is no local audio is said to be none", "[reader][cards]") {
    QTemporaryDir folder;
    REQUIRE(WordAudio::LocalCount(folder.filePath(QStringLiteral("missing.db"))) == -1);
    const QString other = folder.filePath(QStringLiteral("other.db"));
    {
        SqliteDb db;
        db.Open(other);
        db.Exec("CREATE TABLE notes (id integer)");
    }
    REQUIRE(WordAudio::LocalCount(other) == -1);
    REQUIRE(WordAudio::FromLocal(other, QStringLiteral("雨"), QStringLiteral("あめ")).isEmpty());
    QFile text(folder.filePath(QStringLiteral("words.txt")));
    REQUIRE(text.open(QIODevice::WriteOnly));
    text.write("not a database");
    text.close();
    REQUIRE(WordAudio::LocalCount(text.fileName()) == -1);
    REQUIRE(WordAudio::SourcesOf(QStringLiteral("jpod"), QStringLiteral("  ")) == QStringList{QStringLiteral("jpod")});
}
