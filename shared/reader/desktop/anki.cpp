// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <memory>
#include <utility>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QSaveFile>
#include <QThread>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSslSocket>
#include <QTcpSocket>
#include <QUrl>
#include <QRegularExpression>
#include "anki/refusals.h"
#include "reader/desktop/anki.h"
#include "reader/desktop/anki_index.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/word_audio.h"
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

/// Throws what `error` of a reply says went wrong, if anything did.
void ThrowIfRefused(const QJsonValue& error) {
    if (error.isNull() || error.isUndefined()) {
        return;
    }
    const QString said = error.isString() ? error.toString() : QStringLiteral("AnkiConnect reported an error");
    // "valid api key must be provided"
    if (said.contains(QStringLiteral("api key"), Qt::CaseInsensitive)) {
        throw AnkiKeyRefused();
    }
    throw AnkiRefused(said);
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

QString RefusalAdviceText(const QString& said, const QString& deck, const QString& note_type) {
    const Anki::Advice advice = Anki::RefusalAdvice(said.toStdString(), deck.toStdString(), note_type.toStdString());
    const QString name = QString::fromStdString(advice.name);
    switch (advice.kind) {
    case Anki::Refusal::MissingDeck:
        return QStringLiteral("The deck %1 isn't in Anki. Choose another in Anki setup.").arg(name);
    case Anki::Refusal::MissingNoteType:
        return QStringLiteral("The note type %1 isn't in Anki. Choose another in Anki setup.").arg(name);
    case Anki::Refusal::EmptyFirstField:
        return QStringLiteral("Anki needs text in the note type's first field. Set it in Anki setup.");
    case Anki::Refusal::Other:
        break;
    }
    return {};
}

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

QString AnkiSearch::OfType(const QString& model) {
    return QStringLiteral("\"note:") + Escape(model) + u'"';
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
        return {add(first), first == fields ? QString() : known, first};
    } catch (const AnkiError& error) {
        const QString field = AskedFor(error.Message());
        if (field.isEmpty()) {
            throw;
        }
        const QMap<QString, QString> second = With(first, field, url, title);
        if (second == first) {
            throw; // nothing to give, or it has one and is refused all the same
        }
        return {add(second), field, second};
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

void AnkiConnectClient::CreateDeck(const QString& name) {
    const QJsonObject params{{QStringLiteral("deck"), name}};
    Invoke(QStringLiteral("createDeck"), &params);
}

QStringList AnkiConnectClient::ModelNames() {
    return Strings(Invoke(QStringLiteral("modelNames")));
}

QStringList AnkiConnectClient::FieldNames(const QString& model) {
    const QJsonObject params{{QStringLiteral("modelName"), model}};
    return Strings(Invoke(QStringLiteral("modelFieldNames"), &params));
}

QList<Anki::CardType> AnkiConnectClient::CardTypes(const QString& model) {
    QList<Anki::CardType> out;
    const auto add = [&out](const QString& name, const QJsonValue& front, const QJsonValue& back) {
        out.append({name.toStdString(), front.toString().toStdString(), back.toString().toStdString()});
    };
    try {
        // The whole note type, whose card types are a list in Anki's order.
        const QJsonObject params{{QStringLiteral("modelNames"), QJsonArray{model}}};
        const QJsonValue found = Invoke(QStringLiteral("findModelsByName"), &params);
        for (const QJsonValue& type : found.toArray().at(0).toObject().value(QStringLiteral("tmpls")).toArray()) {
            add(type[QStringLiteral("name")].toString(), type[QStringLiteral("qfmt")], type[QStringLiteral("afmt")]);
        }
    } catch (const AnkiRefused&) {
        // An older AnkiConnect, which knows only the action below.
    }
    if (!out.isEmpty()) {
        return out;
    }
    const QJsonObject params{{QStringLiteral("modelName"), model}};
    const QJsonObject types = Invoke(QStringLiteral("modelTemplates"), &params).toObject();
    // Qt keeps no order of an answer's names: Card 2 goes before Card 10.
    QStringList names = types.keys();
    const auto place = [](const QString& name) {
        static const QRegularExpression Last(QStringLiteral("^(.*?)(\\d*)$"));
        const QRegularExpressionMatch parts = Last.match(name);
        return std::pair(parts.captured(1), parts.captured(2).toInt());
    };
    std::ranges::stable_sort(names, {}, place);
    for (const QString& name : names) {
        const QJsonObject sides = types.value(name).toObject();
        add(name, sides.value(QStringLiteral("Front")), sides.value(QStringLiteral("Back")));
    }
    return out;
}

QString AnkiConnectClient::Styling(const QString& model) {
    const QJsonObject params{{QStringLiteral("modelName"), model}};
    return Invoke(QStringLiteral("modelStyling"), &params).toObject().value(QStringLiteral("css")).toString();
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
        throw AnkiRefused(QStringLiteral("Anki didn't add the card. Check the deck and note type in Anki setup"));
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
        QJsonObject one{
            {QStringLiteral("action"), QStringLiteral("findNotes")},
            {QStringLiteral("version"), 6},
            {QStringLiteral("params"),
             QJsonObject{{QStringLiteral("query"), AnkiSearch::FieldIs(deck, field, value)}}}};
        if (!key.isEmpty()) {
            // AnkiConnect checks the key of every action inside a multi as well.
            one.insert(QStringLiteral("key"), key);
        }
        actions.append(one);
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
            ThrowIfRefused(reply.value(QStringLiteral("error")));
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
    ThrowIfRefused(object.value(QStringLiteral("error")));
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

// ---- A card as it is sent, and the cards that wait ----

QJsonObject CardJob::ToJson() const {
    const auto object = [](const QMap<QString, QString>& map) {
        QJsonObject out;
        for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
            out.insert(it.key(), it.value());
        }
        return out;
    };
    QJsonArray notes_before;
    for (const qint64 id : before) {
        notes_before.append(id);
    }
    return QJsonObject{
        {QStringLiteral("version"), 2},
        {QStringLiteral("deck"), deck},
        {QStringLiteral("model"), model},
        {QStringLiteral("tags"), QJsonArray::fromStringList(tags)},
        {QStringLiteral("duplicates"), static_cast<int>(duplicates)},
        {QStringLiteral("update"), update_existing},
        {QStringLiteral("scope"), scope},
        {QStringLiteral("key_field"), key_field},
        {QStringLiteral("templates"), object(templates)},
        {QStringLiteral("fields"), object(fields)},
        {QStringLiteral("picture"), picture},
        {QStringLiteral("picture_size"), picture_size},
        {QStringLiteral("clip"), clip},
        {QStringLiteral("clip_size"), clip_size},
        {QStringLiteral("word_audio"), word_audio},
        {QStringLiteral("word_expression"), word_expression},
        {QStringLiteral("word_reading"), word_reading},
        {QStringLiteral("url"), game_url},
        {QStringLiteral("title"), game_title},
        {QStringLiteral("sent"), sent},
        {QStringLiteral("before"), notes_before},
        {QStringLiteral("refused"), refused},
        {QStringLiteral("missing"), QJsonArray::fromStringList(missing)},
        {QStringLiteral("without_missing"), without_missing},
    };
}

CardJob CardJob::FromJson(const QJsonObject& json) {
    const auto map = [&](const char* key) {
        QMap<QString, QString> out;
        const QJsonObject object = json.value(QLatin1String(key)).toObject();
        for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
            out.insert(it.key(), it.value().toString());
        }
        return out;
    };
    const auto strings = [&](const char* key) {
        QStringList out;
        for (const QJsonValue& item : json.value(QLatin1String(key)).toArray()) {
            out.append(item.toString());
        }
        return out;
    };
    const auto text = [&](const char* key) { return json.value(QLatin1String(key)).toString(); };
    CardJob job;
    job.deck = text("deck");
    job.model = text("model");
    job.tags = strings("tags");
    const int duplicates = json.value(QStringLiteral("duplicates")).toInt(static_cast<int>(Duplicates::RefuseInDeck));
    job.duplicates = duplicates >= 0 && duplicates <= static_cast<int>(Duplicates::RefuseAnywhere)
                         ? static_cast<Duplicates>(duplicates)
                         : Duplicates::RefuseInDeck;
    job.fields = map("fields");
    job.picture = text("picture");
    job.clip = text("clip");
    if (json.value(QStringLiteral("version")).toInt() < 2) {
        // The first form says nothing about updating a note: the card is added, and looked for
        // where its own duplicates setting says.
        job.scope = job.duplicates == Duplicates::RefuseInDeck ? job.deck : QString();
        return job;
    }
    job.update_existing = json.value(QStringLiteral("update")).toBool();
    job.scope = text("scope");
    job.key_field = text("key_field");
    job.templates = map("templates");
    job.picture_size = json.value(QStringLiteral("picture_size")).toInteger();
    job.clip_size = json.value(QStringLiteral("clip_size")).toInteger();
    job.word_audio = text("word_audio");
    job.word_expression = text("word_expression");
    job.word_reading = text("word_reading");
    job.game_url = text("url");
    job.game_title = text("title");
    job.sent = json.value(QStringLiteral("sent")).toBool();
    for (const QJsonValue& id : json.value(QStringLiteral("before")).toArray()) {
        job.before.append(id.toInteger());
    }
    job.refused = text("refused");
    job.missing = strings("missing");
    job.without_missing = json.value(QStringLiteral("without_missing")).toBool();
    return job;
}

QString CardJob::Title() const {
    static const QRegularExpression markup{QStringLiteral("<[^>]*>")};
    const auto plain = [&](const QString& value) {
        QString out = value;
        out.remove(markup);
        return out.simplified();
    };
    QString title = plain(fields.value(key_field));
    for (auto it = fields.constBegin(); title.isEmpty() && it != fields.constEnd(); ++it) {
        title = plain(it.value());
    }
    return title.size() > 40 ? title.left(40) + QStringLiteral("...") : title;
}

namespace CardDelivery {

namespace {
/// A field's value as two are compared in TakeBack: markup counts, since a picture or a style put in
/// by hand is a change too. Anki stores text in its composed form.
QString Same(const QString& value) {
    return value.normalized(QString::NormalizationForm_C).trimmed();
}

/// Whether the note holds what it was sent with and nothing else. A field the note type does not
/// have was left out by Anki.
bool AsSent(const QMap<QString, QString>& held, const QMap<QString, QString>& sent) {
    bool any = false;
    for (auto it = held.constBegin(); it != held.constEnd(); ++it) {
        const QString now = Same(*it);
        if (now != Same(sent.value(it.key()))) {
            return false;
        }
        any = any || !now.isEmpty();
    }
    return any;
}
} // namespace

Taken TakeBack(AnkiConnectClient& client, const Delivered& delivered) {
    if (delivered.kind != Delivered::Kind::Added || delivered.guessed || delivered.note == 0) {
        return Taken::Changed;
    }
    for (const AnkiConnectClient::NoteFields& note : client.NotesInfo({delivered.note})) {
        if (note.id != delivered.note) {
            continue; // an empty entry: the note is gone
        }
        if (!AsSent(note.fields, delivered.fields)) {
            return Taken::Changed;
        }
        client.DeleteNotes({delivered.note});
    }
    return Taken::Removed;
}

Delivered Deliver(AnkiConnectClient& client, CardJob& job, const Media& media, const Options& options,
                  const std::function<void(const CardJob&)>& record) {
    const bool look = ShouldFindExisting(job.duplicates, job.update_existing);
    if (job.key_field.isEmpty() && (look || record)) {
        job.key_field = client.FieldNames(job.model).value(0);
    }
    const QString field = job.key_field;
    const QString value = job.fields.value(field);
    const bool has_key = !field.isEmpty() && !value.trimmed().isEmpty();
    Delivered delivered;
    if (has_key) {
        delivered.key_field = field;
        delivered.key_value = value;
    }

    // Not every Anki refuses a duplicate when asked to, so look before sending anything, and
    // always look when an existing card is to be updated, even with duplicates allowed.
    qint64 target = 0;
    if (look && has_key) {
        delivered.existing = client.FindNotes(job.scope, field, value);
        if (!delivered.existing.isEmpty()) {
            // Only a note of the card's own note type is written to: another type's fields of
            // the same names hold something else. Without one, the word counts as there when
            // duplicates are refused, and gets a note of its own when they are allowed.
            const QList<qint64> of_type =
                job.update_existing && !job.templates.isEmpty()
                    ? client.FindNotesWhere(AnkiSearch::FieldIs(job.scope, field, value) + u' ' +
                                            AnkiSearch::OfType(job.model))
                    : QList<qint64>();
            if (!of_type.isEmpty()) {
                target = *std::max_element(of_type.cbegin(), of_type.cend());
            } else if (job.duplicates != Duplicates::Allow || (job.update_existing && job.templates.isEmpty())) {
                delivered.kind = Delivered::Kind::Exists;
                return delivered;
            }
        }
    }

    // The files, under the names Anki gives them.
    QMap<QString, QString> fields = job.fields;
    const auto rename = [&](const QString& from, const QString& to) {
        if (from == to) {
            return;
        }
        for (auto it = fields.begin(); it != fields.end(); ++it) {
            it.value().replace(from, to);
        }
    };
    if (!job.picture.isEmpty()) {
        rename(CardBuilder::PictureTag(job.picture),
               media.picture.isEmpty() ? QString()
                                       : CardBuilder::PictureTag(client.StoreMedia(media.picture, job.picture)));
    }
    if (!job.clip.isEmpty()) {
        rename(CardBuilder::SoundTag(job.clip),
               media.clip.isEmpty() ? QString() : CardBuilder::SoundTag(client.StoreMedia(media.clip, job.clip)));
    }
    // The word as somebody says it, when a field asks for it: fetched now. A note that is
    // updated keeps the recording it has when none can be had; otherwise it is left out.
    bool has_word_audio = false;
    QMap<QString, QString> held;
    if (target != 0) {
        for (const AnkiConnectClient::NoteFields& note : client.NotesInfo({target})) {
            held = note.fields;
        }
    }
    if (!job.word_audio.isEmpty()) {
        const QByteArray spoken = WordAudio::Recording(job.word_expression, job.word_reading, options.word_sources,
                                                       options.word_cache, options.fetcher);
        QString name;
        if (!spoken.isEmpty()) {
            name = client.StoreMedia(spoken, job.word_audio);
        } else if (target != 0) {
            name = CardBuilder::KeptWordAudio(job.templates, held);
        }
        has_word_audio = !name.isEmpty();
        rename(CardBuilder::SoundTag(job.word_audio), has_word_audio ? CardBuilder::SoundTag(name) : QString());
    }

    if (target != 0) {
        client.UpdateNote(target, CardBuilder::Updatable(job.templates, fields, field, has_word_audio, held),
                          job.tags);
        delivered.kind = Delivered::Kind::Updated;
        delivered.note = target;
        return delivered;
    }

    if (record) {
        // A card whose add got no answer may be in Anki all the same: a note of its type with
        // its word that was not there before the add went out is taken to be it.
        QList<qint64> now;
        if (has_key) {
            now = client.FindNotesWhere(AnkiSearch::FieldIs({}, field, value) + u' ' + AnkiSearch::OfType(job.model));
        }
        if (job.sent) {
            qint64 arrived = 0;
            for (const qint64 id : std::as_const(now)) {
                if (!job.before.contains(id)) {
                    arrived = std::max(arrived, id);
                }
            }
            if (arrived != 0) {
                delivered.kind = Delivered::Kind::Added;
                delivered.note = arrived;
                delivered.guessed = true;
                return delivered;
            }
        }
        job.before = now;
        job.sent = true;
        record(job);
    }
    try {
        const SourceAddress::Added added = SourceAddress::AddNote(
            [&](const QMap<QString, QString>& with) {
                return client.AddNote(job.deck, job.model, with, job.tags, job.duplicates);
            },
            fields, job.game_url, job.game_title, options.address_field);
        delivered.kind = Delivered::Kind::Added;
        delivered.note = added.id;
        delivered.fields = added.fields;
        if (added.field != options.address_field) {
            delivered.address_field = added.field;
        }
        return delivered;
    } catch (const AnkiRefused&) {
        job.sent = false; // Anki answered: the note is not in
        throw;
    }
}

} // namespace CardDelivery

namespace {
/// Guards the queue's files; held for file work only, never while Anki is asked.
QMutex queue_files;
/// One sender at a time: a card is never sent by two threads.
QMutex queue_sending;

QByteArray FileBytes(const QString& path, qint64 expected, bool& ok) {
    QFile file(path);
    ok = file.open(QIODevice::ReadOnly);
    if (!ok) {
        return {};
    }
    const QByteArray bytes = file.readAll();
    ok = !bytes.isEmpty() && (expected <= 0 || bytes.size() == expected);
    return ok ? bytes : QByteArray();
}

bool WriteWhole(const QString& path, const QByteArray& bytes) {
    QSaveFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit() &&
           QFileInfo(path).size() == bytes.size();
}
} // namespace

CardQueue::CardQueue(QString folder_) : folder{std::move(folder_)} {}

QString CardQueue::PathOf(const QString& id) const {
    return folder + u'/' + id + QStringLiteral(".json");
}

std::optional<CardJob> CardQueue::Read(const QString& id) const {
    QFile in(PathOf(id));
    if (!in.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    const QJsonDocument document = QJsonDocument::fromJson(in.readAll());
    if (!document.isObject()) {
        return std::nullopt;
    }
    return CardJob::FromJson(document.object());
}

bool CardQueue::Write(const QString& id, const CardJob& job) const {
    return WriteWhole(PathOf(id), QJsonDocument(job.ToJson()).toJson(QJsonDocument::Compact));
}

void CardQueue::Remove(const QString& id, const CardJob& job) const {
    QFile::remove(PathOf(id));
    for (const QString& name : {job.picture, job.clip}) {
        if (!name.isEmpty()) {
            QFile::remove(folder + u'/' + name);
        }
    }
}

QString CardQueue::Keep(CardJob job, const CardDelivery::Media& media) {
    QMutexLocker lock(&queue_files);
    if (!QDir().mkpath(folder)) {
        return {};
    }
    qint64 stamp = QDateTime::currentMSecsSinceEpoch();
    while (QFile::exists(PathOf(QString::number(stamp)))) {
        ++stamp;
    }
    const QString id = QString::number(stamp);
    // The files first: the card is only kept once everything it refers to is on the disk.
    job.picture_size = media.picture.size();
    job.clip_size = media.clip.size();
    // On a failure only the files written here are removed: a file of that name already in the
    // folder belongs to another waiting card.
    QStringList written;
    const auto store = [&](const QString& name, const QByteArray& bytes) {
        if (name.isEmpty()) {
            return true;
        }
        const QString path = folder + u'/' + name;
        if (bytes.isEmpty() || QFile::exists(path)) {
            return !bytes.isEmpty() && QFileInfo(path).size() == bytes.size();
        }
        written.append(path);
        return WriteWhole(path, bytes);
    };
    const bool kept = store(job.picture, media.picture) && store(job.clip, media.clip) && Write(id, job);
    if (!kept) {
        for (const QString& path : written) {
            QFile::remove(path);
        }
        QFile::remove(PathOf(id));
        return {};
    }
    return id;
}

QList<CardQueue::Entry> CardQueue::Jobs() const {
    QMutexLocker lock(&queue_files);
    QList<Entry> out;
    for (const QString& name : QDir(folder).entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        const QString id = name.chopped(5);
        if (const std::optional<CardJob> job = Read(id)) {
            out.append(Entry{id, *job});
        }
    }
    return out;
}

int CardQueue::Count() const {
    QMutexLocker lock(&queue_files);
    return static_cast<int>(QDir(folder).entryList({QStringLiteral("*.json")}, QDir::Files).size());
}

CardQueue::Sent CardQueue::Send(const QString& id, AnkiConnectClient& client, const CardDelivery::Options& options,
                                const OnDelivered& delivered, QString* failure) {
    std::optional<CardJob> read;
    CardDelivery::Media media;
    QStringList missing;
    {
        QMutexLocker lock(&queue_files);
        read = Read(id);
        if (!read) {
            return Sent::Gone;
        }
        bool ok = true;
        if (!read->picture.isEmpty()) {
            media.picture = FileBytes(folder + u'/' + read->picture, read->picture_size, ok);
            if (!ok) {
                missing.append(QStringLiteral("picture"));
            }
        }
        if (!read->clip.isEmpty()) {
            media.clip = FileBytes(folder + u'/' + read->clip, read->clip_size, ok);
            if (!ok) {
                missing.append(QStringLiteral("clip"));
            }
        }
        if (read->missing != missing) {
            read->missing = missing;
            Write(id, *read);
        }
    }
    CardJob job = *read;
    if (!missing.isEmpty() && !job.without_missing) {
        if (failure) {
            *failure = QStringLiteral("The card's picture or sound is no longer on this computer");
        }
        return Sent::Kept;
    }
    // Saved only while the card is still in the queue: one discarded meanwhile stays discarded.
    const auto save = [&](const CardJob& changed) {
        QMutexLocker lock(&queue_files);
        if (QFile::exists(PathOf(id))) {
            Write(id, changed);
        }
    };
    try {
        const CardDelivery::Delivered result = CardDelivery::Deliver(client, job, media, options, save);
        {
            QMutexLocker lock(&queue_files);
            Remove(id, job);
        }
        if (delivered) {
            delivered(Entry{id, job}, result);
        }
        return Sent::Gone;
    } catch (const AnkiRefused& error) {
        // Anki has the word by now: the card is let go, as one made while Anki answered is.
        if (error.Message().contains(QStringLiteral("duplicate"), Qt::CaseInsensitive)) {
            QMutexLocker lock(&queue_files);
            Remove(id, job);
            return Sent::Gone;
        }
        job.refused = error.Message();
        job.sent = false;
        save(job);
        if (failure) {
            *failure = error.Message();
        }
        return Sent::Kept;
    } catch (const AnkiError& error) {
        if (failure) {
            *failure = error.Message();
        }
        return Sent::Unreachable;
    }
}

bool CardQueue::Flush(AnkiConnectClient& client, const CardDelivery::Options& options, const OnDelivered& delivered) {
    QMutexLocker sending(&queue_sending);
    for (const Entry& entry : Jobs()) {
        if (!entry.job.refused.isEmpty()) {
            continue; // waits for the user's answer
        }
        if (Send(entry.id, client, options, delivered, nullptr) == Sent::Unreachable) {
            return false;
        }
    }
    return true;
}

QString CardQueue::Retry(const QString& id, AnkiConnectClient& client, const CardDelivery::Options& options,
                         const OnDelivered& delivered) {
    QMutexLocker sending(&queue_sending);
    {
        QMutexLocker lock(&queue_files);
        if (std::optional<CardJob> job = Read(id); job && !job->refused.isEmpty()) {
            job->refused.clear();
            Write(id, *job);
        }
    }
    QString failure;
    Send(id, client, options, delivered, &failure);
    return failure;
}

QString CardQueue::SendWithoutMissing(const QString& id, AnkiConnectClient& client,
                                      const CardDelivery::Options& options, const OnDelivered& delivered) {
    QMutexLocker sending(&queue_sending);
    {
        QMutexLocker lock(&queue_files);
        if (std::optional<CardJob> job = Read(id)) {
            job->without_missing = true;
            job->refused.clear();
            Write(id, *job);
        }
    }
    QString failure;
    Send(id, client, options, delivered, &failure);
    return failure;
}

bool CardQueue::Discard(const QString& id) {
    QMutexLocker lock(&queue_files);
    if (const std::optional<CardJob> job = Read(id)) {
        Remove(id, *job);
        return true;
    }
    return QFile::remove(PathOf(id));
}

} // namespace ReaderApp
