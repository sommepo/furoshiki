// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <optional>
#include <vector>
#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include "text/cast.h"

namespace ReaderApp {

class ReaderDatabase;

/// What a names card says about a character's voice: the actor, and who of theirs the player knows.
struct VoiceCard {
    struct Heard {
        QString name;  ///< As the other game writes it
        QString title; ///< That game's
        QString line;  ///< What the clip says, or the first line that was read of them
        QString clip;  ///< The clip's file, or empty where none was kept
    };
    QString id;       ///< The character's, as on its names card ("c6502")
    QString actor;
    QString own_clip; ///< The character's own kept line in the running game, or empty
    QList<Heard> heard;

    /// The clip of `at` in `heard`, or the character's own (-1). Empty when there is none.
    [[nodiscard]] QString ClipAt(int at) const;
    /// For the popup's page: {actor, own, heard: [{name, title, line, clip}]}, the clips as true or false.
    [[nodiscard]] QJsonObject ToJson() const;
};

/**
 * The voices of the running game (../../text/cast.h has the rule), read once as it starts: its cast
 * and names, and the speakers of other games with an actor of this one, from the kept lines.
 *
 * One voiced line of each speaker is kept as a file of its own, in a folder for each game:
 * "<line's id> <speaker>.ogg". Unlike the clips of the backlog these stay.
 *
 * Unchanged once loaded, so any thread may ask it; what reads files or the database says so.
 */
class VoiceBook {
public:
    /**
     * The book of `game`, or nothing when its cast is not known. `titles`: the folder with the title
     * records, their names and the cast (docs/titles.md); `clips`: the folder of the kept lines.
     * Reads files and the database.
     */
    [[nodiscard]] static std::shared_ptr<const VoiceBook> Load(const QString& game, const QString& names_key,
                                                               const QString& titles, const QString& clips,
                                                               ReaderDatabase& database);

    /// Whether the actor of `speaker` is known: a line of theirs is worth keeping.
    [[nodiscard]] bool KnowsActorOf(const QString& speaker) const;
    /// What there is to say about a names card's person, once they have spoken in the running game and any voiced
    /// line was kept of it: before that the player has not heard them. Reads files and the database.
    [[nodiscard]] std::optional<VoiceCard> OfPerson(const QString& id, ReaderDatabase& database) const;

    /// The speakers a line is kept of in the running game. Reads the folder.
    [[nodiscard]] QStringList KeptSpeakers() const;
    /// Keeps `ogg` as the line of `speaker`, unless one is kept. Writes a file.
    bool Keep(const QString& speaker, qint64 line, const QByteArray& ogg) const;

    /// A clip worth keeping is at least and at most this long: enough to know a voice by.
    static constexpr double ShortestSeconds = 1.5;
    static constexpr double LongestSeconds = 6.0;
    /// A name as it can stand in a file's name on every system.
    [[nodiscard]] static QString FileNameOf(const QString& name);

private:
    struct Read {
        QString game;
        qint64 first{};
    };
    struct Kept {
        QString file;
        QString speaker;
        qint64 line{};
    };
    [[nodiscard]] QList<Kept> KeptOf(const QString& game) const;
    [[nodiscard]] VoiceCard Told(const Cast::Voice& voice, ReaderDatabase& database) const;

    QString game;
    std::string title;
    QString clips;
    Cast::Book book;
    std::vector<Cast::Met> met;
    QHash<QString, Read> read;    ///< "title\nspeaker" → the game and its first line of theirs
    QHash<QString, QString> shown; ///< A title's key → its name
};

} // namespace ReaderApp
