// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <functional>
#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include "reader/desktop/anki.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/settings.h"
#include "reader/desktop/word_audio.h"
#include "reader/desktop/tests/test_util.h"

using namespace ReaderApp;

namespace {

/// Answers one request the way AnkiConnect would, on a thread of its own, and keeps what was
/// asked. No Anki is involved.
class Stand : public QThread {
public:
    explicit Stand(QByteArray reply_) : Stand(QList<QByteArray>{std::move(reply_)}) {}
    /// Answers one request with each of `replies_`, in turn.
    explicit Stand(QList<QByteArray> replies_) : replies{std::move(replies_)} {
        server.listen(QHostAddress::LocalHost, 0);
        port = server.serverPort();
        server.moveToThread(this);
        start();
    }
    ~Stand() override {
        wait();
    }

    int port{};
    /// The last request.
    QByteArray request;
    int answered{};

protected:
    void run() override {
        for (const QByteArray& reply : replies) {
            if (!server.waitForNewConnection(5000)) {
                break;
            }
            request.clear();
            QTcpSocket* socket = server.nextPendingConnection();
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
            socket->write(reply);
            socket->waitForBytesWritten(5000);
            socket->disconnectFromHost();
            delete socket;
            ++answered;
        }
        server.close();
    }

private:
    QTcpServer server;
    QList<QByteArray> replies;
};

QByteArray Ok(const QByteArray& body) {
    return "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
           QByteArray::number(body.size()) + "\r\n\r\n" + body;
}

/// One piece of a reply sent in chunks: its length in hexadecimal, then the piece.
QByteArray Chunk(const QByteArray& data) {
    return QByteArray::number(data.size(), 16) + "\r\n" + data + "\r\n";
}

QString Url(const Stand& stand) {
    return QStringLiteral("127.0.0.1:%1").arg(stand.port);
}

QJsonObject Sent(const Stand& stand) {
    return QJsonDocument::fromJson(stand.request.mid(stand.request.indexOf("\r\n\r\n") + 4))
        .object();
}

} // namespace

TEST_CASE("A refusal says what to change in Anki setup, else nothing of its own", "[reader][anki]") {
    CHECK(RefusalAdviceText(QStringLiteral("deck was not found: 読書::PS2"), QStringLiteral("Mining"), QStringLiteral("Lapis")) ==
          QStringLiteral("The deck 読書::PS2 isn't in Anki. Choose another in Anki setup."));
    CHECK(RefusalAdviceText(QStringLiteral("model was not found: Lapis"), QStringLiteral("Mining"), QStringLiteral("Lapis")) ==
          QStringLiteral("The note type Lapis isn't in Anki. Choose another in Anki setup."));
    CHECK(RefusalAdviceText(QStringLiteral("cannot create note because it is empty"), {}, {}) ==
          QStringLiteral("Anki needs text in the note type's first field. Set it in Anki setup."));
    CHECK(RefusalAdviceText(QStringLiteral("cannot create note because it is a duplicate"), {}, {}).isEmpty());
    CHECK(RefusalAdviceText(QStringLiteral("collection is not available"), {}, {}).isEmpty());
}

TEST_CASE("AnkiSearch: fields are matched exactly, whatever is in them", "[reader][anki]") {
    REQUIRE(AnkiSearch::FieldIs(QStringLiteral("Mining"), QStringLiteral("Word"), Q(u"食べる")) ==
            Q(u"\"deck:Mining\" \"Word:食べる\""));
    REQUIRE(AnkiSearch::FieldIs({}, QStringLiteral("My:Field"), QStringLiteral("a*b_c\"d\\e")) ==
            QStringLiteral("\"My\\:Field:a\\*b\\_c\\\"d\\\\e\""));
    REQUIRE(AnkiSearch::Notes({1, 22, 333}) == QStringLiteral("nid:1,22,333"));
}

TEST_CASE("AnkiConnectClient: a note is sent as AnkiConnect expects it", "[reader][anki]") {
    Stand stand(Ok(R"({"result": 1496198395707, "error": null})"));
    AnkiConnectClient client(Url(stand), QStringLiteral("secret"));
    const qint64 id = client.AddNote(QStringLiteral("Mining"), QStringLiteral("Basic"),
                                     {{QStringLiteral("Front"), Q(u"食べる")}},
                                     {TestAppKey}, Duplicates::RefuseInDeck);
    REQUIRE(id == 1496198395707);
    stand.wait();
    REQUIRE(stand.request.startsWith("POST / HTTP/1.1\r\n"));
    const QJsonObject sent = Sent(stand);
    REQUIRE(sent.value(QStringLiteral("action")).toString() == QStringLiteral("addNote"));
    REQUIRE(sent.value(QStringLiteral("version")).toInt() == 6);
    REQUIRE(sent.value(QStringLiteral("key")).toString() == QStringLiteral("secret"));
    const QJsonObject note =
        sent.value(QStringLiteral("params")).toObject().value(QStringLiteral("note")).toObject();
    REQUIRE(note.value(QStringLiteral("deckName")).toString() == QStringLiteral("Mining"));
    REQUIRE(note.value(QStringLiteral("fields")).toObject().value(QStringLiteral("Front")).toString() ==
            Q(u"食べる"));
    const QJsonObject options = note.value(QStringLiteral("options")).toObject();
    REQUIRE_FALSE(options.value(QStringLiteral("allowDuplicate")).toBool());
    REQUIRE(options.value(QStringLiteral("duplicateScope")).toString() == QStringLiteral("deck"));
    REQUIRE(options.value(QStringLiteral("duplicateScopeOptions"))
                .toObject()
                .value(QStringLiteral("checkChildren"))
                .toBool());
}

TEST_CASE("AnkiConnectClient: replies in pieces, lists and media", "[reader][anki]") {
    {
        // A reply sent in chunks, as some servers do.
        Stand stand("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n" +
                    Chunk("{\"result\": [\"De") + Chunk("fault\", \"Mining\"], \"e") +
                    Chunk("rror\": null}") + "0\r\n\r\n");
        AnkiConnectClient client(Url(stand));
        REQUIRE(client.DeckNames() ==
                QStringList{QStringLiteral("Default"), QStringLiteral("Mining")});
    }
    {
        Stand stand(Ok(R"({"result": "stored_1.jpg", "error": null})"));
        AnkiConnectClient client(Url(stand));
        REQUIRE(client.StoreMedia("\x01\x02\x03", QStringLiteral("a.jpg")) ==
                QStringLiteral("stored_1.jpg"));
        stand.wait();
        const QJsonObject params = Sent(stand).value(QStringLiteral("params")).toObject();
        REQUIRE(params.value(QStringLiteral("filename")).toString() == QStringLiteral("a.jpg"));
        REQUIRE(params.value(QStringLiteral("data")).toString() == QStringLiteral("AQID"));
    }
    {
        Stand stand(Ok(R"({"result": [5, 6], "error": null})"));
        AnkiConnectClient client(Url(stand));
        REQUIRE(client.FindNotes(QStringLiteral("D"), QStringLiteral("F"), QStringLiteral("v")) ==
                QList<qint64>{5, 6});
        stand.wait();
        REQUIRE(Sent(stand).value(QStringLiteral("params")).toObject().value(QStringLiteral("query")).toString() ==
                QStringLiteral("\"deck:D\" \"F:v\""));
    }
}

TEST_CASE("SourceAddress: a card through VN Library's media add-on gets the game's address",
          "[reader][anki]") {
    REQUIRE(SourceAddress::Of(QString()).isEmpty());
    REQUIRE(SourceAddress::Of(QStringLiteral("not a game")).isEmpty());
    // The console's own page (tests/console.cpp); a console whose games have none has no address
    // to give, and the add-on is not asked.
    const QString url = SourceAddress::Of(TestOtherGame);
    if (*Reader::ConsoleTraits::GamePage == '\0') {
        REQUIRE(url.isEmpty());
        return;
    }
    REQUIRE(url.startsWith(QStringLiteral("http")));
    const QString title = Q(u"ファタモルガーナの館 <R>");

    // Stands for Anki: straight, or behind the add-on, which refuses a note whose field of
    // that name holds no web address, in the add-on's own words.
    QString address_field;
    QList<QMap<QString, QString>> sent;
    const auto add = [&](const QMap<QString, QString>& fields) -> qint64 {
        sent.append(fields);
        if (fields.value(QStringLiteral("Expression")) == Q(u"重複")) {
            throw AnkiError(QStringLiteral("cannot create note because it is a duplicate"));
        }
        if (!address_field.isEmpty() && !SourceAddress::HasAddress(fields.value(address_field))) {
            throw AnkiError(
                fields.value(address_field).trimmed().isEmpty()
                    ? QStringLiteral("Map %1 to {url} in Yomitan so game media can be matched "
                                     "safely")
                          .arg(address_field)
                    : Q(u"The %1 field must contain Yomitan’s {url}, not the page title")
                          .arg(address_field));
        }
        return 1496198395707;
    };
    const auto note = [&](const QMap<QString, QString>& fields, const QString& known = {}) {
        return SourceAddress::AddNote(add, fields, url, title, known);
    };
    const QString expression = QStringLiteral("Expression");

    // Straight to AnkiConnect nothing is asked for and nothing is added to the note.
    const auto plain = note({{expression, Q(u"館")}, {QStringLiteral("source"), Q(u"館の話")}});
    REQUIRE(plain.field.isEmpty());
    REQUIRE(sent.size() == 1);
    REQUIRE(sent.last().value(QStringLiteral("source")) == Q(u"館の話"));

    // Through the add-on: rejected once, then retried with the URL wrapping the field text,
    // requiring no manual configuration.
    address_field = QStringLiteral("source");
    const auto first = note({{expression, Q(u"館")}, {QStringLiteral("source"), Q(u"館の話")}});
    REQUIRE(first.id == 1496198395707);
    REQUIRE(first.field == QStringLiteral("source"));
    REQUIRE(sent.size() == 3);
    REQUIRE(sent.last().value(QStringLiteral("source")) ==
            QStringLiteral("<a href=\"%1\">%2</a>").arg(url, Q(u"館の話")));
    REQUIRE(sent.last().value(expression) == Q(u"館"));

    // Remembered, the next card is right the first time.
    const auto second = note({{expression, Q(u"扉")}, {QStringLiteral("source"), Q(u"館の話")}},
                             QStringLiteral("source"));
    REQUIRE(second.field == QStringLiteral("source"));
    REQUIRE(sent.size() == 4);

    // A field nothing was mapped to gets the game's title, as text.
    address_field = QStringLiteral("Source");
    const auto unmapped = note({{expression, Q(u"鐘")}});
    REQUIRE(unmapped.field == QStringLiteral("Source"));
    REQUIRE(sent.last().value(QStringLiteral("Source")) ==
            QStringLiteral("<a href=\"%1\">%2</a>").arg(url, Q(u"ファタモルガーナの館 &lt;R&gt;")));

    // A format that maps the field to {url}, as in Yomitan, needs no help.
    qsizetype before = sent.size();
    const auto mapped = note({{expression, Q(u"鍵")}, {QStringLiteral("Source"), url}});
    REQUIRE(mapped.field.isEmpty());
    REQUIRE(sent.size() == before + 1);
    REQUIRE(sent.last().value(QStringLiteral("Source")) == url);

    // Anything else Anki says is passed on, and asked once.
    before = sent.size();
    try {
        note({{expression, Q(u"重複")}, {QStringLiteral("Source"), url}});
        FAIL("no error was raised");
    } catch (const AnkiError& error) {
        REQUIRE(error.Message() == QStringLiteral("cannot create note because it is a duplicate"));
    }
    REQUIRE(sent.size() == before + 1);

    // The add-on's refusals are told from other errors.
    REQUIRE(SourceAddress::AskedFor(QStringLiteral(
                "Map Source to {url} in Yomitan so game media can be matched safely")) ==
            QStringLiteral("Source"));
    REQUIRE(SourceAddress::AskedFor(
                Q(u"The Source URL field must contain Yomitan’s {url}, not the page title")) ==
            QStringLiteral("Source URL"));
    REQUIRE(SourceAddress::AskedFor(QStringLiteral(
                "Map the Picture field in Yomitan (leave its template blank)"))
                .isEmpty());
    REQUIRE(SourceAddress::AskedFor(QStringLiteral("Connection key missing or incorrect."))
                .isEmpty());
    // Without a game there is no address to give: the note is left as it is.
    const QMap<QString, QString> fields{{QStringLiteral("Source"), QStringLiteral("x")}};
    REQUIRE(SourceAddress::With(fields, QStringLiteral("Source"), {}, QStringLiteral("T")) == fields);
}

TEST_CASE("Settings: the field the add-on asked an address for is remembered per Anki address",
          "[reader][anki]") {
    QTemporaryDir folder;
    ReaderSettings settings(folder.filePath(QStringLiteral("reader.ini")));
    const QString bridge = QStringLiteral("https://z13.example.ts.net:8776");
    REQUIRE(settings.AnkiAddressField(bridge).isEmpty());
    settings.SetValue(ReaderSettings::KeyAnkiAddressField,
                      ReaderSettings::AddressFieldValue(bridge, QStringLiteral("Source URL")));
    REQUIRE(settings.AnkiAddressField(bridge) == QStringLiteral("Source URL"));
    // Cards that go another way are not given the address unasked.
    REQUIRE(settings.AnkiAddressField(QStringLiteral("http://127.0.0.1:8765")).isEmpty());
}

TEST_CASE("AnkiConnectClient: what goes wrong is said", "[reader][anki]") {
    {
        Stand stand(Ok(R"({"result": null, "error": "cannot create note because it is a duplicate"})"));
        AnkiConnectClient client(Url(stand));
        try {
            client.AddNote(QStringLiteral("D"), QStringLiteral("M"), {}, {}, Duplicates::Allow);
            FAIL("no error was raised");
        } catch (const AnkiError& error) {
            REQUIRE(error.Message() == QStringLiteral("cannot create note because it is a duplicate"));
        }
    }
    {
        Stand stand("HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n");
        AnkiConnectClient client(Url(stand));
        REQUIRE_THROWS_AS(client.Version(), AnkiError);
    }
    {
        Stand stand(Ok("this is not json"));
        AnkiConnectClient client(Url(stand));
        REQUIRE_THROWS_AS(client.Version(), AnkiError);
    }
    // Nothing listening there.
    AnkiConnectClient nobody(QStringLiteral("http://127.0.0.1:1"), {}, 500, 500);
    REQUIRE_THROWS_AS(nobody.Version(), AnkiError);
    AnkiConnectClient empty{QString()};
    REQUIRE_THROWS_AS(empty.Version(), AnkiError);
    AnkiConnectClient wrong(QStringLiteral("ftp://127.0.0.1"));
    REQUIRE_THROWS_AS(wrong.Version(), AnkiError);
}

TEST_CASE("AnkiConnectClient: the key goes with every question of a multi, and a refused one is told apart", "[reader][anki]") {
    {
        Stand stand(Ok(R"({"result": [{"result": [5], "error": null}, {"result": [], "error": null}], "error": null})"));
        AnkiConnectClient client(Url(stand), QStringLiteral("secret"));
        REQUIRE(client.FindNotesEach(QStringLiteral("Mining"), QStringLiteral("Front"), {Q(u"道"), Q(u"面")}) ==
                QList<QList<qint64>>{{5}, {}});
        stand.wait();
        const QJsonArray actions = Sent(stand).value(QStringLiteral("params")).toObject().value(QStringLiteral("actions")).toArray();
        REQUIRE(actions.size() == 2);
        for (const QJsonValue& action : actions) {
            REQUIRE(action.toObject().value(QStringLiteral("key")).toString() == QStringLiteral("secret"));
        }
    }
    Stand stand(Ok(R"({"result": null, "error": "valid api key must be provided"})"));
    AnkiConnectClient client(Url(stand), QString());
    REQUIRE_THROWS_AS(client.Version(), AnkiKeyRefused);
}

TEST_CASE("AnkiConnectClient: a note is taken back out", "[reader][anki]") {
    Stand stand(Ok(R"({"result": null, "error": null})"));
    AnkiConnectClient client(Url(stand), QString());
    client.DeleteNotes({1496198395707, 12});
    stand.wait();
    REQUIRE(stand.request.contains(R"("action":"deleteNotes")"));
    REQUIRE(stand.request.contains(R"("notes":[1496198395707,12])"));
    // Nothing to take back: nothing is asked.
    AnkiConnectClient nowhere(QStringLiteral("http://127.0.0.1:1"), QString());
    nowhere.DeleteNotes({});
}

TEST_CASE("AnkiConnectClient: the browser is asked again while Anki is busy", "[reader][anki]") {
    {
        // AnkiConnect Extended refuses guiBrowse while any request of its own runs.
        Stand stand({Ok(R"({"result": null, "error": "A collection operation is active."})"),
                     Ok(R"({"result": null, "error": "A collection operation is active."})"),
                     Ok(R"({"result": [1496198395707], "error": null})")});
        AnkiConnectClient client(Url(stand));
        client.ShowNotes({1496198395707});
        stand.wait();
        REQUIRE(stand.answered == 3);
        REQUIRE(Sent(stand).value(QStringLiteral("action")).toString() == QStringLiteral("guiBrowse"));
    }
    {
        // Any other error is said at once.
        Stand stand(Ok(R"({"result": null, "error": "collection is not available"})"));
        AnkiConnectClient client(Url(stand));
        REQUIRE_THROWS_AS(client.ShowNotes({12}), AnkiError);
        stand.wait();
        REQUIRE(stand.answered == 1);
    }
}

// ---- Cards sent and cards that wait, against a pretend AnkiConnect ----

namespace {

/**
 * A small collection behind a pretend AnkiConnect: it answers every request it is sent, one per
 * connection, on a thread of its own, and keeps its notes and media. No Anki is involved.
 */
class MockAnki : public QThread {
public:
    struct Note {
        qint64 id{};
        QString deck;
        QString model;
        QMap<QString, QString> fields;
        QStringList tags;
    };

    MockAnki() {
        server.listen(QHostAddress::LocalHost, 0);
        port = server.serverPort();
        server.moveToThread(this);
        start();
    }
    ~MockAnki() override {
        stop = true;
        wait();
    }

    [[nodiscard]] QString Url() const {
        return QStringLiteral("127.0.0.1:%1").arg(port);
    }
    void Put(const Note& note) {
        QMutexLocker lock(&mutex);
        notes.append(note);
    }
    [[nodiscard]] QList<Note> Notes() {
        QMutexLocker lock(&mutex);
        return notes;
    }
    void Edit(qint64 id, const QString& field, const QString& value) {
        QMutexLocker lock(&mutex);
        for (Note& note : notes) {
            if (note.id == id) {
                note.fields.insert(field, value);
            }
        }
    }
    [[nodiscard]] Note NoteOf(qint64 id) {
        QMutexLocker lock(&mutex);
        for (const Note& note : std::as_const(notes)) {
            if (note.id == id) {
                return note;
            }
        }
        return {};
    }
    [[nodiscard]] QStringList Media() {
        QMutexLocker lock(&mutex);
        return media;
    }
    [[nodiscard]] QStringList Actions() {
        QMutexLocker lock(&mutex);
        return actions;
    }

    /// The decks and note types it has; a note for another is refused as AnkiConnect refuses it.
    QStringList decks{QStringLiteral("Mining")};
    QMap<QString, QStringList> models{{QStringLiteral("Game"), {QStringLiteral("Word"), QStringLiteral("Sentence"), QStringLiteral("Audio"), QStringLiteral("Picture")}},
                                      {QStringLiteral("Class"), {QStringLiteral("Word"), QStringLiteral("Sentence")}}};
    /// What is put before the name a file is stored under.
    QString media_prefix;
    /// The next addNote is carried out and its answer never sent.
    std::atomic<bool> drop_add_reply{false};

protected:
    void run() override {
        while (!stop) {
            if (!server.waitForNewConnection(20)) {
                continue;
            }
            QTcpSocket* socket = server.nextPendingConnection();
            QByteArray request;
            while (!request.contains("\r\n\r\n") && socket->waitForReadyRead(5000)) {
                request += socket->readAll();
            }
            const qsizetype head = request.indexOf("\r\n\r\n") + 4;
            const qsizetype at = request.toLower().indexOf("content-length:");
            const qsizetype length = request.mid(at + 15, request.indexOf('\r', at) - at - 15).trimmed().toLongLong();
            while (request.size() < head + length && socket->waitForReadyRead(5000)) {
                request += socket->readAll();
            }
            bool silent = false;
            const QJsonObject reply = Answer(QJsonDocument::fromJson(request.mid(head)).object(), silent);
            if (!silent) {
                const QByteArray body = QJsonDocument(reply).toJson(QJsonDocument::Compact);
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                              QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->waitForBytesWritten(5000);
            }
            socket->disconnectFromHost();
            delete socket;
        }
        server.close();
    }

private:
    static QJsonObject Result(const QJsonValue& value) {
        return {{QStringLiteral("result"), value}, {QStringLiteral("error"), QJsonValue()}};
    }
    static QJsonObject Error(const QString& text) {
        return {{QStringLiteral("result"), QJsonValue()}, {QStringLiteral("error"), text}};
    }

    /// The notes a search of the reader's finds: quoted terms "deck:X", "note:X" and "Field:value".
    QJsonArray Find(const QString& query) {
        static const QRegularExpression term{QStringLiteral("\"([^\":]+):([^\"]*)\"")};
        QJsonArray out;
        for (const Note& note : std::as_const(notes)) {
            bool matches = true;
            auto terms = term.globalMatch(query);
            while (terms.hasNext()) {
                const QRegularExpressionMatch one = terms.next();
                const QString name = one.captured(1);
                const QString value = one.captured(2);
                matches = matches && (name == QStringLiteral("deck")   ? note.deck == value
                                      : name == QStringLiteral("note") ? note.model == value
                                                                       : note.fields.value(name) == value);
            }
            if (matches) {
                out.append(note.id);
            }
        }
        return out;
    }

    QJsonObject Answer(const QJsonObject& request, bool& silent) {
        QMutexLocker lock(&mutex);
        const QString action = request.value(QStringLiteral("action")).toString();
        const QJsonObject params = request.value(QStringLiteral("params")).toObject();
        actions.append(action);
        if (action == QStringLiteral("version")) {
            return Result(6);
        }
        if (action == QStringLiteral("modelFieldNames")) {
            const QString model = params.value(QStringLiteral("modelName")).toString();
            return models.contains(model) ? Result(QJsonArray::fromStringList(models.value(model)))
                                          : Error(QStringLiteral("model was not found: ") + model);
        }
        if (action == QStringLiteral("findNotes")) {
            return Result(Find(params.value(QStringLiteral("query")).toString()));
        }
        if (action == QStringLiteral("storeMediaFile")) {
            const QString name = media_prefix + params.value(QStringLiteral("filename")).toString();
            media.append(name);
            return Result(name);
        }
        if (action == QStringLiteral("notesInfo")) {
            QJsonArray out;
            for (const QJsonValue& id : params.value(QStringLiteral("notes")).toArray()) {
                for (const Note& note : std::as_const(notes)) {
                    if (note.id == id.toInteger()) {
                        QJsonObject fields;
                        for (auto it = note.fields.constBegin(); it != note.fields.constEnd(); ++it) {
                            fields.insert(it.key(), QJsonObject{{QStringLiteral("value"), it.value()}});
                        }
                        out.append(QJsonObject{{QStringLiteral("noteId"), note.id},
                                               {QStringLiteral("modelName"), note.model},
                                               {QStringLiteral("fields"), fields}});
                    }
                }
            }
            return Result(out);
        }
        if (action == QStringLiteral("addNote")) {
            const QJsonObject sent = params.value(QStringLiteral("note")).toObject();
            Note note;
            note.deck = sent.value(QStringLiteral("deckName")).toString();
            note.model = sent.value(QStringLiteral("modelName")).toString();
            if (!decks.contains(note.deck)) {
                return Error(QStringLiteral("deck was not found: ") + note.deck);
            }
            if (!models.contains(note.model)) {
                return Error(QStringLiteral("model was not found: ") + note.model);
            }
            const QJsonObject fields = sent.value(QStringLiteral("fields")).toObject();
            for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
                note.fields.insert(it.key(), it.value().toString());
            }
            for (const QJsonValue& tag : sent.value(QStringLiteral("tags")).toArray()) {
                note.tags.append(tag.toString());
            }
            note.id = next_id++;
            notes.append(note);
            silent = drop_add_reply.exchange(false);
            return Result(note.id);
        }
        if (action == QStringLiteral("updateNoteFields")) {
            const QJsonObject sent = params.value(QStringLiteral("note")).toObject();
            const QJsonObject fields = sent.value(QStringLiteral("fields")).toObject();
            for (Note& note : notes) {
                if (note.id == sent.value(QStringLiteral("id")).toInteger()) {
                    for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
                        note.fields.insert(it.key(), it.value().toString());
                    }
                }
            }
            return Result(QJsonValue());
        }
        if (action == QStringLiteral("deleteNotes")) {
            for (const QJsonValue& id : params.value(QStringLiteral("notes")).toArray()) {
                notes.removeIf([&](const Note& note) { return note.id == id.toInteger(); });
            }
            return Result(QJsonValue());
        }
        if (action == QStringLiteral("addTags")) {
            return Result(QJsonValue());
        }
        return Error(QStringLiteral("unsupported action"));
    }

    QTcpServer server;
    int port{};
    std::atomic<bool> stop{false};
    QMutex mutex;
    QList<Note> notes;
    QStringList media;
    QStringList actions;
    qint64 next_id{1000};
};

const QString Word = QStringLiteral("Word");
const QString Sentence = QStringLiteral("Sentence");
const QString Audio = QStringLiteral("Audio");
const QString Picture = QStringLiteral("Picture");

/// A card for 猫 with a picture and a clip, as the miner builds one.
CardJob CatJob(bool update, Duplicates duplicates) {
    CardJob job;
    job.deck = QStringLiteral("Mining");
    job.model = QStringLiteral("Game");
    job.tags = {QStringLiteral("furoshiki")};
    job.duplicates = duplicates;
    job.update_existing = update;
    job.scope = QStringLiteral("Mining");
    job.key_field = Word;
    job.templates = {{Word, QStringLiteral("{expression}")},
                     {Sentence, QStringLiteral("{sentence}")},
                     {Audio, QStringLiteral("{audio}{word-audio}")},
                     {Picture, QStringLiteral("{screenshot}")}};
    job.picture = QStringLiteral("reader_home_1765500000000.jpg");
    job.clip = QStringLiteral("reader_home_1765500000000.ogg");
    job.word_expression = QStringLiteral("猫");
    job.word_reading = QStringLiteral("ねこ");
    job.word_audio = WordAudio::FileName(job.word_expression, job.word_reading);
    job.fields = {{Word, QStringLiteral("猫")},
                  {Sentence, QStringLiteral("猫がいる。")},
                  {Audio, CardBuilder::SoundTag(job.clip) + CardBuilder::SoundTag(job.word_audio)},
                  {Picture, CardBuilder::PictureTag(job.picture)}};
    return job;
}

const CardDelivery::Media CatMedia{QByteArray(300, 'p'), QByteArray(500, 'c')};

/// Delivery options whose pronunciation source answers `spoken` (nothing: no recording to be had).
CardDelivery::Options OptionsWith(const QByteArray& spoken) {
    CardDelivery::Options options;
    options.word_sources = {QStringLiteral("jpod")};
    options.fetcher = [spoken](const QString&) { return spoken; };
    return options;
}

const QByteArray Spoken(4096, 's');

} // namespace

TEST_CASE("CardDelivery: a new card gets its files under the names Anki stored them", "[reader][anki][queue]") {
    MockAnki anki;
    anki.media_prefix = QStringLiteral("x_");
    AnkiConnectClient client(anki.Url());
    CardJob job = CatJob(false, Duplicates::RefuseInDeck);
    const CardDelivery::Delivered delivered = CardDelivery::Deliver(client, job, CatMedia, OptionsWith(Spoken));
    REQUIRE(delivered.kind == CardDelivery::Delivered::Kind::Added);
    const MockAnki::Note note = anki.NoteOf(delivered.note);
    REQUIRE(note.fields.value(Picture) == QStringLiteral("<img src=\"x_reader_home_1765500000000.jpg\">"));
    REQUIRE(note.fields.value(Audio) == QStringLiteral("[sound:x_reader_home_1765500000000.ogg][sound:x_") + job.word_audio + u']');
    REQUIRE(anki.Media().size() == 3);

    // The word is there now: a second card is not added, and nothing is uploaded for it.
    CardJob again = CatJob(false, Duplicates::RefuseInDeck);
    REQUIRE(CardDelivery::Deliver(client, again, CatMedia, OptionsWith(Spoken)).kind == CardDelivery::Delivered::Kind::Exists);
    REQUIRE(anki.Media().size() == 3);
    REQUIRE(anki.Notes().size() == 1);

    // No recording to be had: the pronunciation's place is left out of a new card.
    CardJob silent = CatJob(false, Duplicates::Allow);
    const CardDelivery::Delivered third = CardDelivery::Deliver(client, silent, CatMedia, OptionsWith({}));
    REQUIRE(anki.NoteOf(third.note).fields.value(Audio) == QStringLiteral("[sound:x_reader_home_1765500000000.ogg]"));
}

TEST_CASE("CardDelivery: a card is taken back only while every field is as it was sent", "[reader][anki][queue]") {
    MockAnki anki;
    AnkiConnectClient client(anki.Url());
    const auto deliver = [&] {
        CardJob job = CatJob(false, Duplicates::Allow);
        return CardDelivery::Deliver(client, job, CatMedia, OptionsWith(Spoken));
    };

    const CardDelivery::Delivered untouched = deliver();
    REQUIRE(CardDelivery::TakeBack(client, untouched) == CardDelivery::Taken::Removed);
    REQUIRE(anki.Notes().isEmpty());
    // Gone already: no failure.
    REQUIRE(CardDelivery::TakeBack(client, untouched) == CardDelivery::Taken::Removed);

    // Another word, another sentence, a style, a remark in a field that was left empty, and a
    // picture taken out.
    const QList<std::pair<QString, QString>> edits{{Word, QStringLiteral("犬")},
                                                   {Sentence, QStringLiteral("another sentence")},
                                                   {Word, QStringLiteral("<b>猫</b>")},
                                                   {QStringLiteral("Notes"), QStringLiteral("mine")},
                                                   {Picture, QString()}};
    for (const auto& [field, value] : edits) {
        const CardDelivery::Delivered card = deliver();
        anki.Edit(card.note, field, value);
        REQUIRE(CardDelivery::TakeBack(client, card) == CardDelivery::Taken::Changed);
        REQUIRE(anki.NoteOf(card.note).id == card.note);
    }
}

TEST_CASE("CardDelivery: an update never lands on a note of another note type", "[reader][anki][queue]") {
    MockAnki anki;
    AnkiConnectClient client(anki.Url());
    // An older game note and a newer class note for the same word, both with Word and Sentence.
    anki.Put({10, QStringLiteral("Mining"), QStringLiteral("Game"), {{Word, QStringLiteral("猫")}, {Sentence, QStringLiteral("old game line")}}, {}});
    anki.Put({20, QStringLiteral("Mining"), QStringLiteral("Class"), {{Word, QStringLiteral("猫")}, {Sentence, QStringLiteral("class sentence")}}, {}});

    CardJob job = CatJob(true, Duplicates::Allow);
    const CardDelivery::Delivered delivered = CardDelivery::Deliver(client, job, CatMedia, OptionsWith(Spoken));
    REQUIRE(delivered.kind == CardDelivery::Delivered::Kind::Updated);
    REQUIRE(delivered.note == 10);
    REQUIRE(delivered.existing == QList<qint64>{10, 20});
    REQUIRE(anki.NoteOf(10).fields.value(Sentence) == QStringLiteral("猫がいる。"));
    REQUIRE(anki.NoteOf(20).fields.value(Sentence) == QStringLiteral("class sentence"));
    REQUIRE(anki.NoteOf(10).fields.value(Word) == QStringLiteral("猫"));

    // Only the class note has the word. With duplicates refused the word counts as there and
    // nothing is written; with duplicates allowed the card becomes a note of its own type.
    MockAnki other;
    AnkiConnectClient second(other.Url());
    other.Put({20, QStringLiteral("Mining"), QStringLiteral("Class"), {{Word, QStringLiteral("猫")}, {Sentence, QStringLiteral("class sentence")}}, {}});
    CardJob refused = CatJob(true, Duplicates::RefuseInDeck);
    REQUIRE(CardDelivery::Deliver(second, refused, CatMedia, OptionsWith(Spoken)).kind == CardDelivery::Delivered::Kind::Exists);
    REQUIRE(other.Notes().size() == 1);
    CardJob allowed = CatJob(true, Duplicates::Allow);
    const CardDelivery::Delivered added = CardDelivery::Deliver(second, allowed, CatMedia, OptionsWith(Spoken));
    REQUIRE(added.kind == CardDelivery::Delivered::Kind::Added);
    REQUIRE(other.NoteOf(added.note).model == QStringLiteral("Game"));
    REQUIRE(other.NoteOf(20).fields.value(Sentence) == QStringLiteral("class sentence"));
}

TEST_CASE("CardDelivery: an update of a field with both audio markers keeps the pronunciation", "[reader][anki][queue]") {
    MockAnki anki;
    AnkiConnectClient client(anki.Url());
    const QString word_file = WordAudio::FileName(QStringLiteral("猫"), QStringLiteral("ねこ"));
    anki.Put({10, QStringLiteral("Mining"), QStringLiteral("Game"),
              {{Word, QStringLiteral("猫")}, {Audio, QStringLiteral("[sound:reader_home_1700000000000.ogg][sound:") + word_file + u']'}}, {}});

    // No recording can be fetched (offline): the one the note has stays beside the new clip.
    CardJob job = CatJob(true, Duplicates::RefuseInDeck);
    REQUIRE(CardDelivery::Deliver(client, job, CatMedia, OptionsWith({})).kind == CardDelivery::Delivered::Kind::Updated);
    REQUIRE(anki.NoteOf(10).fields.value(Audio) == QStringLiteral("[sound:reader_home_1765500000000.ogg][sound:") + word_file + u']');

    // A sound in the field that the app cannot tell from a pronunciation: the field is left alone,
    // the rest of the note is updated.
    MockAnki other;
    AnkiConnectClient second(other.Url());
    other.Put({10, QStringLiteral("Mining"), QStringLiteral("Game"),
               {{Word, QStringLiteral("猫")}, {Audio, QStringLiteral("[sound:old.ogg][sound:forvo_neko.mp3]")}}, {}});
    CardJob unsure = CatJob(true, Duplicates::RefuseInDeck);
    REQUIRE(CardDelivery::Deliver(second, unsure, CatMedia, OptionsWith({})).kind == CardDelivery::Delivered::Kind::Updated);
    REQUIRE(other.NoteOf(10).fields.value(Audio) == QStringLiteral("[sound:old.ogg][sound:forvo_neko.mp3]"));
    REQUIRE(other.NoteOf(10).fields.value(Sentence) == QStringLiteral("猫がいる。"));

    // With a recording fetched, both sounds are written new.
    CardJob fetched = CatJob(true, Duplicates::RefuseInDeck);
    REQUIRE(CardDelivery::Deliver(second, fetched, CatMedia, OptionsWith(Spoken)).kind == CardDelivery::Delivered::Kind::Updated);
    REQUIRE(other.NoteOf(10).fields.value(Audio) == QStringLiteral("[sound:reader_home_1765500000000.ogg][sound:") + word_file + u']');
}

TEST_CASE("CardQueue: a card Anki refuses stays until it is sent again or discarded", "[reader][anki][queue]") {
    QTemporaryDir folder;
    CardQueue queue(folder.filePath(QStringLiteral("card-queue")));
    CardJob job = CatJob(false, Duplicates::RefuseInDeck);
    REQUIRE_FALSE(queue.Keep(job, CatMedia).isEmpty());
    CardJob dog = CatJob(false, Duplicates::RefuseInDeck);
    dog.deck = QStringLiteral("Mining 2");
    dog.scope = dog.deck;
    dog.fields[Word] = QStringLiteral("犬");
    dog.picture.clear();
    dog.clip.clear();
    dog.word_audio.clear();
    dog.fields[Audio].clear();
    dog.fields[Picture].clear();
    REQUIRE_FALSE(queue.Keep(dog, {}).isEmpty());
    REQUIRE(queue.Count() == 2);

    // The deck was renamed before Anki came back: the first card is refused. The version
    // request still answers, and the card is neither dropped nor in the way of the second.
    MockAnki anki;
    anki.decks = {QStringLiteral("Mining 2")};
    AnkiConnectClient client(anki.Url());
    REQUIRE(client.Version() == 6);
    REQUIRE(queue.Flush(client, OptionsWith(Spoken)));
    QList<CardQueue::Entry> jobs = queue.Jobs();
    REQUIRE(jobs.size() == 1);
    REQUIRE(jobs[0].NeedsAnswer());
    REQUIRE(jobs[0].job.refused.contains(QStringLiteral("deck was not found")));
    REQUIRE(jobs[0].job.Title() == QStringLiteral("猫"));
    REQUIRE(QFile::exists(folder.filePath(QStringLiteral("card-queue/") + job.picture)));
    REQUIRE(QFile::exists(folder.filePath(QStringLiteral("card-queue/") + job.clip)));
    REQUIRE(anki.Notes().size() == 1);
    REQUIRE(anki.Notes()[0].fields.value(Word) == QStringLiteral("犬"));

    // A refused card is not sent again by itself.
    const qsizetype asked = anki.Actions().count(QStringLiteral("addNote"));
    REQUIRE(queue.Flush(client, OptionsWith(Spoken)));
    REQUIRE(anki.Actions().count(QStringLiteral("addNote")) == asked);

    // The deck is back: the user's retry sends the card, and its files leave the queue.
    anki.decks = {QStringLiteral("Mining"), QStringLiteral("Mining 2")};
    REQUIRE(queue.Retry(jobs[0].id, client, OptionsWith(Spoken)).isEmpty());
    REQUIRE(queue.Count() == 0);
    REQUIRE(anki.Notes().size() == 2);
    REQUIRE_FALSE(QFile::exists(folder.filePath(QStringLiteral("card-queue/") + job.picture)));

    // A refused card can also be discarded, with its files.
    REQUIRE_FALSE(queue.Keep(CatJob(false, Duplicates::Allow), CatMedia).isEmpty());
    anki.decks = {};
    REQUIRE(queue.Flush(client, OptionsWith(Spoken)));
    jobs = queue.Jobs();
    REQUIRE(jobs.size() == 1);
    REQUIRE(jobs[0].NeedsAnswer());
    queue.Discard(jobs[0].id);
    REQUIRE(queue.Count() == 0);
    REQUIRE(QDir(folder.filePath(QStringLiteral("card-queue"))).entryList(QDir::Files).isEmpty());
}

TEST_CASE("CardQueue: Anki going away keeps every card, and a lost answer does not make two notes", "[reader][anki][queue]") {
    QTemporaryDir folder;
    CardQueue queue(folder.filePath(QStringLiteral("card-queue")));
    const QString id = queue.Keep(CatJob(false, Duplicates::Allow), CatMedia);
    REQUIRE(queue.Jobs().size() == 1);
    REQUIRE(queue.Jobs()[0].id == id);

    // Nothing listens at the address: the card waits on.
    AnkiConnectClient nowhere(QStringLiteral("http://127.0.0.1:1"), QString(), 300, 300);
    REQUIRE_FALSE(queue.Flush(nowhere, OptionsWith(Spoken)));
    REQUIRE(queue.Count() == 1);
    REQUIRE_FALSE(queue.Jobs()[0].NeedsAnswer());

    // Anki adds the note and its answer is lost: the card stays, marked as sent.
    MockAnki anki;
    anki.drop_add_reply = true;
    AnkiConnectClient client(anki.Url(), QString(), 2000, 600);
    REQUIRE_FALSE(queue.Flush(client, OptionsWith(Spoken)));
    REQUIRE(queue.Count() == 1);
    REQUIRE(queue.Jobs()[0].job.sent);
    REQUIRE(anki.Notes().size() == 1);

    // The next try finds the note that arrived and adds no second one.
    QList<qint64> delivered;
    REQUIRE(queue.Flush(client, OptionsWith(Spoken), [&](const CardQueue::Entry& entry, const CardDelivery::Delivered& result) {
        REQUIRE(entry.id == id);
        delivered.append(result.note);
    }));
    REQUIRE(queue.Count() == 0);
    REQUIRE(anki.Notes().size() == 1);
    REQUIRE(delivered == QList<qint64>{anki.Notes()[0].id});
    REQUIRE_FALSE(queue.Discard(id)); // it has left the queue

    // A card that still waits can be taken back.
    const QString second = queue.Keep(CatJob(false, Duplicates::Allow), CatMedia);
    REQUIRE(queue.Discard(second));
    REQUIRE(queue.Count() == 0);
}

TEST_CASE("CardQueue: a waiting card follows Update existing card as a live one does", "[reader][anki][queue]") {
    QTemporaryDir folder;
    CardQueue queue(folder.filePath(QStringLiteral("card-queue")));
    MockAnki anki;
    AnkiConnectClient client(anki.Url());
    anki.Put({10, QStringLiteral("Mining"), QStringLiteral("Game"), {{Word, QStringLiteral("猫")}, {Sentence, QStringLiteral("old line")}}, {}});

    // Allow duplicates with Update existing card, mined offline: the note is updated, not doubled.
    REQUIRE_FALSE(queue.Keep(CatJob(true, Duplicates::Allow), CatMedia).isEmpty());
    REQUIRE(queue.Flush(client, OptionsWith(Spoken)));
    REQUIRE(queue.Count() == 0);
    REQUIRE(anki.Notes().size() == 1);
    REQUIRE(anki.NoteOf(10).fields.value(Sentence) == QStringLiteral("猫がいる。"));
    REQUIRE(anki.NoteOf(10).fields.value(Picture) == QStringLiteral("<img src=\"reader_home_1765500000000.jpg\">"));

    // A card kept by an older version says nothing about updating: it is added only where the
    // word is new, whatever the settings are today.
    const QString old_folder = folder.filePath(QStringLiteral("card-queue"));
    QFile old_job(old_folder + QStringLiteral("/1700000000000.json"));
    REQUIRE(old_job.open(QIODevice::WriteOnly));
    old_job.write(R"({"deck":"Mining","model":"Game","tags":["furoshiki"],"duplicates":1,)"
                  R"("fields":{"Word":"猫","Sentence":"from the old queue"}})");
    old_job.close();
    REQUIRE(queue.Flush(client, OptionsWith(Spoken)));
    REQUIRE(queue.Count() == 0);
    REQUIRE(anki.Notes().size() == 1);
    REQUIRE(anki.NoteOf(10).fields.value(Sentence) == QStringLiteral("猫がいる。"));
}

TEST_CASE("CardQueue: a card is kept only with its files, and one whose file is gone asks first", "[reader][anki][queue]") {
    QTemporaryDir folder;
    // The queue's place is taken by a file: nothing can be written, and nothing is kept.
    QFile blocker(folder.filePath(QStringLiteral("blocked")));
    REQUIRE(blocker.open(QIODevice::WriteOnly));
    blocker.close();
    CardQueue blocked(folder.filePath(QStringLiteral("blocked")));
    REQUIRE(blocked.Keep(CatJob(false, Duplicates::Allow), CatMedia).isEmpty());
    REQUIRE(blocked.Count() == 0);

    CardQueue queue(folder.filePath(QStringLiteral("card-queue")));
    const CardJob job = CatJob(false, Duplicates::Allow);
    REQUIRE_FALSE(queue.Keep(job, CatMedia).isEmpty());
    REQUIRE(queue.Keep(CatJob(false, Duplicates::Allow), {QByteArray(), QByteArray()}).isEmpty());
    REQUIRE(queue.Count() == 1);

    // The clip is removed before Anki is back: the card is not sent with a field that names a
    // file Anki does not have, and it waits for an answer without holding up the queue.
    QFile::remove(folder.filePath(QStringLiteral("card-queue/") + job.clip));
    MockAnki anki;
    AnkiConnectClient client(anki.Url());
    REQUIRE(queue.Flush(client, OptionsWith(Spoken)));
    QList<CardQueue::Entry> jobs = queue.Jobs();
    REQUIRE(jobs.size() == 1);
    REQUIRE(jobs[0].NeedsAnswer());
    REQUIRE(jobs[0].job.missing == QStringList{QStringLiteral("clip")});
    REQUIRE(anki.Notes().isEmpty());

    // Sent without it: the clip's place is left out, the picture and the pronunciation are there.
    REQUIRE(queue.SendWithoutMissing(jobs[0].id, client, OptionsWith(Spoken)).isEmpty());
    REQUIRE(queue.Count() == 0);
    REQUIRE(anki.Notes().size() == 1);
    REQUIRE(anki.Notes()[0].fields.value(Audio) == CardBuilder::SoundTag(job.word_audio));
    REQUIRE(anki.Notes()[0].fields.value(Picture) == CardBuilder::PictureTag(job.picture));
}
