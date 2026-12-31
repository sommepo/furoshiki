// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/desktop/voice_book.h"

#include <algorithm>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include "reader/desktop/reader_database.h"

namespace ReaderApp {

namespace {

QByteArray Bytes(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString ReadKey(const std::string& title, const std::string& speaker) {
    return QString::fromStdString(title) + u'\n' + QString::fromStdString(speaker);
}

} // namespace

QString VoiceCard::ClipAt(int at) const {
    return at < 0 ? own_clip : at < heard.size() ? heard.at(at).clip : QString();
}

QJsonObject VoiceCard::ToJson() const {
    QJsonArray others;
    for (const Heard& one : heard) {
        others.append(QJsonObject{{QStringLiteral("name"), one.name},
                                  {QStringLiteral("title"), one.title},
                                  {QStringLiteral("line"), one.line},
                                  {QStringLiteral("clip"), !one.clip.isEmpty()}});
    }
    return QJsonObject{{QStringLiteral("actor"), actor}, {QStringLiteral("own"), !own_clip.isEmpty()}, {QStringLiteral("heard"), others}};
}

QString VoiceBook::FileNameOf(const QString& name) {
    static const QString refused = QStringLiteral("<>:\"/\\|?*");
    QString out;
    for (const QChar c : name.trimmed().left(80)) {
        out += c.unicode() < 0x20 || refused.contains(c) ? QChar(u'_') : c;
    }
    while (out.endsWith(u'.') || out.endsWith(u' ')) {
        out.chop(1);
    }
    return out;
}

std::shared_ptr<const VoiceBook> VoiceBook::Load(const QString& game, const QString& names_key, const QString& titles,
                                                 const QString& clips, ReaderDatabase& database) {
    auto made = std::make_shared<VoiceBook>();
    if (game.isEmpty() || !made->book.ReadCast(Bytes(titles + QStringLiteral("/cast/vndb.json")).toStdString())) {
        return nullptr;
    }
    made->game = game;
    made->clips = clips;
    // Which title each game is of, by the records of the titles that have a cast.
    QHash<QString, QStringList> games;
    const QStringList files = QDir(titles).entryList({QStringLiteral("*.json")}, QDir::Files);
    for (const QString& file : files) {
        const QString key = file.chopped(5);
        if (!made->book.Knows(key.toStdString())) {
            continue;
        }
        const QJsonObject record = QJsonDocument::fromJson(Bytes(titles + u'/' + file)).object();
        QStringList ids{QStringLiteral("LINES-") + key.toUpper()};
        for (const QJsonValue& id : record.value(QStringLiteral("ids")).toArray()) {
            ids.append(id.toString().trimmed().toUpper());
        }
        if (ids.contains(names_key.trimmed().toUpper())) {
            made->title = key.toStdString();
        }
        games.insert(key, ids);
        made->shown.insert(key, record.value(QStringLiteral("title")).toString());
    }
    if (made->title.empty()) {
        return nullptr;
    }
    const auto read_names = [&](const QString& key) {
        made->book.ReadNames(key.toStdString(), Bytes(titles + QStringLiteral("/names/") + key + QStringLiteral(".json")).toStdString());
    };
    read_names(QString::fromStdString(made->title));
    for (const std::string& other : made->book.SharingVoices(made->title)) {
        const QString key = QString::fromStdString(other);
        bool named = false;
        for (const QString& id : games.value(key)) {
            const QList<SpeakerRead> speakers = database.SpeakersRead(id);
            if (speakers.isEmpty()) {
                continue;
            }
            if (!named) {
                named = true;
                read_names(key);
            }
            if (const QString title = database.GameTitle(id); !title.isEmpty()) {
                made->shown.insert(key, title);
            }
            for (const SpeakerRead& one : speakers) {
                const std::string speaker = one.speaker.toStdString();
                made->met.push_back(Cast::Met{other, speaker, one.lines, one.last});
                made->read.insert(ReadKey(other, speaker), Read{id, one.first});
            }
        }
    }
    return made;
}

bool VoiceBook::KnowsActorOf(const QString& speaker) const {
    const auto found = book.PersonOf(title, speaker.toStdString());
    return found && book.HasVoice(title, found->person->id);
}

QList<VoiceBook::Kept> VoiceBook::KeptOf(const QString& of) const {
    QList<Kept> out;
    const QDir folder(clips + u'/' + FileNameOf(of));
    for (const QString& file : folder.entryList({QStringLiteral("*.ogg")}, QDir::Files, QDir::Name)) {
        const qsizetype space = file.indexOf(u' ');
        bool number = false;
        const qint64 line = file.left(space).toLongLong(&number);
        if (space > 0 && number) {
            out.append(Kept{folder.filePath(file), file.mid(space + 1).chopped(4), line});
        }
    }
    return out;
}

VoiceCard VoiceBook::Told(const Cast::Voice& voice, ReaderDatabase& database) const {
    VoiceCard card;
    card.id = QString::fromStdString(voice.id);
    card.actor = QString::fromStdString(voice.actor);
    for (const Kept& one : KeptOf(game)) {
        const auto who = book.PersonOf(title, one.speaker.toStdString());
        if (who && who->person->id == voice.id) {
            card.own_clip = one.file;
        }
    }
    for (const Cast::Heard& other : voice.heard) {
        const Read from = read.value(ReadKey(other.title, other.speaker));
        VoiceCard::Heard one{QString::fromStdString(other.speaker), shown.value(QString::fromStdString(other.title)), {}, {}};
        qint64 line = from.first;
        for (const Kept& kept : KeptOf(from.game)) {
            if (kept.speaker == FileNameOf(one.name)) {
                one.clip = kept.file;
                line = kept.line;
            }
        }
        if (const auto said = database.LineById(line); said && said->game == from.game && said->line.speaker == one.name) {
            one.line = said->line.text;
            one.line.replace(u'\n', QString());
        }
        card.heard.append(one);
    }
    return card;
}

std::optional<VoiceCard> VoiceBook::OfPerson(const QString& id, ReaderDatabase& database) const {
    const auto voice = met.empty() ? std::nullopt : book.VoiceOfPerson(title, id.toStdString(), met);
    if (!voice) {
        return std::nullopt;
    }
    if (KeptOf(game).isEmpty()) {
        return std::nullopt;
    }
    const QList<SpeakerRead> speakers = database.SpeakersRead(game);
    const bool spoke = std::any_of(speakers.cbegin(), speakers.cend(), [&](const SpeakerRead& one) {
        const auto who = book.PersonOf(title, one.speaker.toStdString());
        return who && who->person->id == voice->id;
    });
    return spoke ? std::optional(Told(*voice, database)) : std::nullopt;
}

QStringList VoiceBook::KeptSpeakers() const {
    QStringList out;
    for (const Kept& one : KeptOf(game)) {
        out.append(one.speaker);
    }
    return out;
}

bool VoiceBook::Keep(const QString& speaker, qint64 line, const QByteArray& ogg) const {
    const QString name = FileNameOf(speaker);
    if (name.isEmpty() || ogg.isEmpty() || KeptSpeakers().contains(name)) {
        return false;
    }
    const QString folder = clips + u'/' + FileNameOf(game);
    QDir().mkpath(folder);
    QSaveFile out(folder + QStringLiteral("/%1 %2.ogg").arg(line).arg(name));
    return out.open(QIODevice::WriteOnly) && out.write(ogg) == ogg.size() && out.commit();
}

} // namespace ReaderApp
