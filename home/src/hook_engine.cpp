// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hook_engine.h"

#include <algorithm>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace Home::Hooks {

QString KeyOf(Engine engine) {
    return engine == Engine::Agent ? QStringLiteral("agent") : engine == Engine::Luna ? QStringLiteral("luna") : QStringLiteral("textractor");
}

std::optional<Engine> EngineOf(const QString& key) {
    for (const Engine engine : {Engine::Agent, Engine::Luna, Engine::Textractor}) {
        if (KeyOf(engine) == key.toLower()) {
            return engine;
        }
    }
    return std::nullopt;
}

QString LabelOf(Engine engine) {
    return engine == Engine::Agent ? QStringLiteral("AGENT") : engine == Engine::Luna ? QStringLiteral("LUNAHOOK") : QStringLiteral("TEXTRACTOR");
}

QString ThreadKey(const QString& name, const QString& code, quint64 ctx, quint64 ctx2) {
    return QStringLiteral("%1|%2|%3|%4").arg(name, code).arg(ctx & 0xFFFF, 0, 16).arg(ctx2 & 0xFFFF, 0, 16).toUpper();
}

QList<QRectF> FitView(const QList<QRectF>& boxes, QSize view, QSize client) {
    if (view.isEmpty() || client.isEmpty()) {
        return boxes;
    }
    const double scale = std::min(static_cast<double>(client.width()) / view.width(), static_cast<double>(client.height()) / view.height());
    const double w = view.width() * scale / client.width(), h = view.height() * scale / client.height();
    const double left = (1.0 - w) / 2.0, top = (1.0 - h) / 2.0;
    QList<QRectF> out;
    out.reserve(boxes.size());
    for (const QRectF& box : boxes) {
        out.append(QRectF(left + box.x() * w, top + box.y() * h, box.width() * w, box.height() * h));
    }
    return out;
}

QString CleanText(const QString& text) {
    QString out = text;
    out.remove(QChar(0xFEFF));
    out.remove(QLatin1Char('\r'));
    return out.trimmed();
}

namespace {
Event Of(Event::Kind kind, const QString& text) {
    Event event;
    event.kind = kind;
    event.text = text;
    return event;
}

Event TextOn(const QString& name, const QString& code, quint32 pid, quint64 addr, quint64 ctx, quint64 ctx2, const QString& text) {
    Event event;
    event.kind = Event::Text;
    event.thread.name = name;
    event.thread.code = code;
    event.thread.pid = pid;
    event.thread.addr = addr;
    event.thread.ctx = ctx;
    event.thread.ctx2 = ctx2;
    event.thread.key = ThreadKey(name, code, ctx, ctx2);
    event.text = text;
    return event;
}
} // namespace

std::optional<QByteArray> InjectLines::Take(const QByteArray& raw) {
    QByteArray line = raw;
    // ESC [ ... and a letter: what a terminal is told, never part of a message (JSON writes an
    // escape character inside a string as \u001b).
    for (qsizetype at = line.indexOf("\x1b["); at >= 0; at = line.indexOf("\x1b[", at)) {
        qsizetype end = at + 2;
        while (end < line.size() && (line[end] < 0x40 || line[end] > 0x7e)) {
            ++end;
        }
        line.remove(at, end < line.size() ? end - at + 1 : line.size() - at);
    }
    line = line.trimmed();
    if (!line.startsWith('{') || !line.contains("\"furoshiki_part\"")) {
        return line;
    }
    const QJsonObject part = QJsonDocument::fromJson(line).object().value(QStringLiteral("payload")).toObject();
    if (part.value(QStringLiteral("cmd")).toString() != QStringLiteral("furoshiki_part")) {
        return line; // a game's own words
    }
    const qint64 of_message = static_cast<qint64>(part.value(QStringLiteral("id")).toDouble());
    const int n = part.value(QStringLiteral("n")).toInt(), of = part.value(QStringLiteral("of")).toInt();
    if (n == 1) {
        parts.clear();
        id = of_message;
        next = 1;
    }
    if (of_message != id || n != next || of < n) {
        // A part out of its place: the message is lost, and the next one starts clean.
        Clear();
        return std::nullopt;
    }
    parts += part.value(QStringLiteral("data")).toString().toLatin1();
    next = n + 1;
    if (n < of) {
        return std::nullopt;
    }
    const QByteArray whole = parts;
    Clear();
    return whole;
}

std::optional<Event> ReadInjectLine(const QByteArray& raw) {
    const QByteArray line = raw.trimmed();
    if (line.isEmpty()) {
        return std::nullopt;
    }
    QJsonParseError parse{};
    const QJsonDocument document = line.startsWith('{') ? QJsonDocument::fromJson(line, &parse) : QJsonDocument();
    if (!document.isObject()) {
        // What the script wrote with console.log; frida-inject colours warnings and errors.
        static const QRegularExpression colour(QStringLiteral("\x1b\\[[0-9;]*m"));
        const QString said = QString::fromUtf8(line).remove(colour).trimmed();
        return said.isEmpty() ? std::nullopt : std::optional<Event>(Of(Event::Said, said));
    }
    const QJsonObject message = document.object();
    const QString type = message.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("error")) {
        QString what = message.value(QStringLiteral("description")).toString();
        if (const int at = message.value(QStringLiteral("lineNumber")).toInt(); at > 0) {
            what += QStringLiteral(" (%1:%2)").arg(message.value(QStringLiteral("fileName")).toString()).arg(at);
        }
        return Of(Event::Fault, what);
    }
    if (type == QStringLiteral("log")) {
        return Of(Event::Said, message.value(QStringLiteral("payload")).toString());
    }
    if (type != QStringLiteral("send")) {
        return std::nullopt;
    }
    const QJsonObject payload = message.value(QStringLiteral("payload")).toObject();
    const QString cmd = payload.value(QStringLiteral("cmd")).toString();
    if (cmd == QStringLiteral("copy")) {
        const QJsonValue text = payload.value(QStringLiteral("text"));
        if (!text.isString()) {
            return std::nullopt; // a handler that had nothing to say
        }
        Event event;
        event.kind = Event::Text;
        event.thread.key = AgentThread;
        event.thread.name = QStringLiteral("Script");
        event.text = text.toString();
        return event;
    }
#ifndef HOME_PUBLIC
    if (cmd == QStringLiteral("furoshiki_line")) {
        // A game module's page, with its speaker and each code point's box (../../pc/AGENTS.md).
        const QString text = payload.value(QStringLiteral("text")).toString();
        if (text.isEmpty()) {
            return std::nullopt;
        }
        Event event = Of(Event::Placed, text);
        event.thread.key = AgentThread;
        event.thread.name = QStringLiteral("Module");
        event.speaker = payload.value(QStringLiteral("speaker")).toString();
        event.grows = payload.value(QStringLiteral("grows")).toBool();
        const QJsonArray view = payload.value(QStringLiteral("view")).toArray();
        event.view = QSize(view.at(0).toInt(), view.at(1).toInt());
        for (const QJsonValue& value : payload.value(QStringLiteral("boxes")).toArray()) {
            const QJsonArray b = value.toArray();
            event.boxes.append(QRectF(b.at(0).toDouble(), b.at(1).toDouble(), b.at(2).toDouble(), b.at(3).toDouble()));
        }
        if (event.boxes.size() != text.toUcs4().size()) {
            event.boxes.clear(); // not one a character: the text without places
        }
        return event;
    }
    if (cmd == QStringLiteral("furoshiki_screen")) {
        if (payload.value(QStringLiteral("on")).toBool(true)) {
            return std::nullopt;
        }
        return Of(Event::Cleared, QString());
    }
    if (cmd == QStringLiteral("furoshiki_ready")) {
        return Of(Event::Attached, QStringLiteral("module %1 hooked %2").arg(payload.value(QStringLiteral("module")).toString(), payload.value(QStringLiteral("program")).toString()));
    }
#endif
    if (cmd == QStringLiteral("furoshiki_storage")) {
        Event event;
        event.kind = Event::Storage;
        event.which = payload.value(QStringLiteral("which")).toString();
        event.op = payload.value(QStringLiteral("op")).toString();
        for (const QJsonValue& value : payload.value(QStringLiteral("args")).toArray()) {
            event.args.append(value.toString());
        }
        return event;
    }
    if (cmd == QStringLiteral("detach")) {
        return Of(Event::Gone, QStringLiteral("the hook script stopped"));
    }
    return std::nullopt;
}

std::optional<Event> ReadLunaLine(const QByteArray& raw) {
    const QJsonDocument document = QJsonDocument::fromJson(raw.trimmed());
    if (!document.isObject()) {
        return std::nullopt;
    }
    const QJsonObject line = document.object();
    if (line.contains(QStringLiteral("said"))) {
        return Of(Event::Said, line.value(QStringLiteral("said")).toString());
    }
    if (line.contains(QStringLiteral("fault"))) {
        return Of(Event::Fault, line.value(QStringLiteral("fault")).toString());
    }
    if (line.contains(QStringLiteral("attached"))) {
        return Of(Event::Attached, QString::number(line.value(QStringLiteral("attached")).toInteger()));
    }
    if (line.contains(QStringLiteral("gone"))) {
        return Of(Event::Gone, QString::number(line.value(QStringLiteral("gone")).toInteger()));
    }
    if (!line.contains(QStringLiteral("text")) && !line.contains(QStringLiteral("thread"))) {
        return std::nullopt;
    }
    const auto hex = [&](const char* name) { return line.value(QLatin1String(name)).toString().toULongLong(nullptr, 16); };
    Event event = TextOn(line.value(QStringLiteral("name")).toString(), line.value(QStringLiteral("code")).toString(),
                         static_cast<quint32>(line.value(QStringLiteral("pid")).toInteger()), hex("addr"), hex("ctx"), hex("ctx2"),
                         line.value(QStringLiteral("text")).toString());
    return event;
}

void TextractorReader::Reset() {
    odd.clear();
    partial.clear();
    waits.reset();
}

QList<Event> TextractorReader::Take(const QByteArray& bytes) {
    QList<Event> out;
    odd += bytes;
    const qsizetype whole = odd.size() - odd.size() % 2;
    partial += QString::fromUtf16(reinterpret_cast<const char16_t*>(odd.constData()), whole / 2);
    odd.remove(0, whole);
    qsizetype end;
    while ((end = partial.indexOf(QLatin1Char('\n'))) >= 0) {
        Line(partial.left(end), out);
        partial.remove(0, end + 1);
    }
    return out;
}

void TextractorReader::Line(const QString& said, QList<Event>& out) {
    QString line = said;
    line.remove(QChar(0xFEFF));
    if (line.endsWith(QLatin1Char('\r'))) {
        line.chop(1);
    }
    // [handle:pid:addr:ctx:ctx2:name:hookcode] text. The name has no colon; the hook code may
    // (a module's name after its address), but no "] ".
    static const QRegularExpression head(QStringLiteral("^\\[([0-9A-Fa-f]+):([0-9A-Fa-f]+):([0-9A-Fa-f]+):([0-9A-Fa-f]+):([0-9A-Fa-f]+):([^:\\]]*):([^\\]]*)\\] (.*)$"),
                                         QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch match = head.match(line);
    if (!match.hasMatch()) {
        if (line.startsWith(QStringLiteral("Usage: "))) {
            return;
        }
        // A sentence's next line.
        if (waits) {
            waits->text += QLatin1Char('\n') + line;
        }
        return;
    }
    if (waits) {
        out.append(*waits);
        waits.reset();
    }
    const quint64 handle = match.captured(1).toULongLong(nullptr, 16);
    const quint32 pid = match.captured(2).toUInt(nullptr, 16);
    const QString name = match.captured(6), text = match.captured(8);
    if (pid == 0 && name == QStringLiteral("Clipboard")) {
        return; // everything copied on this computer: not the game's
    }
    if (pid == 0 || (handle == 0 && name == QStringLiteral("Console"))) {
        // What the engine itself says.
        Event event = Of(Event::Said, text);
        if (text.contains(QStringLiteral("pipe connected"), Qt::CaseInsensitive)) {
            event.kind = Event::Attached;
        } else if (text.contains(QStringLiteral("architecture mismatch"), Qt::CaseInsensitive) || text.contains(QStringLiteral("couldn't inject"), Qt::CaseInsensitive) ||
                   text.contains(QStringLiteral("could not inject"), Qt::CaseInsensitive) || text.contains(QStringLiteral("invalid process"), Qt::CaseInsensitive)) {
            event.kind = Event::Fault;
        } else if (text.contains(QStringLiteral("process disconnected"), Qt::CaseInsensitive)) {
            event.kind = Event::Gone;
        }
        waits = event;
        return;
    }
    waits = TextOn(name, match.captured(7), pid, match.captured(3).toULongLong(nullptr, 16), match.captured(4).toULongLong(nullptr, 16),
                   match.captured(5).toULongLong(nullptr, 16), text);
}

std::optional<Event> TextractorReader::Rest() {
    std::optional<Event> out;
    out.swap(waits);
    return out;
}

QByteArray TextractorCommands(qint64 pid, const QStringList& codes) {
    QString text = QStringLiteral("attach -P%1\n").arg(pid);
    for (const QString& code : codes) {
        // A line the CLI cannot read ends it: only what looks like a hook code is sent.
        if (LooksLikeHookCode(code)) {
            text += QStringLiteral("%1 -P%2\n").arg(code.trimmed()).arg(pid);
        }
    }
    return QByteArray(reinterpret_cast<const char*>(text.utf16()), text.size() * 2);
}

bool LooksLikeHookCode(const QString& said) {
    const QString code = said.trimmed();
    static const QRegularExpression form(QStringLiteral("^/?[HRE][A-Za-z0-9#<+*:@!$._\\-/\\\\]*@[A-Za-z0-9#<+*:@!$._\\-/\\\\]+$"));
    return code.size() <= 400 && form.match(code).hasMatch();
}

const Thread& Threads::Note(const Event& event) {
    for (Thread& thread : threads) {
        if (thread.key == event.thread.key) {
            if (event.kind == Event::Text && !event.text.isEmpty()) {
                thread.latest = CleanText(event.text);
                ++thread.count;
            }
            return thread;
        }
    }
    Thread thread = event.thread;
    if (event.kind == Event::Text && !event.text.isEmpty()) {
        thread.latest = CleanText(event.text);
        thread.count = 1;
    }
    threads.append(thread);
    return threads.last();
}

const Thread* Threads::Find(const QString& key) const {
    for (const Thread& thread : threads) {
        if (thread.key == key) {
            return &thread;
        }
    }
    return nullptr;
}

} // namespace Home::Hooks
