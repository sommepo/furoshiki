// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The CRT filter preview's picture: a screenshot VNDB has of a game in the library, on the console
// the settings are for, or of the game shared/art/preview.json names for that console. It is
// downloaded when the page asks for it, kept in program/art/preview, and only while VNDB is on
// among the box art sources (Settings, Library). Android has the same rules in PreviewShots.kt.

#pragma once

#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QHash>

class QNetworkAccessManager;
class QRandomGenerator;

namespace Home::Art {

/// A game of the library that may lend its screenshot, the last read first.
struct PreviewGame {
    QString title, english;
    QString vndb;     ///< Its record's VNDB ID, where it has one
    QString platform; ///< VNDB's name of its console
    bool strict{};    ///< Only screenshots of that console, not of the game's other releases
};

/// VNDB's name of the console a core plays ("3ds" -> "n3d"); "win" for an engine's games.
[[nodiscard]] QString PlatformOfConsole(const QString& key);

/// How a platform's picture is drawn (shared/art/preview.json).
struct PreviewPlatform {
    int lines{480};
    bool square{}; ///< Square pixels; a home console's picture is a television's, 4:3
    QString url;   ///< The screenshot shown without a game of the library; empty: no screenshots of it
};
[[nodiscard]] PreviewPlatform PreviewPlatformOf(const QString& platform);

/// A VNDB entry's screenshots of `platform`, of the best kind it has: 3 from a release in Japanese
/// alone, 2 from one with Japanese in it, 1 from any other. Only those rated safe without `nsfw`.
/// With an empty `platform`, of any release but the two-screen handhelds'.
struct PlatformShots {
    int kind{};
    QStringList urls;
    QSet<QString> unsafe; ///< Those of `urls` not rated safe
};
[[nodiscard]] PlatformShots ShotsOf(const QJsonObject& entry, const QString& platform, bool nsfw);

/// The screenshot shown at first, always a safe one: one of the game's console before one of its
/// other releases, Japanese before another language, then a game with several before one
/// with a single one (often its title screen), then the games' own order. Empty when none has one.
struct PreviewPick {
    QString url, platform;
    bool nsfw{};
};
[[nodiscard]] PreviewPick PickPreview(const QList<PreviewGame>& games, const QJsonArray& entries);
/// Any other screenshot than `now`: a game at random, then one of its console, or of its other
/// releases where its console has none. Empty when none is left.
[[nodiscard]] PreviewPick PickAnother(const QList<PreviewGame>& games, const QJsonArray& entries, bool nsfw, const QString& now,
                                      QRandomGenerator& random);

class PreviewShots : public QObject {
    Q_OBJECT

public:
    explicit PreviewShots(const QString& shared, QObject* parent = nullptr);

    struct Shot {
        QImage picture; ///< Null until one is here
        QString platform;
        bool loading{}; ///< Another is on its way
        bool failed{};  ///< The last one asked for did not come
    };
    /// The picture for `platform`, or for every console when empty, as it is kept now. A better or
    /// a first one is looked for at the same time, once each time the page is open.
    Shot Of(const QString& platform, const QList<PreviewGame>& games);
    /// The page opens: what did not come before is looked for once more.
    void Opened();
    /// Another screenshot at random, of a game of the library or else of a well-known one.
    void Another(const QString& platform, const QList<PreviewGame>& games);

    /// Whether Another may take a screenshot that is not rated safe. Switched off, such ones go.
    [[nodiscard]] static bool Nsfw();
    void SetNsfw(bool on);

signals:
    /// Another picture is kept than before, or the one on its way did not come.
    void Changed();

private:
    struct Search {
        QString key, games;
        QList<PreviewGame> wanted;
        bool another{};          ///< Any other screenshot, at random
        QList<PreviewGame> pool; ///< The games it may be of
        bool asked{};  ///< Well-known games were fetched for this one already
        int named{};   ///< Games without a VNDB ID looked for by name so far
        bool failed{}; ///< VNDB did not answer: what is kept then is looked for again next run
    };
    [[nodiscard]] Search SearchFor(const QString& platform, const QList<PreviewGame>& games) const;
    void Done(const Search& search, bool came);
    void AnotherOf(const Search& search);
    void WellKnown(Search search);
    void WriteIndex();
    void ByIds(Search search);
    void ByName(Search search, int from);
    void Fallback(const Search& search);
    void Download(const Search& search, const PreviewPick& pick, bool fallback);

    QString folder;
    QJsonObject index; ///< Which picture is kept for each platform, and for which games
    QSet<QString> asked, loading, failures;
    struct Found {
        QString games;
        QList<PreviewGame> pool;
        QJsonArray entries;
        int well_known{}; ///< How many hundreds of well-known games are among them
    };
    QHash<QString, Found> found; ///< What VNDB said for Another, kept for this run
    QNetworkAccessManager* net;
};

} // namespace Home::Art
