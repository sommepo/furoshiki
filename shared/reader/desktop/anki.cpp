// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <memory>
#include <utility>
#include <QElapsedTimer>
#include <QThread>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSslSocket>
#include <QTcpSocket>
#include <QUrl>
#include <QRegularExpression>
#include "reader/desktop/anki.h"
#include "reader/desktop/text_line.h"
#include "reader/core/console.h"

namespace ReaderApp {

namespace {

constexpr qsizetype MaxHeaderBytes = 16 * 1024;
constexpr qsizetype MaxReplyBytes = AnkiConnectClient::MaxReplyBytes;

/// The first bytes of an answer, on one line, for the log.
QString Start(const QByteArray& bytes) {
    QString text = QString::fromUtf8(bytes.left(120));
    text.replace(u'\r', u' ').replace(u'\n', u' ');
    return bytes.size() > 120 ? text + QStringLiteral("...") : text;
}

QStringList Strings(const QJsonValue& value) {
    if (!value.isArray()) {
        throw AnkiError(QStringLiteral("Couldn't understand AnkiConnect's answer. Update the AnkiConnect add-on"));
    }
    QStringList out;
    for (const QJsonValue& item : value.toArray()) {
        out.append(item.toString());
    }
    return out;
}

/// Reads until `socket` has at least `count` bytes, it closes, or time runs out.
bool WaitForBytes(QTcpSocket& socket, qsizetype count, QElapsedTimer& timer, int timeout_ms) {
    while (socket.bytesAvailable() < count) {
        const qint64 left = timeout_ms - timer.elapsed();
        if (left <= 0) {
            return false;
        }
        if (!socket.waitForReadyRead(static_cast<int>(left))) {
            return socket.bytesAvailable() >= count;
        }
    }
    return true;
}

} // namespace

QString AnkiSearch::Escape(const QString& text) {
    QString out;
    out.reserve(text.size() + 8);
    for (const QChar c : text) {
        if (c == u'\\' || c == u'"' || c == u'*' || c == u'_') {
            out += u'\\';
        }
        out += c;
    }
    return out;
}

QString AnkiSearch::FieldIs(const QString& deck, const QString& field, const QString& value) {
    QString out;
    if (!deck.isEmpty()) {
        out += QStringLiteral("\"deck:") + Escape(deck) + QStringLiteral("\" ");
    }
    // A colon in the field's name would end the name early; one in the value is harmless.
    QString name = Escape(field);
    name.replace(u':', QStringLiteral("\\:"));
    out += u'"' + name + u':' + Escape(value) + u'"';
    return out;
}

QString AnkiSearch::HasField(const QString& deck, const QString& field) {
    QString out;
    if (!deck.isEmpty()) {
        out += QStringLiteral("\"deck:") + Escape(deck) + QStringLiteral("\" ");
    }
    QString name = Escape(field);
    name.replace(u':', QStringLiteral("\\:"));
    // "_*": one character or more, so a note whose field is empty is not one of them.
    out += u'"' + name + QStringLiteral(":_*\"");
    return out;
}

QString AnkiSearch::Notes(const QList<qint64>& note_ids) {
    QStringList ids;
    for (const qint64 id : note_ids) {
        ids.append(QString::number(id));
    }
    return QStringLiteral("nid:") + ids.join(u',');
}

namespace SourceAddress {

namespace {
const QRegularExpression& Address() {
    static const QRegularExpression address{QStringLiteral("https?://[^\\s<>\"']+")};
    return address;
}
} // namespace

QString Of(const QString& title_id) {
    // The game's page as the console has it (reader/core/console.h), for an ID of its form.
    namespace Traits = Reader::ConsoleTraits;
    static const QRegularExpression id{
        QRegularExpression::anchoredPattern(QString::fromLatin1(Traits::GameIdPattern))};
    const QString trimmed = title_id.trimmed();
    const QString key = Traits::GameIdUpper ? trimmed.toUpper() : trimmed.toLower();
    // A console whose games have no page of their own says so with an empty one.
    if (*Traits::GamePage == '\0' || !id.match(key).hasMatch()) {
        return {};
    }
    QString in_page = Traits::GamePageUpper ? key.toUpper() : key.toLower();
    if (Traits::GamePageWithoutHyphens) {
        in_page.remove(u'-');
    }
    return QString::fromLatin1(Traits::GamePage).arg(in_page);
}

QString AskedFor(const QString& error) {
    static const QRegularExpression shapes[] = {
        QRegularExpression{QStringLiteral("^Map (.+?) to \\{url\\} in Yomitan")},
        QRegularExpression{QStringLiteral("^The (.+?) field must contain Yomitan.s \\{url\\}")},
    };
    const QString text = error.trimmed();
    for (const QRegularExpression& shape : shapes) {
        const QRegularExpressionMatch match = shape.match(text);
        if (match.hasMatch() && !match.captured(1).trimmed().isEmpty()) {
            return match.captured(1);
        }
    }
    return {};
}

bool HasAddress(const QString& value) {
    return Address().match(value).hasMatch();
}

QMap<QString, QString> With(const QMap<QString, QString>& fields, const QString& field,
                            const QString& url, const QString& title) {
    const QString held = fields.value(field);
    if (url.isEmpty() || field.isEmpty() || HasAddress(held)) {
        return fields;
    }
    QString shown = held.trimmed().isEmpty() ? EscapeHtml(title) : held;
    if (shown.trimmed().isEmpty()) {
        shown = EscapeHtml(url);
    }
    QMap<QString, QString> out = fields;
    out.insert(field, QStringLiteral("<a href=\"%1\">%2</a>").arg(EscapeHtml(url), shown));
    return out;
}

Added AddNote(const std::function<qint64(const QMap<QString, QString>&)>& add,
              const QMap<QString, QString>& fields, const QString& url, const QString& title,
              const QString& known) {
    const QMap<QString, QString> first = known.isEmpty() ? fields : With(fields, known, url, title);
    try {
        return {add(first), first == fields ? QString() : known};
    } catch (const AnkiError& error) {
        const QString field = AskedFor(error.Message());
        if (field.isEmpty()) {
            throw;
        }
        const QMap<QString, QString> second = With(first, field, url, title);
        if (second == first) {
            throw; // nothing to give, or it has one and is refused all the same
        }
        return {add(second), field};
    }
}

} // namespace SourceAddress

AnkiConnectClient::AnkiConnectClient(QString url_, QString key_, int connect_timeout_ms_,
                                     int read_timeout_ms_)
    : url{std::move(url_)}, key{std::move(key_)}, connect_timeout_ms{connect_timeout_ms_},
      read_timeout_ms{read_timeout_ms_} {}

QStringList AnkiConnectClient::DeckNames() {
    return Strings(Invoke(QStringLiteral("deckNames")));
}

QStringList AnkiConnectClient::ModelNames() {
    return Strings(Invoke(QStringLiteral("modelNames")));
}

QStringList AnkiConnectClient::FieldNames(const QString& model) {
    const QJsonObject params{{QStringLiteral("modelName"), model}};
    return Strings(Invoke(QStringLiteral("modelFieldNames"), &params));
}

QString AnkiConnectClient::StoreMedia(const QByteArray& data, const QString& preferred_name) {
    const QJsonObject params{{QStringLiteral("filename"), preferred_name},
                             {QStringLiteral("data"), QString::fromLatin1(data.toBase64())}};
    const QJsonValue result = Invoke(QStringLiteral("storeMediaFile"), &params);
    const QString stored = result.toString();
    return stored.isEmpty() ? preferred_name : stored;
}

qint64 AnkiConnectClient::AddNote(const QString& deck, const QString& model,
                                  const QMap<QString, QString>& fields, const QStringList& tags,
                                  Duplicates duplicates) {
    QJsonObject options{{QStringLiteral("allowDuplicate"), duplicates == Duplicates::Allow}};
    if (duplicates == Duplicates::RefuseInDeck) {
        options.insert(QStringLiteral("duplicateScope"), QStringLiteral("deck"));
        options.insert(QStringLiteral("duplicateScopeOptions"),
                       QJsonObject{{QStringLiteral("deckName"), deck},
                                   {QStringLiteral("checkChildren"), true}});
    }
    QJsonObject field_values;
    for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
        field_values.insert(it.key(), it.value());
    }
    const QJsonObject note{{QStringLiteral("deckName"), deck},
                           {QStringLiteral("modelName"), model},
                           {QStringLiteral("fields"), field_values},
                           {QStringLiteral("tags"), QJsonArray::fromStringList(tags)},
                           {QStringLiteral("options"), options}};
    const QJsonObject params{{QStringLiteral("note"), note}};
    const QJsonValue result = Invoke(QStringLiteral("addNote"), &params);
    if (!result.isDouble()) {
        throw AnkiError(QStringLiteral("Anki didn't add the card. Check the deck and note type in Anki setup"));
    }
    return result.toInteger();
}

void AnkiConnectClient::UpdateNote(qint64 note_id, const QMap<QString, QString>& fields, const QStringList& tags) {
    if (!fields.isEmpty()) {
        QJsonObject field_values;
        for (auto it = fields.constBegin(); it != fields.constEnd(); ++it) {
            field_values.insert(it.key(), it.value());
        }
        const QJsonObject params{{QStringLiteral("note"), QJsonObject{{QStringLiteral("id"), note_id}, {QStringLiteral("fields"), field_values}}}};
        Invoke(QStringLiteral("updateNoteFields"), &params);
    }
    if (!tags.isEmpty()) {
        const QJsonObject params{{QStringLiteral("notes"), QJsonArray{note_id}}, {QStringLiteral("tags"), tags.join(u' ')}};
        Invoke(QStringLiteral("addTags"), &params);
    }
}

QList<qint64> AnkiConnectClient::FindNotes(const QString& deck, const QString& field,
                                           const QString& value) {
    return FindNotesWhere(AnkiSearch::FieldIs(deck, field, value));
}

namespace {
QList<qint64> Ids(const QJsonValue& result) {
    if (!result.isArray()) {
        throw AnkiError(QStringLiteral("Couldn't understand AnkiConnect's answer. Update the AnkiConnect add-on"));
    }
    QList<qint64> out;
    for (const QJsonValue& id : result.toArray()) {
        out.append(id.toInteger());
    }
    return out;
}
} // namespace

QList<QList<qint64>> AnkiConnectClient::FindNotesEach(const QString& deck, const QString& field,
                                                      const QStringList& values) {
    if (values.isEmpty()) {
        return {};
    }
    // Deduplicate identical key values (for example several readings of one kanji expression)
    // so AnkiConnect runs each full-field search only once.
    QStringList unique;
    QHash<QString, qsizetype> index_of;
    QList<qsizetype> map_to;
    map_to.reserve(values.size());
    for (const QString& value : values) {
        const auto found = index_of.constFind(value);
        if (found != index_of.constEnd()) {
            map_to.append(*found);
        } else {
            const qsizetype slot = unique.size();
            index_of.insert(value, slot);
            unique.append(value);
            map_to.append(slot);
        }
    }
    QJsonArray actions;
    for (const QString& value : std::as_const(unique)) {
        actions.append(QJsonObject{
            {QStringLiteral("action"), QStringLiteral("findNotes")},
            {QStringLiteral("version"), 6},
            {QStringLiteral("params"),
             QJsonObject{{QStringLiteral("query"), AnkiSearch::FieldIs(deck, field, value)}}}});
    }
    const QJsonObject params{{QStringLiteral("actions"), actions}};
    const QJsonValue result = Invoke(QStringLiteral("multi"), &params);
    if (!result.isArray() || result.toArray().size() != unique.size()) {
        throw AnkiError(QStringLiteral("Couldn't understand AnkiConnect's answer. Update the AnkiConnect add-on"));
    }
    QList<QList<qint64>> unique_out;
    unique_out.reserve(unique.size());
    for (const QJsonValue& item : result.toArray()) {
        // An action that names its version is answered as a reply of its own, with its error;
        // an older AnkiConnect answers with the bare result.
        if (item.isObject()) {
            const QJsonObject reply = item.toObject();
            const QJsonValue error = reply.value(QStringLiteral("error"));
            if (!error.isNull() && !error.isUndefined()) {
                throw AnkiError(error.isString() ? error.toString()
                                                 : QStringLiteral("AnkiConnect reported an error"));
            }
            unique_out.append(Ids(reply.value(QStringLiteral("result"))));
        } else {
            unique_out.append(Ids(item));
        }
    }
    QList<QList<qint64>> out;
    out.reserve(values.size());
    for (const qsizetype slot : map_to) {
        out.append(unique_out.at(slot));
    }
    return out;
}

QList<qint64> AnkiConnectClient::FindNotesWhere(const QString& query) {
    const QJsonObject params{{QStringLiteral("query"), query}};
    return Ids(Invoke(QStringLiteral("findNotes"), &params));
}

QList<AnkiConnectClient::NoteFields> AnkiConnectClient::NotesInfo(const QList<qint64>& note_ids) {
    if (note_ids.isEmpty()) {
        return {};
    }
    QJsonArray ids;
    for (const qint64 id : note_ids) {
        ids.append(id);
    }
    const QJsonObject params{{QStringLiteral("notes"), ids}};
    const QJsonValue result = Invoke(QStringLiteral("notesInfo"), &params);
    if (!result.isArray()) {
        throw AnkiError(QStringLiteral("Couldn't understand AnkiConnect's answer. Update the AnkiConnect add-on"));
    }
    QList<NoteFields> out;
    for (const QJsonValue& item : result.toArray()) {
        const QJsonObject note = item.toObject();
        // A note deleted since it was found comes back as an empty object.
        if (!note.contains(QStringLiteral("noteId"))) {
            continue;
        }
        NoteFields fields{note.value(QStringLiteral("noteId")).toInteger(), {}};
        const QJsonObject values = note.value(QStringLiteral("fields")).toObject();
        for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
            fields.fields.insert(it.key(),
                                 it.value().toObject().value(QStringLiteral("value")).toString());
        }
        out.append(std::move(fields));
    }
    return out;
}

void AnkiConnectClient::ShowNotes(const QList<qint64>& note_ids) {
    if (note_ids.isEmpty()) {
        return;
    }
    const QJsonObject params{{QStringLiteral("query"), AnkiSearch::Notes(note_ids)}};
    // AnkiConnect Extended will not open the browser while any request of its own is running,
    // and the app's own reads of the deck are such requests: it answers "A collection operation
    // is active." Those end within a second, so the browser is asked again for a while.
    QElapsedTimer waited;
    waited.start();
    for (;;) {
        try {
            Invoke(QStringLiteral("guiBrowse"), &params);
            return;
        } catch (const AnkiError& error) {
            const QString& text = error.Message();
            const bool busy = text.contains(QStringLiteral("operation is active")) ||
                              text.contains(QStringLiteral("active collection operation"));
            if (!busy || waited.elapsed() > BusyWaitMs) {
                throw;
            }
        }
        QThread::msleep(BusyRetryMs);
    }
}

void AnkiConnectClient::DeleteNotes(const QList<qint64>& note_ids) {
    if (note_ids.isEmpty()) {
        return;
    }
    QJsonArray notes;
    for (const qint64 id : note_ids) {
        notes.append(id);
    }
    const QJsonObject params{{QStringLiteral("notes"), notes}};
    Invoke(QStringLiteral("deleteNotes"), &params);
}

int AnkiConnectClient::Version() {
    const QJsonValue result = Invoke(QStringLiteral("version"));
    if (!result.isDouble()) {
        throw AnkiError(QStringLiteral("Couldn't understand AnkiConnect's answer. Update the AnkiConnect add-on"));
    }
    return result.toInt();
}

QByteArray AnkiConnectClient::RequestBody(const QString& action, const QJsonObject* params) const {
    QJsonObject request{{QStringLiteral("action"), action}, {QStringLiteral("version"), 6}};
    if (params) {
        request.insert(QStringLiteral("params"), *params);
    }
    if (!key.isEmpty()) {
        request.insert(QStringLiteral("key"), key);
    }
    return QJsonDocument(request).toJson(QJsonDocument::Compact);
}

QJsonValue AnkiConnectClient::Invoke(const QString& action, const QJsonObject* params) {
    const QByteArray text = Post(RequestBody(action, params), action);
    QJsonParseError parse{};
    const QJsonDocument reply = QJsonDocument::fromJson(text, &parse);
    if (!reply.isObject()) {
        throw AnkiError(QStringLiteral("Couldn't understand the answer. Check that the address is AnkiConnect's"), QStringLiteral("%1: not JSON (%2 at %3 of %4 bytes): %5")
                                 .arg(action, parse.errorString())
                                 .arg(parse.offset)
                                 .arg(text.size())
                                 .arg(Start(text)));
    }
    const QJsonObject object = reply.object();
    const QJsonValue error = object.value(QStringLiteral("error"));
    if (!error.isNull() && !error.isUndefined()) {
        throw AnkiError(error.isString() ? error.toString()
                                         : QStringLiteral("AnkiConnect reported an error"));
    }
    return object.value(QStringLiteral("result"));
}

/// One HTTP/1.1 POST over a socket of the app's own; the reply's body.
QByteArray AnkiConnectClient::Post(const QByteArray& body, const QString& action) {
    // "192.168.1.5:8765" is what people type; that is http.
    const QString address = url.trimmed();
    if (address.isEmpty()) {
        throw AnkiError(QStringLiteral(
            "Enter AnkiConnect's address, for example http://127.0.0.1:8765"));
    }
    const QUrl target(address.contains(QStringLiteral("://")) ? address
                                                             : QStringLiteral("http://") + address);
    const QString scheme = target.scheme().toLower();
    const bool secure = scheme == QStringLiteral("https");
    if (!secure && scheme != QStringLiteral("http")) {
        throw AnkiError(
            QStringLiteral("The AnkiConnect address must start with http:// or https://"));
    }
    const QString host = target.host();
    if (host.isEmpty()) {
        throw AnkiError(QStringLiteral("The AnkiConnect address has no host name. Enter one such as http://127.0.0.1:8765"));
    }
    const int port = target.port(secure ? 443 : 80);
    const QString tag = action.isEmpty() ? QStringLiteral("post") : action;
    const auto unreachable = [this](const QString& why, const QString& detail = {}, bool timed_out = false) {
        return AnkiError(
            QStringLiteral("Couldn't reach Anki at %1 (%2). Check that Anki is open with the AnkiConnect add-on").arg(url, why),
            detail, timed_out);
    };

    QElapsedTimer connect_timer;
    connect_timer.start();
    std::unique_ptr<QTcpSocket> socket;
    if (secure) {
        auto encrypted = std::make_unique<QSslSocket>();
        encrypted->connectToHostEncrypted(host, static_cast<quint16>(port));
        if (!encrypted->waitForEncrypted(connect_timeout_ms)) {
            throw unreachable(encrypted->errorString(),
                              QStringLiteral("%1: connect failed after %2 ms").arg(tag).arg(connect_timer.elapsed()));
        }
        socket = std::move(encrypted);
    } else {
        socket = std::make_unique<QTcpSocket>();
        socket->connectToHost(host, static_cast<quint16>(port));
        if (!socket->waitForConnected(connect_timeout_ms)) {
            throw unreachable(socket->errorString(),
                              QStringLiteral("%1: connect failed after %2 ms").arg(tag).arg(connect_timer.elapsed()));
        }
    }
    const qint64 connect_ms = connect_timer.elapsed();

    QString path = target.path(QUrl::FullyEncoded);
    if (path.isEmpty()) {
        path = QStringLiteral("/");
    }
    if (target.hasQuery()) {
        path += u'?' + target.query(QUrl::FullyEncoded);
    }
    const QString host_header = host.contains(u':') ? u'[' + host + u']' : host;
    QByteArray request = "POST " + path.toLatin1() + " HTTP/1.1\r\nHost: " +
                         host_header.toLatin1() + ":" + QByteArray::number(port) +
                         "\r\nContent-Type: application/json\r\nContent-Length: " +
                         QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n";
    request += body;
    socket->write(request);
    while (socket->bytesToWrite() > 0) {
        if (!socket->waitForBytesWritten(read_timeout_ms)) {
            throw unreachable(socket->errorString(),
                              QStringLiteral("%1: write failed after %2 ms connect").arg(tag).arg(connect_ms));
        }
    }

    QElapsedTimer timer;
    timer.start();
    // For the log: how much came back, in how long, and how the connection stood.
    const auto said = [&](qsizetype bytes, const QString& what) {
        return QStringLiteral("%1 (%2): %3; %4 bytes after %5 ms (connect %6 ms), connection %7")
            .arg(tag)
            .arg(body.size())
            .arg(what)
            .arg(bytes)
            .arg(timer.elapsed())
            .arg(connect_ms)
            .arg(socket->state() == QAbstractSocket::ConnectedState ? QStringLiteral("open")
                                                                     : QStringLiteral("closed"));
    };
    // Headers.
    QByteArray head;
    while (true) {
        const qsizetype end = head.indexOf("\r\n\r\n");
        if (end >= 0) {
            break;
        }
        if (head.size() > MaxHeaderBytes) {
            throw AnkiError(QStringLiteral("Couldn't understand the answer. Check that the address is AnkiConnect's"), said(head.size(), QStringLiteral("no end to the headers")));
        }
        if (!WaitForBytes(*socket, 1, timer, read_timeout_ms)) {
            if (head.isEmpty()) {
                const bool closed = socket->state() == QAbstractSocket::UnconnectedState;
                throw unreachable(
                    closed ? QStringLiteral("the connection was closed") : QStringLiteral("no answer in time"),
                    said(0, closed ? QStringLiteral("closed before headers") : QStringLiteral("no answer in time")),
                    !closed);
            }
            throw AnkiError(QStringLiteral("Couldn't understand the answer. Check that the address is AnkiConnect's"), said(head.size(), QStringLiteral("the headers stopped: ") + Start(head)));
        }
        // One byte at a time near the end keeps the body in the socket.
        head += socket->read(1);
    }
    const QList<QByteArray> lines = head.split('\n');
    const QList<QByteArray> status_line = lines.value(0).trimmed().split(' ');
    bool status_ok = false;
    const int status = status_line.value(1).toInt(&status_ok);
    if (!status_ok) {
        throw AnkiError(QStringLiteral("Couldn't understand the answer. Check that the address is AnkiConnect's"), said(head.size(), QStringLiteral("no HTTP status: ") + Start(head)));
    }
    qsizetype length = -1;
    bool chunked = false;
    for (qsizetype i = 1; i < lines.size(); ++i) {
        const QByteArray line = lines.at(i).trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon <= 0) {
            continue;
        }
        const QByteArray name = line.left(colon).trimmed().toLower();
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (name == "content-length") {
            bool ok = false;
            const qsizetype parsed = value.toLongLong(&ok);
            length = ok ? parsed : -1;
        } else if (name == "transfer-encoding") {
            chunked = value.toLower().contains("chunked");
        }
    }
    if (status != 200) {
        throw AnkiError(QStringLiteral("AnkiConnect refused the request (HTTP %1). Check its API key").arg(status));
    }

    const auto read_exactly = [&](qsizetype count) {
        if (!WaitForBytes(*socket, count, timer, read_timeout_ms)) {
            // What there is: a short reply fails as JSON further on.
            return socket->readAll();
        }
        return socket->read(count);
    };
    const auto read_line = [&]() {
        QByteArray line;
        while (!line.endsWith('\n')) {
            if (!WaitForBytes(*socket, 1, timer, read_timeout_ms)) {
                break;
            }
            line += socket->read(1);
            if (line.size() > MaxHeaderBytes) {
                throw AnkiError(QStringLiteral("Couldn't understand the answer. Check that the address is AnkiConnect's"));
            }
        }
        return line.trimmed();
    };

    QByteArray reply;
    if (chunked) {
        while (true) {
            const QByteArray size_line = read_line();
            bool ok = false;
            const qsizetype size = size_line.split(';').value(0).trimmed().toLongLong(&ok, 16);
            if (!ok || size <= 0) {
                break;
            }
            if (reply.size() + size > MaxReplyBytes) {
                throw AnkiReplyTooLarge(said(reply.size(), QStringLiteral("chunked, over %1 bytes").arg(MaxReplyBytes)));
            }
            reply += read_exactly(size);
            read_line(); // the line break after the chunk
        }
    } else if (length >= 0) {
        if (length > MaxReplyBytes) {
            throw AnkiReplyTooLarge(said(0, QStringLiteral("Content-Length %1").arg(length)));
        }
        reply = read_exactly(length);
        if (reply.size() < length) {
            // Cut off: a timeout or a closed connection, not an answer to parse.
            throw AnkiError(QStringLiteral("Couldn't understand the answer. Check that the address is AnkiConnect's"), said(reply.size(), QStringLiteral("cut off, Content-Length %1").arg(length)));
        }
    } else {
        while (socket->state() == QAbstractSocket::ConnectedState &&
               timer.elapsed() < read_timeout_ms && reply.size() <= MaxReplyBytes) {
            if (!socket->waitForReadyRead(200)) {
                continue;
            }
            reply += socket->readAll();
        }
        reply += socket->readAll();
    }
    socket->disconnectFromHost();
    return reply;
}

} // namespace ReaderApp
