// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "edition.h"

#include <algorithm>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSettings>
#include <QXmlStreamReader>

namespace Home {

namespace {

const QString ReadingKey = QStringLiteral("library/reading_mode");

QStringList CommandOf(const QJsonValue& value) {
    QStringList out;
    for (const QJsonValue& part : value.toArray()) {
        out.append(part.toString());
    }
    return out;
}

Edition::Command NamedCommand(const QJsonObject& object) {
    return {object.value(QStringLiteral("label")).toString(), CommandOf(object.value(QStringLiteral("command"))),
            object.value(QStringLiteral("question")).toString(), object.value(QStringLiteral("button")).toString()};
}

QString PlayedKey(const QString& path, const QString& group = QStringLiteral("played/")) {
    // The settings file splits keys at slashes, so the file is named by a digest.
    const QByteArray name = QDir::cleanPath(QDir::fromNativeSeparators(path)).toUtf8();
    return group + QString::fromLatin1(QCryptographicHash::hash(name, QCryptographicHash::Sha1).toHex());
}

} // namespace

Edition ParseEdition(const QJsonObject& root) {
    Edition out;
    if (root.isEmpty()) {
        return out;
    }
    out.present = true;
    out.name = root.value(QStringLiteral("name")).toString(out.name);
    out.reading = root.value(QStringLiteral("reading")).toBool(true);
    out.music = NamedCommand(root.value(QStringLiteral("music")).toObject());
    for (const QJsonValue& value : root.value(QStringLiteral("tabs")).toArray()) {
        const Edition::Command command = NamedCommand(value.toObject());
        if (!command.label.isEmpty() && !command.command.isEmpty()) {
            out.tabs.append(command);
        }
    }
    if (out.tabs.isEmpty() && !out.music.label.isEmpty() && !out.music.command.isEmpty()) {
        out.tabs.append(out.music);
    }
    for (const QJsonValue& value : root.value(QStringLiteral("power")).toArray()) {
        const Edition::Command command = NamedCommand(value.toObject());
        if (!command.label.isEmpty() && !command.command.isEmpty()) {
            out.power.append(command);
        }
    }
    out.before_game = CommandOf(root.value(QStringLiteral("before_game")));
    out.reading_changed = CommandOf(root.value(QStringLiteral("reading_changed")));
    out.playing = root.value(QStringLiteral("playing")).toString();
    out.gamelists = root.value(QStringLiteral("gamelists")).toBool();
    return out;
}

const Edition& TheEdition() {
    static const Edition edition = [] {
        QString path = qEnvironmentVariable("FUROSHIKI_EDITION");
        if (path.isEmpty()) {
            path = QCoreApplication::applicationDirPath() + QStringLiteral("/edition.json");
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return Edition{};
        }
        QJsonParseError problem;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &problem);
        if (problem.error != QJsonParseError::NoError) {
            qWarning("%s: %s", qPrintable(path), qPrintable(problem.errorString()));
        }
        return ParseEdition(document.object());
    }();
    return edition;
}

namespace {
bool& ReadingNow() {
    static bool on = QSettings().value(ReadingKey, TheEdition().reading).toBool();
    return on;
}
} // namespace

bool ReadingMode() {
    return !TheEdition().present || ReadingNow();
}

void SetReadingMode(bool on) {
    ReadingNow() = on;
    QSettings().setValue(ReadingKey, on);
    TellReadingMode();
}

void TellReadingMode() {
    if (const QStringList& command = TheEdition().reading_changed; !command.isEmpty()) {
        QProcess::startDetached(command.first(), command.mid(1) + QStringList{ReadingMode() ? QStringLiteral("on") : QStringLiteral("off")});
    }
}

void TellPlaying(const QString& path) {
    const QString& name = TheEdition().playing;
    if (name.isEmpty()) {
        return;
    }
    QFile file(name);
    if (path.isEmpty()) {
        file.remove();
    } else if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        file.write(path.toUtf8());
    }
}

const QHash<QString, ListedGame>& GameLists::List(const QString& folder) {
    const auto found = lists.constFind(folder);
    if (found != lists.constEnd()) {
        return *found;
    }
    QHash<QString, ListedGame>& list = lists[folder];
    QFile file(folder + QStringLiteral("/gamelist.xml"));
    if (!file.open(QIODevice::ReadOnly)) {
        return list;
    }
    QXmlStreamReader xml(&file);
    QString path, name, image, thumbnail;
    bool in_game = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto element = xml.name();
            if (element == QLatin1String("game")) {
                in_game = true;
                path.clear();
                name.clear();
                image.clear();
                thumbnail.clear();
            } else if (in_game && element == QLatin1String("path")) {
                path = xml.readElementText(QXmlStreamReader::SkipChildElements);
            } else if (in_game && element == QLatin1String("name")) {
                name = xml.readElementText(QXmlStreamReader::SkipChildElements).simplified();
            } else if (in_game && element == QLatin1String("image")) {
                image = xml.readElementText(QXmlStreamReader::SkipChildElements);
            } else if (in_game && element == QLatin1String("thumbnail")) {
                thumbnail = xml.readElementText(QXmlStreamReader::SkipChildElements);
            }
        } else if (xml.isEndElement() && xml.name() == QLatin1String("game")) {
            in_game = false;
            if (path.isEmpty()) {
                continue;
            }
            ListedGame game{name, {}};
            for (const QString& picture : {thumbnail, image}) {
                const QString file_name = picture.isEmpty() ? QString() : QDir::cleanPath(QDir(folder).absoluteFilePath(picture));
                if (!file_name.isEmpty() && QFileInfo::exists(file_name)) {
                    game.cover = file_name;
                    break;
                }
            }
            list.insert(QDir::cleanPath(QDir(folder).absoluteFilePath(path)), game);
        }
    }
    return list;
}

ListedGame GameLists::Of(const QString& path) {
    // The file, then the folders it is in, each looked up in the lists of the folders above.
    QString entry = QDir::cleanPath(path);
    for (int up = 0; up < 4; ++up) {
        QString folder = QFileInfo(entry).path();
        for (int above = 0; above < 3 && folder.size() > 1; ++above) {
            const QHash<QString, ListedGame>& list = List(folder);
            if (const auto found = list.constFind(entry); found != list.constEnd()) {
                return *found;
            }
            folder = QFileInfo(folder).path();
        }
        entry = QFileInfo(entry).path();
        if (entry.size() <= 1) {
            break;
        }
    }
    return {};
}

void NotePlayed(const QString& path) {
    QSettings().setValue(PlayedKey(path), QDateTime::currentMSecsSinceEpoch());
}

qint64 LastPlayed(const QString& path) {
    return path.isEmpty() ? 0 : QSettings().value(PlayedKey(path), 0).toLongLong();
}

void AddPlayTime(const QString& path, qint64 ms) {
    if (!path.isEmpty() && ms > 0) {
        QSettings().setValue(PlayedKey(path, QStringLiteral("play_time/")), PlayTime(path) + ms);
    }
}

qint64 PlayTime(const QString& path) {
    return path.isEmpty() ? 0 : QSettings().value(PlayedKey(path, QStringLiteral("play_time/")), 0).toLongLong();
}

void MovePlayed(const QString& from, const QString& to) {
    if (from.isEmpty() || to.isEmpty() || PlayedKey(from) == PlayedKey(to)) {
        return;
    }
    QSettings settings;
    if (const qint64 last = std::max(LastPlayed(from), LastPlayed(to)); last > 0) {
        settings.setValue(PlayedKey(to), last);
    }
    AddPlayTime(to, PlayTime(from));
    settings.remove(PlayedKey(from));
    settings.remove(PlayedKey(from, QStringLiteral("play_time/")));
}

} // namespace Home
