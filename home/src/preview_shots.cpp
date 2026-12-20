// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "preview_shots.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSettings>

#include "art_fetch.h"

namespace Home::Art {
namespace {

constexpr int MostGames = 12;  ///< Games of the library looked at
constexpr int MostPool = 100;  ///< Games another screenshot may be of, the most VNDB answers for
constexpr int MostPages = 4;   ///< Hundreds of well-known games
constexpr int MostNamed = 3;   ///< Of them, searched for by name
constexpr int MostWide = 1280; ///< A kept picture's width
constexpr qint64 MostBytes = 20 * 1024 * 1024;

const QString VnApi = QStringLiteral("https://api.vndb.org/kana/vn");
const QString ShotFields = QStringLiteral("screenshots{url,sexual,violence,release{platforms,languages.lang}}");

QNetworkRequest Request(const QString& url) {
    QNetworkRequest request{QUrl(url)};
    request.setRawHeader("User-Agent", "Furoshiki");
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return request;
}

QNetworkRequest Query() {
    QNetworkRequest request = Request(VnApi);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    return request;
}

QJsonArray Results(QNetworkReply* reply) {
    if (reply->error() != QNetworkReply::NoError) {
        qInfo("crt preview: VNDB: %s", qUtf8Printable(reply->errorString()));
        return {};
    }
    return QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("results")).toArray();
}

const QJsonObject& Table() {
    static const QJsonObject table = [] {
        QFile file(QStringLiteral(":/art/preview.json"));
        return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
    }();
    return table;
}

/// A picture of two screens one above the other shows the upper one.
QImage OneScreen(const QImage& picture) {
    return picture.height() > picture.width() ? picture.copy(0, 0, picture.width(), picture.height() / 2) : picture;
}

} // namespace

QString PlatformOfConsole(const QString& key) {
    static const QHash<QString, QString> known{
        {QStringLiteral("ps1"), QStringLiteral("ps1")}, {QStringLiteral("ps2"), QStringLiteral("ps2")},
        {QStringLiteral("psp"), QStringLiteral("psp")}, {QStringLiteral("dc"), QStringLiteral("drc")},
        {QStringLiteral("nds"), QStringLiteral("nds")}, {QStringLiteral("3ds"), QStringLiteral("n3d")},
        {QStringLiteral("psvita"), QStringLiteral("psv")}, {QStringLiteral("switch"), QStringLiteral("swi")}};
    return known.value(key, QStringLiteral("win"));
}

PreviewPlatform PreviewPlatformOf(const QString& platform) {
    const QJsonObject one = Table().value(QStringLiteral("platforms")).toObject().value(platform).toObject();
    return {one.value(QStringLiteral("lines")).toInt(480), one.value(QStringLiteral("square")).toBool(),
            one.value(QStringLiteral("url")).toString()};
}

PlatformShots ShotsOf(const QJsonObject& entry, const QString& platform, bool nsfw) {
    PlatformShots out;
    for (const QJsonValue& value : entry.value(QStringLiteral("screenshots")).toArray()) {
        const QJsonObject shot = value.toObject();
        const QJsonObject release = shot.value(QStringLiteral("release")).toObject();
        // Safe is flagged by nobody at all; a picture without a rating counts as flagged.
        const bool unsafe = shot.value(QStringLiteral("sexual")).toDouble(1) > 0 || shot.value(QStringLiteral("violence")).toDouble(1) > 0;
        const QJsonArray on = release.value(QStringLiteral("platforms")).toArray();
        const bool fits = platform.isEmpty() ? !on.isEmpty() && !on.contains(QStringLiteral("n3d")) && !on.contains(QStringLiteral("nds"))
                                             : on.contains(QJsonValue(platform));
        if ((unsafe && !nsfw) || !fits) {
            continue;
        }
        const QJsonArray languages = release.value(QStringLiteral("languages")).toArray();
        bool japanese = false;
        for (const QJsonValue& language : languages) {
            japanese = japanese || language.toObject().value(QStringLiteral("lang")).toString() == QStringLiteral("ja");
        }
        const int kind = !japanese ? 1 : languages.size() > 1 ? 2 : 3;
        if (kind > out.kind) {
            out = {kind, {}, {}};
        }
        if (kind == out.kind) {
            const QString url = shot.value(QStringLiteral("url")).toString();
            out.urls.append(url);
            if (unsafe) {
                out.unsafe.insert(url);
            }
        }
    }
    return out;
}

PreviewPick PickPreview(const QList<PreviewGame>& games, const QJsonArray& entries) {
    PreviewPick best;
    int best_rank = 0;
    for (const PreviewGame& game : games) {
        for (const QJsonValue& value : entries) {
            const QJsonObject entry = value.toObject();
            if (game.vndb.isEmpty() || entry.value(QStringLiteral("id")).toString() != game.vndb) {
                continue;
            }
            PlatformShots shots = ShotsOf(entry, game.platform, false);
            const bool own = !shots.urls.isEmpty();
            if (!own && !game.strict) {
                shots = ShotsOf(entry, {}, false);
            }
            const int rank = shots.urls.isEmpty() ? 0 : (own ? 10 : 0) + shots.kind * 2 + (shots.urls.size() > 1 ? 1 : 0);
            if (rank > best_rank) {
                best_rank = rank;
                best = {shots.urls.at(shots.urls.size() / 2), game.platform, false};
            }
        }
    }
    return best;
}

PreviewPick PickAnother(const QList<PreviewGame>& games, const QJsonArray& entries, bool nsfw, const QString& now, QRandomGenerator& random) {
    QHash<QString, QJsonObject> by_id;
    for (const QJsonValue& value : entries) {
        by_id.insert(value.toObject().value(QStringLiteral("id")).toString(), value.toObject());
    }
    QList<QList<PreviewPick>> all;
    for (const PreviewGame& game : games) {
        QList<PreviewPick> of_game;
        for (const QString& platform : {game.platform, QString()}) {
            if (!of_game.isEmpty() || (platform.isEmpty() && game.strict)) {
                break;
            }
            const PlatformShots shots = ShotsOf(by_id.value(game.vndb), platform, nsfw);
            for (const QString& url : shots.urls) {
                if (url != now) {
                    of_game.append({url, game.platform, shots.unsafe.contains(url)});
                }
            }
        }
        if (!of_game.isEmpty()) {
            all.append(of_game);
        }
    }
    if (all.isEmpty()) {
        return {};
    }
    const QList<PreviewPick>& one = all.at(random.bounded(static_cast<int>(all.size())));
    return one.at(random.bounded(static_cast<int>(one.size())));
}

PreviewShots::PreviewShots(const QString& shared, QObject* parent)
    : QObject(parent), folder(shared + QStringLiteral("/program/art/preview")), net(new QNetworkAccessManager(this)) {
    QFile file(folder + QStringLiteral("/index.json"));
    if (file.open(QIODevice::ReadOnly)) {
        index = QJsonDocument::fromJson(file.readAll()).object();
    }
}

bool PreviewShots::Nsfw() {
    return QSettings().value(QStringLiteral("crt_allow_nsfw"), false).toBool();
}

void PreviewShots::SetNsfw(bool on) {
    QSettings().setValue(QStringLiteral("crt_allow_nsfw"), on);
    if (on) {
        return;
    }
    const QStringList keys = index.keys();
    for (const QString& key : keys) {
        const QJsonObject kept = index.value(key).toObject();
        if (kept.value(QStringLiteral("nsfw")).toBool()) {
            QFile::remove(folder + QLatin1Char('/') + QFileInfo(kept.value(QStringLiteral("file")).toString()).fileName());
            index.remove(key);
        }
    }
    WriteIndex();
    asked.clear(); // a safe one is looked for again
}

void PreviewShots::WriteIndex() {
    if (QSaveFile list(folder + QStringLiteral("/index.json")); list.open(QIODevice::WriteOnly)) {
        list.write(QJsonDocument(index).toJson());
        list.commit();
    }
}

PreviewShots::Search PreviewShots::SearchFor(const QString& asked_for, const QList<PreviewGame>& games) const {
    const QString platform = PreviewPlatformOf(asked_for).url.isEmpty() ? QString() : asked_for;
    Search search;
    search.key = platform.isEmpty() ? QStringLiteral("all") : platform;
    QStringList names;
    for (const PreviewGame& game : games) {
        if (PreviewPlatformOf(game.platform).url.isEmpty() || (!platform.isEmpty() && game.platform != platform)) {
            continue;
        }
        if (search.wanted.size() < MostGames) {
            search.wanted.append(game);
            names.append(game.platform + QLatin1Char(' ') + (game.vndb.isEmpty() ? game.title : game.vndb));
        }
        if (!game.vndb.isEmpty() && search.pool.size() < MostPool) {
            search.pool.append(game);
        }
    }
    // The number goes up when the rules above change, so that a kept picture is looked for again.
    search.games = QStringLiteral("2\n") + names.join(QLatin1Char('\n'));
    return search;
}

PreviewShots::Shot PreviewShots::Of(const QString& platform, const QList<PreviewGame>& games) {
    const Search search = SearchFor(platform, games);
    const QJsonObject kept = index.value(search.key).toObject();
    Shot out;
    if (!kept.isEmpty()) {
        // Only a plain file name of this folder.
        out.picture = QImage(folder + QLatin1Char('/') + QFileInfo(kept.value(QStringLiteral("file")).toString()).fileName());
        out.platform = kept.value(QStringLiteral("platform")).toString();
    }
    const bool fits = !out.picture.isNull() && kept.value(QStringLiteral("games")).toString() == search.games;
    const QString question = search.key + QLatin1Char('\n') + search.games;
    if (!fits && !asked.contains(question) && !loading.contains(search.key) && LoadSources().vndb) {
        asked.insert(question);
        loading.insert(search.key);
        failures.remove(search.key);
        ByIds(search);
    }
    out.loading = loading.contains(search.key);
    out.failed = failures.contains(search.key);
    return out;
}

void PreviewShots::Done(const Search& search, bool came) {
    loading.remove(search.key);
    if (!came) {
        failures.insert(search.key);
    }
    emit Changed();
}

void PreviewShots::Opened() {
    asked.clear();
    failures.clear();
}

void PreviewShots::Another(const QString& platform, const QList<PreviewGame>& games) {
    Search search = SearchFor(platform, games);
    if (loading.contains(search.key) || !LoadSources().vndb) {
        return;
    }
    search.another = true;
    loading.insert(search.key);
    failures.remove(search.key);
    if (found.value(search.key).games != search.games) {
        found.remove(search.key);
    }
    if (found.contains(search.key) || search.pool.isEmpty()) {
        AnotherOf(search);
        return;
    }
    QJsonArray ids{QStringLiteral("or")};
    for (const PreviewGame& game : search.pool) {
        ids.append(QJsonArray{QStringLiteral("id"), QStringLiteral("="), game.vndb});
    }
    const QJsonObject query{{QStringLiteral("filters"), ids}, {QStringLiteral("fields"), ShotFields}, {QStringLiteral("results"), MostPool}};
    QNetworkReply* reply = net->post(Query(), QJsonDocument(query).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, search] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            Results(reply); // says why in the log
            Done(search, false);
            return;
        }
        found.insert(search.key, {search.games, search.pool, Results(reply), 0});
        AnotherOf(search);
    });
}

void PreviewShots::AnotherOf(const Search& search) {
    const Found& have = found[search.key];
    // Few of VNDB's entries have a screenshot of a given console: well-known games are taken in a
    // hundred at a time, another hundred with each screenshot asked for, so that they vary.
    if (have.well_known > 0 && have.well_known < MostPages && !search.asked) {
        WellKnown(search);
        return;
    }
    const PreviewPick pick = PickAnother(have.pool, have.entries, Nsfw(),
                                         index.value(search.key).toObject().value(QStringLiteral("url")).toString(), *QRandomGenerator::global());
    if (!pick.url.isEmpty()) {
        Download(search, pick, false);
    } else if (have.well_known < MostPages) {
        WellKnown(search);
    } else {
        Done(search, false);
    }
}

void PreviewShots::WellKnown(Search search) {
    search.asked = true;
    QString platform = search.key;
    if (platform == QStringLiteral("all")) {
        QStringList names;
        const QJsonObject platforms = Table().value(QStringLiteral("platforms")).toObject();
        for (auto one = platforms.begin(); one != platforms.end(); ++one) {
            if (one.value().toObject().contains(QStringLiteral("url"))) {
                names.append(one.key());
            }
        }
        if (names.isEmpty()) {
            Done(search, false);
            return;
        }
        platform = names.at(QRandomGenerator::global()->bounded(static_cast<int>(names.size())));
    }
    const auto is = [](const char* what, const QJsonValue& value) {
        return QJsonArray{QString::fromLatin1(what), QStringLiteral("="), value};
    };
    const QJsonObject query{{QStringLiteral("filters"), QJsonArray{QStringLiteral("and"), is("olang", QStringLiteral("ja")), is("platform", platform),
                                                                    is("has_screenshot", 1)}},
                            {QStringLiteral("fields"), ShotFields}, {QStringLiteral("sort"), QStringLiteral("votecount")},
                            {QStringLiteral("reverse"), true}, {QStringLiteral("results"), MostPool},
                            {QStringLiteral("page"), found.value(search.key).well_known + 1}};
    QNetworkReply* reply = net->post(Query(), QJsonDocument(query).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, search, platform] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            Results(reply);
            Done(search, false);
            return;
        }
        Found& have = found[search.key];
        have.games = search.games;
        ++have.well_known;
        for (const QJsonValue& value : Results(reply)) {
            have.entries.append(value);
            have.pool.append({{}, {}, value.toObject().value(QStringLiteral("id")).toString(), platform, true});
        }
        AnotherOf(search);
    });
}

void PreviewShots::ByIds(Search search) {
    QJsonArray ids{QStringLiteral("or")};
    for (const PreviewGame& game : search.wanted) {
        if (!game.vndb.isEmpty()) {
            ids.append(QJsonArray{QStringLiteral("id"), QStringLiteral("="), game.vndb});
        }
    }
    if (ids.size() == 1) {
        ByName(search, 0);
        return;
    }
    const QJsonObject query{{QStringLiteral("filters"), ids}, {QStringLiteral("fields"), ShotFields}, {QStringLiteral("results"), MostGames}};
    QNetworkReply* reply = net->post(Query(), QJsonDocument(query).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, search]() mutable {
        reply->deleteLater();
        search.failed = reply->error() != QNetworkReply::NoError;
        const PreviewPick pick = PickPreview(search.wanted, Results(reply));
        if (pick.url.isEmpty()) {
            ByName(search, 0);
        } else {
            Download(search, pick, false);
        }
    });
}

void PreviewShots::ByName(Search search, int from) {
    int at = from;
    while (at < search.wanted.size() && (!search.wanted[at].vndb.isEmpty() || search.wanted[at].title.isEmpty())) {
        ++at;
    }
    if (at >= search.wanted.size() || search.named >= MostNamed) {
        Fallback(search);
        return;
    }
    ++search.named;
    QJsonObject query = VndbSearch(search.wanted[at].title);
    query[QStringLiteral("fields")] = query.value(QStringLiteral("fields")).toString() + QLatin1Char(',') + ShotFields;
    QNetworkReply* reply = net->post(Query(), QJsonDocument(query).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, search, at]() mutable {
        reply->deleteLater();
        search.failed = search.failed || reply->error() != QNetworkReply::NoError;
        const QJsonArray found = Results(reply);
        PreviewGame game = search.wanted[at];
        game.vndb = VndbMatch(QJsonDocument(QJsonObject{{QStringLiteral("results"), found}}).toJson(), game.title, game.english);
        const PreviewPick pick = PickPreview({game}, found);
        if (pick.url.isEmpty()) {
            ByName(search, at + 1);
        } else {
            Download(search, pick, false);
        }
    });
}

void PreviewShots::Fallback(const Search& search) {
    const QString platform = search.key == QStringLiteral("all") ? Table().value(QStringLiteral("first")).toString() : search.key;
    Download(search, {PreviewPlatformOf(platform).url, platform}, true);
}

void PreviewShots::Download(const Search& search, const PreviewPick& pick, bool fallback) {
    if (!pick.url.startsWith(QStringLiteral("https://"))) {
        Done(search, false);
        return;
    }
    QNetworkReply* reply = net->get(Request(pick.url));
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 got, qint64) {
        if (got > MostBytes) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, search, pick, fallback] {
        reply->deleteLater();
        if (pick.nsfw && !Nsfw()) { // switched off while it was on its way
            Done(search, false);
            return;
        }
        QImage picture = reply->error() == QNetworkReply::NoError ? QImage::fromData(reply->readAll()) : QImage();
        if (picture.width() < 100 || picture.height() < 100) {
            qInfo("crt preview: no picture from %s", qUtf8Printable(pick.url));
            if (!fallback && !search.another) {
                Fallback(search);
            } else {
                Done(search, false);
            }
            return;
        }
        picture = OneScreen(picture).convertToFormat(QImage::Format_RGB32);
        if (picture.width() > MostWide) {
            picture = picture.scaledToWidth(MostWide, Qt::SmoothTransformation);
        }
        const QString name = search.key + QStringLiteral(".jpg");
        QDir().mkpath(folder);
        QSaveFile file(folder + QLatin1Char('/') + name);
        if (!file.open(QIODevice::WriteOnly) || !picture.save(&file, "JPEG", 95) || !file.commit()) {
            Done(search, false);
            return;
        }
        index[search.key] = QJsonObject{{QStringLiteral("file"), name}, {QStringLiteral("platform"), pick.platform},
                                        {QStringLiteral("games"), fallback && search.failed ? QStringLiteral("?") : search.games}, {QStringLiteral("url"), pick.url}, {QStringLiteral("nsfw"), pick.nsfw}};
        WriteIndex();
        Done(search, true);
    });
}

} // namespace Home::Art
