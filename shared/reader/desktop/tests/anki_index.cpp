// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QMutex>
#include <QSet>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include "reader/desktop/anki.h"
#include "reader/desktop/anki_index.h"
#include "reader/desktop/tests/test_util.h"

using namespace ReaderApp;

namespace {

/**
 * A collection behind a pretend AnkiConnect, answering as many requests as it is sent, one
 * per connection, on a thread of its own: findNotes for the searches the reader makes, multi,
 * notesInfo. No Anki is involved.
 */
class FakeAnki : public QThread {
public:
    struct Note {
        QString deck;
        QMap<QString, QString> fields;
    };

    FakeAnki() {
        server.listen(QHostAddress::LocalHost, 0);
        port = server.serverPort();
        server.moveToThread(this);
        start();
    }
    ~FakeAnki() override {
        stop = true;
        wait();
    }

    void Set(qint64 id, const QString& deck, const QString& word) {
        QMutexLocker lock(&mutex);
        notes.insert(id, Note{deck, {{QStringLiteral("Word"), word}}});
    }
    /// How often the note's most reviewed card was reviewed (Anki's prop:reps).
    void Reviews(qint64 id, int count) {
        QMutexLocker lock(&mutex);
        reps.insert(id, count);
    }
    void Remove(qint64 id) {
        QMutexLocker lock(&mutex);
        notes.remove(id);
        edited.remove(id);
    }
    void Edit(qint64 id, const QString& word) {
        QMutexLocker lock(&mutex);
        notes[id].fields[QStringLiteral("Word")] = word;
        edited.insert(id);
    }
    int Count(const QString& action) {
        QMutexLocker lock(&mutex);
        return asked.value(action);
    }
    void ResetCounts() {
        QMutexLocker lock(&mutex);
        asked.clear();
    }
    QString Url() const {
        return QStringLiteral("127.0.0.1:%1").arg(port);
    }

    /// Replies a multi request with bare results, as an AnkiConnect older than version 5 does.
    std::atomic<bool> bare_multi{false};
    /// A notesInfo for more notes than this is answered as too large to read (0: any number).
    std::atomic<int> most_notes{0};
    /// So many more pages of notes are answered; after them the line drops with no answer.
    std::atomic<int> pages_left{1000000};

protected:
    void run() override {
        while (!stop) {
            if (!server.waitForNewConnection(50)) {
                continue;
            }
            QTcpSocket* socket = server.nextPendingConnection();
            QByteArray request;
            while (!request.contains("\r\n\r\n") && socket->waitForReadyRead(5000)) {
                request += socket->readAll();
            }
            const qsizetype head = request.indexOf("\r\n\r\n") + 4;
            const qsizetype at = request.toLower().indexOf("content-length:");
            const qsizetype length =
                request.mid(at + 15, request.indexOf('\r', at) - at - 15).trimmed().toLongLong();
            while (request.size() < head + length && socket->waitForReadyRead(5000)) {
                request += socket->readAll();
            }
            const QJsonObject sent = QJsonDocument::fromJson(request.mid(head)).object();
            if (sent.value(QStringLiteral("action")).toString() == QStringLiteral("notesInfo") && pages_left-- <= 0) {
                socket->abort();
                delete socket;
                continue;
            }
            const int most = most_notes.load();
            if (most > 0 && sent.value(QStringLiteral("action")).toString() == QStringLiteral("notesInfo") &&
                sent.value(QStringLiteral("params")).toObject().value(QStringLiteral("notes")).toArray().size() > most) {
                {
                    QMutexLocker lock(&mutex);
                    ++asked[QStringLiteral("tooLarge")];
                }
                // Notes with long definitions: an answer longer than the client reads.
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                              QByteArray::number(AnkiConnectClient::MaxReplyBytes + 1) + "\r\n\r\n");
                socket->waitForBytesWritten(5000);
                socket->disconnectFromHost();
                delete socket;
                continue;
            }
            const QByteArray body = QJsonDocument(Answer(sent)).toJson(QJsonDocument::Compact);
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                          QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->waitForBytesWritten(5000);
            socket->disconnectFromHost();
            delete socket;
        }
        server.close();
    }

private:
    QJsonObject Answer(const QJsonObject& request) {
        const QString action = request.value(QStringLiteral("action")).toString();
        const QJsonObject params = request.value(QStringLiteral("params")).toObject();
        {
            QMutexLocker lock(&mutex);
            ++asked[action];
        }
        if (action == QStringLiteral("multi")) {
            QJsonArray results;
            for (const QJsonValue& inner : params.value(QStringLiteral("actions")).toArray()) {
                const QJsonObject reply = Answer(inner.toObject());
                results.append(bare_multi ? reply.value(QStringLiteral("result")) : QJsonValue(reply));
            }
            return Reply(results);
        }
        QMutexLocker lock(&mutex);
        if (action == QStringLiteral("findNotes")) {
            return Reply(Find(params.value(QStringLiteral("query")).toString()));
        }
        if (action == QStringLiteral("notesInfo")) {
            QJsonArray out;
            for (const QJsonValue& id : params.value(QStringLiteral("notes")).toArray()) {
                const auto note = notes.constFind(id.toInteger());
                if (note == notes.constEnd()) {
                    out.append(QJsonObject{});
                    continue;
                }
                QJsonObject fields;
                for (auto it = note->fields.constBegin(); it != note->fields.constEnd(); ++it) {
                    fields.insert(it.key(), QJsonObject{{QStringLiteral("value"), it.value()},
                                                        {QStringLiteral("order"), 0}});
                }
                out.append(QJsonObject{{QStringLiteral("noteId"), id.toInteger()},
                                       {QStringLiteral("fields"), fields}});
            }
            return Reply(out);
        }
        return QJsonObject{{QStringLiteral("result"), QJsonValue()},
                           {QStringLiteral("error"), QStringLiteral("unsupported action")}};
    }

    /// The searches AnkiSearch makes: `"deck:D" "Word:value"`, `"deck:D" "Word:_*"`, the
    /// latter with ` edited:1`.
    QJsonArray Find(const QString& query) const {
        QString deck;
        if (query.startsWith(QStringLiteral("\"deck:"))) {
            const qsizetype end = query.indexOf(u'"', 6);
            deck = query.mid(6, end - 6);
        }
        const qsizetype word_at = query.indexOf(QStringLiteral("\"Word:"));
        QString value = query.mid(word_at + 6, query.indexOf(u'"', word_at + 6) - word_at - 6);
        const bool any = value == QStringLiteral("_*");
        value.remove(u'\\');
        const bool only_edited = query.contains(QStringLiteral("edited:1"));
        QStringList among;
        if (const qsizetype nid = query.indexOf(QStringLiteral("nid:")); nid >= 0) {
            among = query.mid(nid + 4).section(u' ', 0, 0).split(u',');
        }
        const qsizetype reps_at = query.indexOf(QStringLiteral("prop:reps>="));
        const int min_reps = reps_at < 0 ? 0 : query.mid(reps_at + 11).section(u' ', 0, 0).toInt();
        QJsonArray out;
        for (auto it = notes.constBegin(); it != notes.constEnd(); ++it) {
            if (!deck.isEmpty() && it->deck != deck) {
                continue;
            }
            if (!among.isEmpty() && !among.contains(QString::number(it.key()))) {
                continue;
            }
            if (only_edited && !edited.contains(it.key())) {
                continue;
            }
            if (min_reps > 0 && reps.value(it.key()) < min_reps) {
                continue;
            }
            const QString word = it->fields.value(QStringLiteral("Word"));
            if (any ? !word.isEmpty() : word == value) {
                out.append(it.key());
            }
        }
        return out;
    }

    static QJsonObject Reply(const QJsonValue& result) {
        return QJsonObject{{QStringLiteral("result"), result}, {QStringLiteral("error"), QJsonValue()}};
    }

    QTcpServer server;
    int port{};
    std::atomic<bool> stop{false};
    QMutex mutex;
    QMap<qint64, Note> notes;
    QSet<qint64> edited;
    QHash<qint64, int> reps;
    QHash<QString, int> asked;
};

const QString Deck = QStringLiteral("Mining");
const QString Field = QStringLiteral("Word");

AnkiIndex::Source SourceAt(const FakeAnki& anki) {
    return {anki.Url(), Deck, Field};
}

} // namespace

TEST_CASE("AnkiIndex: a deck is read once, in pages, and answers at once", "[reader][anki]") {
    FakeAnki anki;
    for (int i = 1; i <= 450; ++i) {
        anki.Set(i, Deck, QStringLiteral("word%1").arg(i));
    }
    anki.Set(1000, Deck, Q(u"<b>死ぬほど</b>&nbsp;"));
    anki.Set(1001, QStringLiteral("Other"), Q(u"食べる"));
    anki.Set(1002, Deck, QString()); // a note with nothing in the field is none of them

    AnkiIndex index;
    const AnkiIndex::Source source = SourceAt(anki);
    REQUIRE(index.Find(source, Q(u"死ぬほど")).answer == AnkiIndex::Answer::NotReady);
    REQUIRE(index.WhatIsDue(source, 1000) == AnkiIndex::Due::Fill);

    AnkiConnectClient client(anki.Url());
    index.Fill(client, source, 1000);
    REQUIRE(index.Size() == 451);
    REQUIRE(anki.Count(QStringLiteral("findNotes")) == 1);
    REQUIRE(anki.Count(QStringLiteral("notesInfo")) == 3); // 451 notes, 200 at a time

    // Markup, spaces and case do not matter.
    const AnkiIndex::Found found = index.Find(source, Q(u"死ぬほど"));
    REQUIRE(found.answer == AnkiIndex::Answer::Present);
    REQUIRE(found.notes == QList<qint64>{1000});
    REQUIRE(index.Find(source, QStringLiteral("WORD7")).answer == AnkiIndex::Answer::Present);
    // Another deck's note is not in this one.
    REQUIRE(index.Find(source, Q(u"食べる")).answer == AnkiIndex::Answer::Absent);
    // Another source is not answered for.
    REQUIRE(index.Find({anki.Url(), {}, Field}, Q(u"食べる")).answer ==
            AnkiIndex::Answer::NotReady);

    REQUIRE(index.WhatIsDue(source, 1000 + 1000) == AnkiIndex::Due::Nothing);
    REQUIRE(index.WhatIsDue(source, 1000 + AnkiIndex::RefreshAfterMs) == AnkiIndex::Due::Refresh);
    REQUIRE(index.WhatIsDue(source, 1000 + AnkiIndex::RefillAfterMs) == AnkiIndex::Due::Fill);
}

TEST_CASE("AnkiIndex: which notes have enough reviews, for Lookup mode", "[reader][anki]") {
    FakeAnki anki;
    anki.Set(1, Deck, Q(u"住宅"));
    anki.Set(2, Deck, Q(u"行く"));
    anki.Set(3, Deck, Q(u"行く")); // a second note of the word
    anki.Reviews(1, 0);            // added, never reviewed
    anki.Reviews(2, 1);
    anki.Reviews(3, 7);

    AnkiIndex index;
    const AnkiIndex::Source source = SourceAt(anki);
    AnkiConnectClient client(anki.Url());
    index.Fill(client, source, 1000);
    // Nothing is said before Anki is asked, or with the threshold off.
    REQUIRE_FALSE(index.Reviewed(source, 5, {1}).has_value());
    REQUIRE(index.ReviewIsDue(source, 5, 1000));
    REQUIRE_FALSE(index.ReviewIsDue(source, 0, 1000));

    const int before = anki.Count(QStringLiteral("findNotes"));
    index.Review(client, source, 5, 1000);
    REQUIRE(anki.Count(QStringLiteral("findNotes")) == before + 1); // one search for the whole deck
    REQUIRE(index.Reviewed(source, 5, {1}) == false);
    // A word is as reviewed as its best note.
    REQUIRE(index.Reviewed(source, 5, {2, 3}) == true);
    REQUIRE(index.Reviewed(source, 5, {2}) == false);
    // Another threshold is asked again.
    REQUIRE_FALSE(index.Reviewed(source, 1, {2}).has_value());
    REQUIRE(index.ReviewIsDue(source, 1, 1000));
    REQUIRE_FALSE(index.ReviewIsDue(source, 5, 1000 + 1000));
    REQUIRE(index.ReviewIsDue(source, 5, 1000 + AnkiIndex::RefreshAfterMs));
    index.Review(client, source, 1, 2000);
    REQUIRE(index.Reviewed(source, 1, {2}) == true);
    REQUIRE(index.Reviewed(source, 1, {1}) == false);
}

TEST_CASE("AnkiIndex: what changed is read, what Anki says is kept", "[reader][anki]") {
    FakeAnki anki;
    anki.Set(1, Deck, Q(u"猫"));
    anki.Set(2, Deck, Q(u"犬"));
    AnkiIndex index;
    const AnkiIndex::Source source = SourceAt(anki);
    AnkiConnectClient client(anki.Url());
    index.Fill(client, source, 0);

    // A note added in Anki, and one changed there: a refresh reads only those.
    anki.Set(3, Deck, Q(u"鳥"));
    anki.Edit(3, Q(u"鳥"));
    anki.Edit(2, Q(u"狼"));
    anki.ResetCounts();
    index.Refresh(client, source, AnkiIndex::RefreshAfterMs);
    REQUIRE(index.Find(source, Q(u"鳥")).answer == AnkiIndex::Answer::Present);
    REQUIRE(index.Find(source, Q(u"狼")).notes == QList<qint64>{2});
    REQUIRE(index.Find(source, Q(u"犬")).answer == AnkiIndex::Answer::Absent);
    REQUIRE(anki.Count(QStringLiteral("notesInfo")) == 1);
    REQUIRE(index.WhatIsDue(source, AnkiIndex::RefreshAfterMs + 1) == AnkiIndex::Due::Nothing);

    // A deleted note is not seen by a refresh; Anki's answer about the word takes it out.
    anki.Remove(1);
    REQUIRE(index.Find(source, Q(u"猫")).answer == AnkiIndex::Answer::Present);
    index.Learn(source, Q(u"猫"), {});
    REQUIRE(index.Find(source, Q(u"猫")).answer == AnkiIndex::Answer::Absent);

    // A card the reader just made is in it at once.
    index.Add(source, Q(u"魚"), 77);
    REQUIRE(index.Find(source, Q(u"魚")).notes == QList<qint64>{77});
    // So is a note Anki names that it had not read yet.
    index.Learn(source, Q(u"虫"), {88, 89});
    REQUIRE(index.Find(source, Q(u"虫")).notes == QList<qint64>{88, 89});
    // One of a word's two notes taken back (an added duplicate undone): the other stays known.
    index.Remove(source, 89);
    REQUIRE(index.Find(source, Q(u"虫")).answer == AnkiIndex::Answer::Present);
    REQUIRE(index.Find(source, Q(u"虫")).notes == QList<qint64>{88});
    // A delayed undo for another deck changes nothing here.
    AnkiIndex::Source other = source;
    other.scope = QStringLiteral("Another deck");
    index.Remove(other, 88);
    REQUIRE(index.Find(source, Q(u"虫")).notes == QList<qint64>{88});
    index.Remove(source, 88);
    REQUIRE(index.Find(source, Q(u"虫")).answer == AnkiIndex::Answer::Absent);
}

TEST_CASE("AnkiIndex: kept in a file, and stopped part way", "[reader][anki]") {
    FakeAnki anki;
    anki.Set(1, Deck, Q(u"猫"));
    const AnkiIndex::Source source = SourceAt(anki);
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("anki_index.json"));
    {
        AnkiIndex index;
        REQUIRE_FALSE(index.Save(path)); // nothing read yet: nothing to keep
        AnkiConnectClient client(anki.Url());
        index.Fill(client, source, 5000);
        REQUIRE(index.Save(path));
    }
    AnkiIndex again;
    REQUIRE(again.Load(path));
    REQUIRE(again.Find(source, Q(u"猫")).notes == QList<qint64>{1});
    REQUIRE(again.WhatIsDue(source, 5000 + 1) == AnkiIndex::Due::Nothing);
    REQUIRE(again.WhatIsDue(source, 5000 + AnkiIndex::RefillAfterMs) == AnkiIndex::Due::Fill);
    REQUIRE_FALSE(again.Load(dir.filePath(QStringLiteral("missing.json"))));

    // A fill that is called off leaves what was there.
    anki.Set(2, Deck, Q(u"犬"));
    AnkiConnectClient client(anki.Url());
    again.Fill(client, source, 9000, [] { return true; });
    REQUIRE(again.Find(source, Q(u"犬")).answer == AnkiIndex::Answer::Absent);
    REQUIRE(again.Find(source, Q(u"猫")).answer == AnkiIndex::Answer::Present);
}

TEST_CASE("AnkiConnectClient: several words asked in one request", "[reader][anki]") {
    FakeAnki anki;
    anki.Set(1, Deck, Q(u"死ぬほど"));
    anki.Set(2, Deck, Q(u"死ぬ"));
    anki.Set(3, QStringLiteral("Other"), Q(u"死"));
    for (const bool bare : {false, true}) {
        anki.bare_multi = bare;
        anki.ResetCounts();
        AnkiConnectClient client(anki.Url());
        const QList<QList<qint64>> found = client.FindNotesEach(
            Deck, Field, {Q(u"死ぬほど"), Q(u"死"), Q(u"死ぬ")});
        REQUIRE(found == QList<QList<qint64>>{{1}, {}, {2}});
        REQUIRE(anki.Count(QStringLiteral("multi")) == 1);
    }
    // Duplicate key values (for example multiple readings of the same expression) are searched once.
    anki.bare_multi = false;
    anki.ResetCounts();
    {
        AnkiConnectClient client(anki.Url());
        const QList<QList<qint64>> found = client.FindNotesEach(
            Deck, Field, {Q(u"死ぬ"), Q(u"死"), Q(u"死ぬ"), Q(u"死ぬ")});
        REQUIRE(found == QList<QList<qint64>>{{2}, {}, {2}, {2}});
        REQUIRE(anki.Count(QStringLiteral("multi")) == 1);
        REQUIRE(anki.Count(QStringLiteral("findNotes")) == 2);
    }
    AnkiConnectClient client(anki.Url());
    REQUIRE(client.FindNotesEach(Deck, Field, {}).isEmpty());
    REQUIRE(AnkiSearch::HasField(Deck, QStringLiteral("My:Word")) ==
            QStringLiteral("\"deck:Mining\" \"My\\:Word:_*\""));
}

TEST_CASE("AnkiConnectClient: read timeout reports action details and TimedOut", "[reader][anki]") {
    // Open TCP server that accepts a connection and sends zero bytes, mimicking a stalled AnkiConnect.
    QTcpServer silent;
    REQUIRE(silent.listen(QHostAddress::LocalHost, 0));
    const QString url = QStringLiteral("http://127.0.0.1:%1").arg(silent.serverPort());
    bool caught = false;
    try {
        AnkiConnectClient client(url, {}, 1000, 150);
        (void)client.Version();
    } catch (const AnkiError& error) {
        caught = true;
        REQUIRE(error.TimedOut());
        const QString what = QString::fromUtf8(error.what());
        REQUIRE(what.contains(QStringLiteral("version")));
        REQUIRE(what.contains(QStringLiteral("no answer in time")));
    }
    REQUIRE(caught);

    // Refused connection must NOT report TimedOut (Anki is closed, not slow).
    bool refused = false;
    try {
        AnkiConnectClient closed(QStringLiteral("http://127.0.0.1:1"), {}, 500, 500);
        (void)closed.Version();
    } catch (const AnkiError& error) {
        refused = true;
        REQUIRE_FALSE(error.TimedOut());
    }
    REQUIRE(refused);
}

TEST_CASE("AnkiIndex: a page too large to read is asked for again in halves", "[reader][anki]") {
    FakeAnki anki;
    for (int i = 1; i <= 120; ++i) {
        anki.Set(i, Deck, QStringLiteral("word%1").arg(i));
    }
    anki.most_notes = 30;
    AnkiIndex index;
    REQUIRE_FALSE(index.ReadyFor(SourceAt(anki)));
    AnkiConnectClient client(anki.Url());
    index.Fill(client, SourceAt(anki), 1000, {});
    REQUIRE(index.ReadyFor(SourceAt(anki)));
    REQUIRE(index.Find(SourceAt(anki), QStringLiteral("word1")).answer == AnkiIndex::Answer::Present);
    REQUIRE(index.Find(SourceAt(anki), QStringLiteral("word120")).answer == AnkiIndex::Answer::Present);
    REQUIRE(index.Find(SourceAt(anki), QStringLiteral("word121")).answer == AnkiIndex::Answer::Absent);
    // 200, 100 and 50 were too many; then pages of 25 for the 120 notes.
    REQUIRE(anki.Count(QStringLiteral("tooLarge")) == 3);
    REQUIRE(anki.Count(QStringLiteral("notesInfo")) == 5);
}

TEST_CASE("AnkiIndex: a reading that broke off is gone on with", "[reader][anki]") {
    FakeAnki anki;
    for (int i = 1; i <= 450; ++i) {
        anki.Set(i, Deck, QStringLiteral("word%1").arg(i));
    }
    AnkiIndex index;
    AnkiConnectClient client(anki.Url());
    const auto answer = [&](const QString& word) { return index.Find(SourceAt(anki), word).answer; };
    anki.pages_left = 1;
    REQUIRE_THROWS_AS(index.Fill(client, SourceAt(anki), 1000), AnkiError);
    // The newest were read. Of the others nothing is said yet.
    REQUIRE(answer(QStringLiteral("word450")) == AnkiIndex::Answer::Present);
    REQUIRE(answer(QStringLiteral("word1")) == AnkiIndex::Answer::NotReady);
    REQUIRE_FALSE(index.ReadyFor(SourceAt(anki)));
    REQUIRE(index.WhatIsDue(SourceAt(anki), 1000) == AnkiIndex::Due::Fill);

    anki.Remove(450);
    index.Add(SourceAt(anki), QStringLiteral("鳥"), 451);
    REQUIRE(answer(QStringLiteral("鳥")) == AnkiIndex::Answer::Present);
    anki.Set(451, Deck, QStringLiteral("鳥"));
    anki.pages_left = 1000000;
    anki.ResetCounts();
    index.Fill(client, SourceAt(anki), 5000);
    // 250 notes were left, asked for 100 at a time after the failure.
    REQUIRE(anki.Count(QStringLiteral("notesInfo")) == 3);
    REQUIRE(index.Size() == 450);
    REQUIRE(answer(QStringLiteral("word450")) == AnkiIndex::Answer::Absent);
    REQUIRE(answer(QStringLiteral("word1")) == AnkiIndex::Answer::Present);
    // What changed since the reading began is still to be read.
    REQUIRE(index.WhatIsDue(SourceAt(anki), 1000 + AnkiIndex::RefreshAfterMs) == AnkiIndex::Due::Refresh);
}

TEST_CASE("AnkiIndex: a word with markup is not forgotten when Anki is asked", "[reader][anki]") {
    FakeAnki anki;
    const QString cat = QStringLiteral("猫");
    const QString dog = QStringLiteral("犬");
    anki.Set(1, Deck, QStringLiteral("<b>猫</b>"));
    anki.Set(2, Deck, dog);
    AnkiIndex index;
    AnkiConnectClient client(anki.Url());
    index.Fill(client, SourceAt(anki), 0);
    // The search by Anki itself does not find it.
    REQUIRE(client.FindNotes(Deck, Field, cat).isEmpty());
    REQUIRE(index.Ask(client, SourceAt(anki), {cat, dog, QStringLiteral("鳥")}) == QList<QList<qint64>>{{1}, {2}, {}});
    REQUIRE(index.Find(SourceAt(anki), cat).answer == AnkiIndex::Answer::Present);

    // One that is in another deck now, or holds another word, is gone.
    anki.Set(1, QStringLiteral("Other"), QStringLiteral("<b>猫</b>"));
    REQUIRE(index.Ask(client, SourceAt(anki), {cat}) == QList<QList<qint64>>{{}});
    REQUIRE(index.Find(SourceAt(anki), cat).answer == AnkiIndex::Answer::Absent);
    anki.Set(2, Deck, QStringLiteral("<b>狼</b>"));
    REQUIRE(index.Ask(client, SourceAt(anki), {dog}) == QList<QList<qint64>>{{}});
    REQUIRE(index.Find(SourceAt(anki), dog).answer == AnkiIndex::Answer::Absent);
}
