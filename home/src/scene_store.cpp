// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "scene_store.h"

#include <algorithm>
#include <filesystem>
#include <mutex>
#include <vector>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include "library.h"
#include "saves/saves_index.h"
#if defined(_WIN32)
#include <windows.h>
#endif

namespace Home::Scenes {

namespace {

const QString Prefix = QStringLiteral("furoshiki://scene/");

QString FolderOf(const QString& root, const QString& id) {
    return root + u'/' + id;
}

QString NoteOf(const QString& root, const QString& id) {
    return FolderOf(root, id) + QStringLiteral("/scene.json");
}

bool IsId(const QString& id) {
    static const QRegularExpression Id(QStringLiteral("\\A[0-9a-f]{16}\\z"));
    return Id.match(id).hasMatch();
}

std::vector<QString> InSlot(const QString& states, int slot) {
    std::vector<QString> out;
    for (const Saves::State& state : Saves::ListStates(std::filesystem::path(states.toStdU16String()))) {
        if (state.slot == slot) {
            out.push_back(QString::fromStdU16String(state.file.u16string()));
        }
    }
    return out; // newest first
}

const QString Packed = QStringLiteral(".z");

/// Held while files in the scenes' folder are replaced, removed or read for a game. Never while one is
/// compressed, which takes up to a second.
std::mutex files;

bool IsState(const QString& name) {
    std::string game;
    int slot = -1;
    const QString plain = name.endsWith(Packed) ? name.chopped(Packed.size()) : name;
    return Saves::ReadStateName(plain.toStdString(), game, slot) && (slot == Slot || slot == ChoiceSlot || slot == PlaceSlot);
}

/// The states in a scene's folder, the compressed one first. More than one only when the program was
/// closed between writing the compressed state and removing the other.
QStringList StatesOf(const QString& root, const QString& id) {
    QStringList out;
    for (const QString& name : QDir(FolderOf(root, id)).entryList(QDir::Files | QDir::NoSymLinks)) {
        if (IsState(name)) {
            name.endsWith(Packed) ? out.prepend(name) : out.append(name);
        }
    }
    return out;
}

QJsonObject ReadNote(const QString& root, const QString& id) {
    QFile file(NoteOf(root, id));
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

bool WriteNote(const QString& root, const QString& id, const QJsonObject& note) {
    QSaveFile file(NoteOf(root, id));
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(note).toJson()) >= 0 && file.commit();
}

QStringList Ids(const QString& root) {
    QStringList out;
    for (const QString& name : QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        if (IsId(name) && QFileInfo::exists(NoteOf(root, name))) {
            out.append(name);
        }
    }
    return out;
}

qint64 StateBytes(const QString& root, const QString& id) {
    qint64 bytes = 0;
    for (const QString& name : StatesOf(root, id)) {
        bytes += QFileInfo(FolderOf(root, id) + u'/' + name).size();
    }
    return bytes;
}

/// Replaces a scene's state with a compressed one. The state stays as it is when anything goes wrong.
void Pack(const QString& root, const QString& id) {
    const QStringList states = StatesOf(root, id);
    if (states.isEmpty()) {
        return;
    }
    const QString folder = FolderOf(root, id) + u'/';
    if (!states.front().endsWith(Packed)) {
        QByteArray state;
        {
            QFile file(folder + states.front());
            if (!file.open(QIODevice::ReadOnly)) {
                return;
            }
            state = file.readAll();
            if (state.isEmpty() || state.size() != file.size()) {
                return;
            }
        }
        const QByteArray packed = qCompress(state, 1);
        if (packed.isEmpty() || qUncompress(packed) != state) {
            return;
        }
        const std::lock_guard lock(files);
        if (!QFileInfo::exists(folder + states.front())) {
            return; // the card was not made after all
        }
        QSaveFile file(folder + states.front() + Packed);
        if (!file.open(QIODevice::WriteOnly) || file.write(packed) != packed.size() || !file.commit()) {
            return;
        }
        QFile::remove(folder + states.front());
        return;
    }
    const std::lock_guard lock(files);
    for (const QString& name : states.mid(1)) {
        QFile::remove(folder + name);
    }
}

/// One name for each user and data folder: a portable copy is another Furoshiki.
QString Channel() {
    return QStringLiteral("furoshiki-scenes-") +
           QString::fromLatin1(QCryptographicHash::hash((QDir::homePath() + u'\n' + SharedFolder()).toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
}

} // namespace

bool Suits(const QString& console) {
    return Suiting().contains(console);
}

QStringList Suiting() {
    return {QStringLiteral("ps1"), QStringLiteral("ps2"), QStringLiteral("psp")};
}

QString NewId() {
    return QStringLiteral("%1").arg(QRandomGenerator::system()->generate64(), 16, 16, QLatin1Char('0'));
}

QString LinkOf(const QString& id) {
    return Prefix + id;
}

QString IdOf(const QString& link) {
    if (!link.startsWith(Prefix)) {
        return {};
    }
    QString id = link.mid(Prefix.size());
    if (id.endsWith(u'/')) {
        id.chop(1); // as some programs hand an address over
    }
    return IsId(id) ? id : QString();
}

QString Keep(const QString& root, const Scene& scene, const QString& states, int slot) {
    const std::vector<QString> found = InSlot(states, slot);
    if (found.empty() || !IsId(scene.id)) {
        return QStringLiteral("no state was written");
    }
    const QString to = FolderOf(root, scene.id) + u'/' + QFileInfo(found.front()).fileName();
    if (!QDir().mkpath(FolderOf(root, scene.id)) || !QFile::rename(found.front(), to)) {
        Drop(root, scene.id);
        Clear(states, slot);
        return QStringLiteral("the state could not be moved");
    }
    QJsonObject note{{QStringLiteral("format"), 1},          {QStringLiteral("console"), scene.console},
                     {QStringLiteral("app"), scene.app},     {QStringLiteral("game"), scene.game},
                     {QStringLiteral("path"), scene.path},   {QStringLiteral("title"), scene.title},
                     {QStringLiteral("line"), scene.line},   {QStringLiteral("made_ms"), scene.made_ms}};
    if (slot != Slot) {
        note.insert(QStringLiteral("came"), scene.came);
        note.insert(QStringLiteral("origin"), scene.origin);
    }
    if (!WriteNote(root, scene.id, note)) {
        Drop(root, scene.id);
        return QStringLiteral("the disk is full or the folder can't be written to");
    }
    return {};
}

std::optional<Scene> Find(const QString& root, const QString& id) {
    if (!IsId(id)) {
        return std::nullopt;
    }
    const QJsonObject note = ReadNote(root, id);
    const auto text = [&note](const char* key) { return note.value(QLatin1String(key)).toString(); };
    Scene scene{id, text("console"), text("app"), text("game"), text("path"), text("title"), text("line"),
                static_cast<qint64>(note.value(QLatin1String("made_ms")).toDouble()),
                note.value(QLatin1String("came")).toInt(), static_cast<qint64>(note.value(QLatin1String("origin")).toDouble())};
    if (!Suits(scene.console) || StatesOf(root, id).isEmpty()) {
        return std::nullopt;
    }
    return scene;
}

std::optional<Scene> Newest(const QString& root, const QString& game) {
    std::optional<Scene> newest;
    for (const QString& id : Ids(root)) {
        if (const std::optional<Scene> scene = Find(root, id); scene && scene->game == game && (!newest || scene->made_ms > newest->made_ms)) {
            newest = scene;
        }
    }
    return newest;
}

Found Look(const QString& root, const QString& id) {
    if (Find(root, id)) {
        return Found::Here;
    }
    const QJsonObject note = IsId(id) ? ReadNote(root, id) : QJsonObject();
    return note.isEmpty() ? Found::Unknown : note.value(QStringLiteral("removed")).toBool() ? Found::Removed : Found::Deleted;
}

bool Fetch(const QString& root, const QString& id, const QString& states, int slot) {
    Clear(states, slot);
    const std::lock_guard lock(files);
    const QStringList found = IsId(id) ? StatesOf(root, id) : QStringList();
    if (found.isEmpty() || !QDir().mkpath(states)) {
        return false;
    }
    const QString from = FolderOf(root, id) + u'/' + found.front();
    if (!found.front().endsWith(Packed)) {
        return QFile::copy(from, states + u'/' + found.front());
    }
    QFile packed(from);
    const QByteArray state = packed.open(QIODevice::ReadOnly) ? qUncompress(packed.readAll()) : QByteArray();
    QSaveFile file(states + u'/' + found.front().chopped(Packed.size()));
    return !state.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(state) == state.size() && file.commit();
}

void Drop(const QString& root, const QString& id) {
    if (!IsId(id)) {
        return;
    }
    const std::lock_guard lock(files);
    for (const QString& name : StatesOf(root, id)) {
        QFile::remove(FolderOf(root, id) + u'/' + name);
    }
    QFile::remove(NoteOf(root, id));
    QDir().rmdir(FolderOf(root, id)); // stays when something else is in it
}

void Tidy(const QString& root, qint64 limit) {
    static std::mutex one; // two cards made in a row: one after the other
    const std::lock_guard alone(one);
    struct Kept {
        qint64 made, bytes;
        QString id;
    };
    std::vector<Kept> kept;
    qint64 total = 0;
    for (const QString& id : Ids(root)) {
        Pack(root, id);
        if (const qint64 bytes = StateBytes(root, id); bytes > 0) {
            kept.push_back({static_cast<qint64>(ReadNote(root, id).value(QStringLiteral("made_ms")).toDouble()), bytes, id});
            total += bytes;
        }
    }
    std::sort(kept.begin(), kept.end(), [](const Kept& a, const Kept& b) { return a.made < b.made; });
    for (std::size_t i = 0; i + 1 < kept.size() && total > limit; ++i) {
        const std::lock_guard lock(files);
        for (const QString& name : StatesOf(root, kept[i].id)) {
            QFile::remove(FolderOf(root, kept[i].id) + u'/' + name);
        }
        const qint64 left = StateBytes(root, kept[i].id); // in use by another program: it stays
        total -= kept[i].bytes - left;
        QJsonObject note = ReadNote(root, kept[i].id);
        if (left == 0 && !note.isEmpty()) {
            note.insert(QStringLiteral("removed"), true);
            static_cast<void>(WriteNote(root, kept[i].id, note));
        }
    }
}

qint64 Bytes(const QString& root) {
    qint64 total = 0;
    for (const QString& id : Ids(root)) {
        total += StateBytes(root, id);
    }
    return total;
}

void Clear(const QString& states, int slot) {
    for (const QString& file : InSlot(states, slot)) {
        QFile::remove(file);
    }
}

void Register(bool on) {
#if defined(_WIN32)
    QSettings classes(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes"), QSettings::NativeFormat);
    if (!on) {
        classes.remove(QStringLiteral("furoshiki"));
        return;
    }
    classes.setValue(QStringLiteral("furoshiki/."), QStringLiteral("URL:Furoshiki"));
    classes.setValue(QStringLiteral("furoshiki/URL Protocol"), QString());
    classes.setValue(QStringLiteral("furoshiki/shell/open/command/."),
                     QStringLiteral("\"%1\" \"%2\"").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()), QStringLiteral("%1")));
#else
    Q_UNUSED(on);
#endif
}

bool HandOver(const QString& link) {
    QLocalSocket socket;
    socket.connectToServer(Channel());
    if (!socket.waitForConnected(500)) {
        return false;
    }
#if defined(_WIN32)
    AllowSetForegroundWindow(ASFW_ANY); // Windows lets the program that was clicked pass on the right to come to the front
#endif
    socket.write(link.toUtf8() + '\n');
    // Answered, so that a program that hangs does not take the click with it.
    return socket.waitForBytesWritten(1000) && socket.waitForReadyRead(2000);
}

void Listen(QObject* owner, std::function<void(const QString& link)> open) {
    auto* server = new QLocalServer(owner);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!server->listen(Channel())) {
        // Left from a program that crashed (Linux keeps the socket's file), unless one answers there.
        QLocalSocket other;
        other.connectToServer(Channel());
        if (other.waitForConnected(300)) {
            delete server;
            return;
        }
        QLocalServer::removeServer(Channel());
        if (!server->listen(Channel())) {
            delete server;
            return;
        }
    }
    QObject::connect(server, &QLocalServer::newConnection, server, [server, open = std::move(open)] {
        while (QLocalSocket* socket = server->nextPendingConnection()) {
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            const auto read = [socket, open] {
                if (socket->canReadLine()) {
                    const QString link = QString::fromUtf8(socket->readLine(200)).trimmed();
                    socket->write("ok\n");
                    socket->flush();
                    if (!IdOf(link).isEmpty()) {
                        open(link);
                    }
                }
            };
            QObject::connect(socket, &QLocalSocket::readyRead, socket, read);
            read();
        }
    });
}

} // namespace Home::Scenes
