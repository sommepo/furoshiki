// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "art_fetch.h"
#include "reader/desktop/json_file.h"

#include <algorithm>
#include <functional>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCoreApplication>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QHash>
#include <QSettings>
#include <QThreadPool>
#include <QUrl>
#include <QUrlQuery>

namespace Home::Art {

namespace {
const QByteArray Agent = "Furoshiki";
const QString VndbApi = QStringLiteral("https://api.vndb.org/kana/");

QString Read(const QString& file) {
    QFile in(file);
    return in.open(QIODevice::ReadOnly) ? QString::fromUtf8(in.readAll()) : QString();
}

/// The app ID of a Steam library's game whose install folder is `folder`.
QString AppOfFolder(const QString& steamapps, const QString& folder) {
    static const QRegularExpression installdir(QStringLiteral("\"installdir\"\\s+\"([^\"]+)\"")), appid(QStringLiteral("\"appid\"\\s+\"(\\d+)\""));
    for (const QString& manifest : QDir(steamapps).entryList({QStringLiteral("appmanifest_*.acf")}, QDir::Files)) {
        const QString text = Read(steamapps + QLatin1Char('/') + manifest);
        if (installdir.match(text).captured(1).compare(folder, Qt::CaseInsensitive) == 0) {
            return appid.match(text).captured(1);
        }
    }
    return {};
}

/// The Steam libraries of this computer: Steam's own folder and those its libraryfolders.vdf names.
QStringList SteamLibraries(const QString& steam_root) {
    QString root = steam_root;
#ifdef _WIN32
    if (root.isEmpty()) {
        root = QSettings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Valve\\Steam"), QSettings::NativeFormat).value(QStringLiteral("SteamPath")).toString();
    }
    if (root.isEmpty()) {
        root = QStringLiteral("C:/Program Files (x86)/Steam");
    }
#else
    if (root.isEmpty()) {
        root = QDir::homePath() + QStringLiteral("/.local/share/Steam");
    }
#endif
    QStringList libraries{QDir::fromNativeSeparators(root)};
    static const QRegularExpression path(QStringLiteral("\"path\"\\s+\"([^\"]+)\""));
    for (auto each = path.globalMatch(Read(root + QStringLiteral("/steamapps/libraryfolders.vdf"))); each.hasNext();) {
        const QString library = QDir::fromNativeSeparators(each.next().captured(1).replace(QStringLiteral("\\\\"), QStringLiteral("\\")));
        if (!libraries.contains(library, Qt::CaseInsensitive)) {
            libraries.append(library);
        }
    }
    return libraries;
}

QNetworkRequest Request(const QUrl& url) {
    QNetworkRequest request{url};
    request.setRawHeader("User-Agent", Agent);
    request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return request;
}

QNetworkRequest Request(const QString& url) {
    return Request(QUrl(url));
}

QString SafeGameId(const QString& game_id) {
    QString safe = game_id.trimmed();
    // Asked for each cover and spine of each frame the shelf draws.
    static const QRegularExpression unsafe(QStringLiteral("[/\\\\:*?\"<>|\\x00-\\x1f]"));
    safe.replace(unsafe, QStringLiteral("_"));
    while (safe.contains(QStringLiteral(".."))) {
        safe.replace(QStringLiteral(".."), QStringLiteral("_"));
    }
    return safe;
}

QString PlainErrorBody(const QByteArray& body) {
    QString text = QString::fromUtf8(body.left(512));
    static const QRegularExpression tags(QStringLiteral("<[^>]+>"));
    text.remove(tags);
    text = text.simplified();
    return text.left(120);
}
} // namespace

QString CoverFile(const QString& shared, const QString& game_id) {
    const QString safe = SafeGameId(game_id);
    if (safe.isEmpty()) {
        return {};
    }
    return shared + QStringLiteral("/program/art/%1.cover.jpg").arg(safe);
}

QString SpineFile(const QString& shared, const QString& game_id) {
    const QString safe = SafeGameId(game_id);
    if (safe.isEmpty()) {
        return {};
    }
    return shared + QStringLiteral("/program/art/%1.spine.jpg").arg(safe);
}

QString TriedFile(const QString& shared, const QString& game_id) {
    const QString safe = SafeGameId(game_id);
    if (safe.isEmpty()) {
        return {};
    }
    return shared + QStringLiteral("/program/art/%1.tried").arg(safe);
}

QString ChosenFile(const QString& shared, const QString& game_id) {
    const QString safe = SafeGameId(game_id);
    if (safe.isEmpty()) {
        return {};
    }
    return shared + QStringLiteral("/program/art/%1.chosen.jpg").arg(safe);
}

QString ChosenSpineFile(const QString& shared, const QString& game_id) {
    const QString safe = SafeGameId(game_id);
    if (safe.isEmpty()) {
        return {};
    }
    return shared + QStringLiteral("/program/art/%1.chosen-spine.jpg").arg(safe);
}

namespace {

bool SavePicture(const QString& file, QImage picture) {
    if (file.isEmpty() || picture.isNull()) {
        return false;
    }
    QDir().mkpath(QFileInfo(file).absolutePath());
    if (picture.height() > 1400) {
        picture = picture.scaledToHeight(1400, Qt::SmoothTransformation);
    }
    if (picture.hasAlphaChannel()) {
        QImage flat(picture.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        QPainter(&flat).drawImage(0, 0, picture);
        picture = flat;
    }
    QSaveFile out(file);
    return out.open(QIODevice::WriteOnly) && picture.save(&out, "JPEG", 92) && out.commit();
}

} // namespace

bool SaveChosen(const QString& shared, const QString& game_id, QImage picture) {
    return SavePicture(ChosenFile(shared, game_id), std::move(picture));
}

bool SaveChosenSpine(const QString& shared, const QString& game_id, QImage picture) {
    return SavePicture(ChosenSpineFile(shared, game_id), std::move(picture));
}

QString VndbPlatform(const QString& system) {
    static const QList<QPair<QString, QString>> known{
        {QStringLiteral("PC"), QStringLiteral("win")},
        {QStringLiteral("Nintendo Switch"), QStringLiteral("swi")},
        {QStringLiteral("Nintendo 3DS"), QStringLiteral("n3d")},
        {QStringLiteral("PlayStation"), QStringLiteral("ps1")},
        {QStringLiteral("PlayStation 2"), QStringLiteral("ps2")},
        {QStringLiteral("PlayStation 3"), QStringLiteral("ps3")},
        {QStringLiteral("PlayStation Portable"), QStringLiteral("psp")},
        {QStringLiteral("PlayStation Vita"), QStringLiteral("psv")},
        {QStringLiteral("Dreamcast"), QStringLiteral("drc")},
        {QStringLiteral("Nintendo DS"), QStringLiteral("nds")},
        {QStringLiteral("Sega Saturn"), QStringLiteral("sat")},
        {QStringLiteral("NEC PC-98"), QStringLiteral("p98")},
    };
    for (const auto& [name, code] : known) {
        if (name == system) {
            return code;
        }
    }
    return {};
}

QString PlainName(const QString& text) {
    QString out;
    for (const QChar c : text.normalized(QString::NormalizationForm_KC).toCaseFolded()) {
        if (c.isLetterOrNumber()) {
            out.append(c);
        }
    }
    return out;
}

static QString SteamAppOfFile(const QString& exe_name, const QString& steam_root);

/// SteamAppId asked for off the main thread, which reads whole Steam libraries; `then` on the
/// thread of `owner`, unless that went first.
static void FindSteamApp(QObject* owner, const QString& exe_path, const QString& exe_name, std::function<void(const QString&)> then) {
    QThreadPool::globalInstance()->start([owner = QPointer<QObject>(owner), exe_path, exe_name, then = std::move(then)] {
        const QString app = SteamAppId(exe_path, exe_name);
        if (QCoreApplication* const program = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(program, [owner, app, then] {
                if (owner) {
                    then(app);
                }
            }, Qt::QueuedConnection);
        }
    });
}

QString SteamAppId(const QString& exe_path, const QString& exe_name, const QString& steam_root) {
    // From its path: .../steamapps/common/<its folder>/...; or a steam_appid.txt beside it.
    const QStringList parts = QDir::fromNativeSeparators(exe_path).split(QLatin1Char('/'));
    for (int i = 0; i + 2 < parts.size(); ++i) {
        if (parts[i].compare(QStringLiteral("steamapps"), Qt::CaseInsensitive) == 0 && parts[i + 1].compare(QStringLiteral("common"), Qt::CaseInsensitive) == 0) {
            const QString found = AppOfFolder(parts.mid(0, i + 1).join(QLatin1Char('/')), parts[i + 2]);
            if (!found.isEmpty()) {
                return found;
            }
        }
    }
    if (!exe_path.isEmpty()) {
        const QString beside = Read(QFileInfo(exe_path).absolutePath() + QStringLiteral("/steam_appid.txt")).trimmed();
        if (QRegularExpression(QStringLiteral("^\\d+$")).match(beside).hasMatch()) {
            return beside;
        }
    }
    // Without a path, every game of every Steam library here, for one whose folder holds a file
    // of that name. That reads whole libraries, so a name is looked for once.
    if (exe_name.isEmpty() || !exe_path.isEmpty()) {
        return {};
    }
    static QMutex mutex;
    static QHash<QString, QString> answers;
    QMutexLocker lock(&mutex);
    const QString asked = steam_root + QLatin1Char('\n') + exe_name.toLower();
    if (const auto known = answers.constFind(asked); known != answers.constEnd()) {
        return *known;
    }
    const QString answer = SteamAppOfFile(exe_name, steam_root);
    answers.insert(asked, answer);
    return answer;
}

QString SteamAppOfFile(const QString& exe_name, const QString& steam_root) {
    for (const QString& library : SteamLibraries(steam_root)) {
        const QString common = library + QStringLiteral("/steamapps/common");
        for (const QString& folder : QDir(common).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            QDirIterator files(common + QLatin1Char('/') + folder, {exe_name}, QDir::Files, QDirIterator::Subdirectories);
            if (files.hasNext()) {
                const QString found = AppOfFolder(library + QStringLiteral("/steamapps"), folder);
                if (!found.isEmpty()) {
                    return found;
                }
            }
        }
    }
    return {};
}

namespace {

/// shared/art/catalogues.json (tools/art-index.py), built in as :/art.
const QJsonObject& Catalogues() {
    static const QJsonObject all = [] {
        return JsonFile::Read(QStringLiteral(":/art/catalogues.json"));
    }();
    return all;
}

/// A box front in libretro's thumbnails of a console (its repository's name), by the disc's name there.
QString LibretroCover(const QString& repository, QString name) {
    static const QRegularExpression not_in_names(QStringLiteral("[&*/:`<>?\\\\|\"]"));
    name.replace(not_in_names, QStringLiteral("_"));
    return QStringLiteral("https://raw.githubusercontent.com/libretro-thumbnails/%1/master/Named_Boxarts/").arg(repository) +
           QString::fromLatin1(QUrl::toPercentEncoding(name)) + QStringLiteral(".png");
}

/// GameTDB's covers of a game, the large before the small, in its region's language first.
QStringList GameTdbCovers(const QString& console, const QString& code) {
    // The last letter of a DS or 3DS game code is its region.
    static const QHash<QChar, QString> regions{{QLatin1Char('J'), QStringLiteral("JA")}, {QLatin1Char('E'), QStringLiteral("US")},
                                               {QLatin1Char('P'), QStringLiteral("EN")}, {QLatin1Char('D'), QStringLiteral("DE")},
                                               {QLatin1Char('F'), QStringLiteral("FR")}, {QLatin1Char('S'), QStringLiteral("ES")},
                                               {QLatin1Char('I'), QStringLiteral("IT")}, {QLatin1Char('K'), QStringLiteral("KO")},
                                               {QLatin1Char('U'), QStringLiteral("AU")}};
    static const QRegularExpression safe(QStringLiteral("^[A-Z0-9]{4,6}$"));
    if (!safe.match(code).hasMatch()) {
        return {};
    }
    QStringList languages;
    if (console != QStringLiteral("switch") && regions.contains(code.back())) {
        languages.append(regions.value(code.back()));
    }
    for (const QString& language : {QStringLiteral("JA"), QStringLiteral("US"), QStringLiteral("EN")}) {
        if (!languages.contains(language)) {
            languages.append(language);
        }
    }
    QStringList out;
    for (const QString& language : languages) {
        for (const QString& size : {QStringLiteral("coverHQ"), QStringLiteral("coverM")}) {
            out.append(QStringLiteral("https://art.gametdb.com/%1/%2/%3/%4.jpg").arg(console, size, language, code));
        }
    }
    return out;
}

QString PlainSerial(const QString& text) {
    QString out;
    for (const QChar c : text.toUpper()) {
        if ((c >= QLatin1Char('0') && c <= QLatin1Char('9')) || (c >= QLatin1Char('A') && c <= QLatin1Char('Z'))) {
            out.append(c);
        }
    }
    return out;
}

quint32 Le32(const QByteArray& bytes, int at) {
    const auto* b = reinterpret_cast<const uchar*>(bytes.constData()) + at;
    return b[0] | (b[1] << 8) | (b[2] << 16) | (static_cast<quint32>(b[3]) << 24);
}

} // namespace

QString ProductCode3ds(const QString& path) {
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return {};
    }
    // An NCCH header: "NCCH" at 0x100, the product code ("CTR-P-AVSJ") at 0x150.
    const auto ncch = [&file](qint64 at) -> QString {
        if (at < 0 || !file.seek(at)) {
            return {};
        }
        const QByteArray header = file.read(0x200);
        if (header.size() < 0x160 || header.mid(0x100, 4) != "NCCH") {
            return {};
        }
        const QString code = QString::fromLatin1(header.mid(0x150, 16)).section(QChar(0), 0, 0).trimmed();
        static const QRegularExpression product(QStringLiteral("^[A-Z]{3}-[A-Z]-([A-Z0-9]{4})$"));
        return product.match(code).captured(1);
    };
    const QByteArray head = file.read(0x200);
    if (head.size() < 0x200) {
        return {};
    }
    if (head.mid(0x100, 4) == "NCSD") {
        return ncch(static_cast<qint64>(Le32(head, 0x120)) * 0x200); // its first partition, in 0x200-byte units
    }
    if (head.mid(0x100, 4) == "NCCH") {
        return ncch(0);
    }
    // A CIA: its header (0x2020 bytes), certificates, ticket and TMD, each from a multiple of 64
    // bytes; then its first content, whose header is readable where the content is not encrypted.
    if (Le32(head, 0) != 0x2020) {
        return {};
    }
    const auto align = [](qint64 value) { return (value + 63) & ~qint64(63); };
    qint64 at = align(0x2020);
    for (const int size : {0x8, 0xC, 0x10}) {
        at = align(at + Le32(head, size));
    }
    return ncch(at);
}

bool EshopCard(const QImage& picture) {
    // Nearly three parts in four of the card are Nintendo's red; a box's front has a red band at most.
    const QImage small = picture.scaled(24, 24, Qt::IgnoreAspectRatio, Qt::FastTransformation).convertToFormat(QImage::Format_RGB32);
    int red = 0;
    for (int y = 0; y < small.height(); ++y) {
        for (int x = 0; x < small.width(); ++x) {
            const QRgb c = small.pixel(x, y);
            red += qRed(c) > 170 && qGreen(c) < 70 && qBlue(c) < 80 ? 1 : 0;
        }
    }
    return red * 2 > small.width() * small.height();
}

QStringList CollectionCovers(const QString& system, const QString& game_id, const QString& path, const QString& gametdb,
                             const QStringList& names) {
    QStringList out;
    const QString serial = PlainSerial(game_id);
    const QString file_name = QFileInfo(path).completeBaseName();
    const auto discs = [&](const QString& console, const QString& repository) {
        const QString named = Catalogues().value(console).toObject().value(serial).toString();
        if (!named.isEmpty()) {
            out.append(LibretroCover(repository, named));
        }
        if (!file_name.isEmpty() && file_name != named) {
            out.append(LibretroCover(repository, file_name)); // a file named as Redump names its disc
        }
    };
    static const QRegularExpression sony(QStringLiteral("^[A-Z]{4}-\\d{5}$"));
    if (system == QStringLiteral("PlayStation") && sony.match(game_id).hasMatch()) {
        out.append(QStringLiteral("https://raw.githubusercontent.com/xlenore/psx-covers/main/covers/default/%1.jpg").arg(game_id));
    } else if (system == QStringLiteral("PlayStation 2") && sony.match(game_id).hasMatch()) {
        out.append(QStringLiteral("https://raw.githubusercontent.com/xlenore/ps2-covers/main/covers/default/%1.jpg").arg(game_id));
    } else if (system == QStringLiteral("PlayStation Portable")) {
        discs(QStringLiteral("psp"), QStringLiteral("Sony_-_PlayStation_Portable"));
    } else if (system == QStringLiteral("Dreamcast")) {
        discs(QStringLiteral("dc"), QStringLiteral("Sega_-_Dreamcast"));
    } else if (system == QStringLiteral("Nintendo DS")) {
        out += GameTdbCovers(QStringLiteral("ds"), game_id.toUpper());
    } else if (system == QStringLiteral("Nintendo 3DS")) {
        // From the file, from the title record, then by the title ID in the eShop's lists (a
        // file the code cannot be read from), then by the game's names.
        QStringList codes{ProductCode3ds(path), gametdb.toUpper(),
                          Catalogues().value(QStringLiteral("3ds-titles")).toObject().value(game_id.toUpper()).toString()};
        for (const QString& name : names) {
            codes.append(Catalogues().value(QStringLiteral("3ds")).toObject().value(PlainName(name)).toString());
        }
        codes.removeAll(QString());
        codes.removeDuplicates();
        for (const QString& code : codes) {
            out += GameTdbCovers(QStringLiteral("3ds"), code);
        }
    } else if (system == QStringLiteral("Nintendo Switch")) {
        out += GameTdbCovers(QStringLiteral("switch"), gametdb.toUpper());
    }
    return out;
}

Sources LoadSources() {
    QSettings settings;
    Sources out;
    out.vndb = settings.value(QStringLiteral("art/vndb"), true).toBool();
    out.collections = settings.value(QStringLiteral("art/collections"), true).toBool();
    out.screenscraper = settings.value(QStringLiteral("art/screenscraper"), false).toBool();
    out.ss_user = settings.value(QStringLiteral("art/ss_user")).toString();
    out.ss_password = settings.value(QStringLiteral("art/ss_password")).toString();
    out.ss_dev_id = settings.value(QStringLiteral("art/ss_dev_id")).toString();
    out.ss_dev_password = settings.value(QStringLiteral("art/ss_dev_password")).toString();
    return out;
}

void SaveSources(const Sources& sources) {
    QSettings settings;
    settings.setValue(QStringLiteral("art/vndb"), sources.vndb);
    settings.setValue(QStringLiteral("art/collections"), sources.collections);
    settings.setValue(QStringLiteral("art/screenscraper"), sources.screenscraper);
    settings.setValue(QStringLiteral("art/ss_user"), sources.ss_user);
    settings.setValue(QStringLiteral("art/ss_password"), sources.ss_password);
    settings.setValue(QStringLiteral("art/ss_dev_id"), sources.ss_dev_id);
    settings.setValue(QStringLiteral("art/ss_dev_password"), sources.ss_dev_password);
}

namespace {

/// ScreenScraper's numbers of the consoles (tools/titles.py, SCREENSCRAPER_SYSTEMS), by VNDB's names.
int ScreenScraperSystem(const QString& platform) {
    static const QHash<QString, int> systems{{QStringLiteral("psp"), 61}, {QStringLiteral("ps1"), 57}, {QStringLiteral("ps2"), 58},
                                             {QStringLiteral("psv"), 62}, {QStringLiteral("drc"), 23}, {QStringLiteral("n3d"), 17},
                                             {QStringLiteral("swi"), 225}, {QStringLiteral("nds"), 15},
                                             {QStringLiteral("sat"), 22}, {QStringLiteral("p98"), 208}};
    return systems.value(platform, 0);
}

} // namespace

QString VndbMatch(const QByteArray& body, const QString& title, const QString& english) {
    const QSet<QString> wanted = QSet<QString>{PlainName(title), PlainName(english)} - QSet<QString>{QString()};
    for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QStringLiteral("results")).toArray()) {
        const QJsonObject entry = value.toObject();
        QStringList names{entry.value(QStringLiteral("title")).toString(), entry.value(QStringLiteral("alttitle")).toString()};
        for (const QJsonValue& alias : entry.value(QStringLiteral("aliases")).toArray()) {
            names.append(alias.toString());
        }
        for (const QJsonValue& other : entry.value(QStringLiteral("titles")).toArray()) {
            names.append(other.toObject().value(QStringLiteral("title")).toString());
        }
        for (const QString& name : names) {
            const QString plain = PlainName(name);
            if (!plain.isEmpty() && wanted.contains(plain)) {
                return entry.value(QStringLiteral("id")).toString();
            }
        }
    }
    return {};
}

QJsonObject VndbSearch(const QString& title) {
    return {{QStringLiteral("filters"), QJsonArray{QStringLiteral("search"), QStringLiteral("="), title}},
            {QStringLiteral("fields"), QStringLiteral("id,title,alttitle,aliases,titles.title")},
            {QStringLiteral("results"), 20}};
}

Finder::Finder(QObject* parent) : QObject(parent), net(new QNetworkAccessManager(this)) {}

bool Finder::Start(const Want& want_, const QString& shared_) {
    if (busy) {
        return false;
    }
    want = want_;
    shared = shared_;
    busy = true;
    got_cover = got_spine = false;
    cover_from.clear();
    spine_from.clear();
    problem.clear();
    sources = LoadSources();
    QDir().mkpath(shared + QStringLiteral("/program/art"));
    if (want.system == QStringLiteral("PC")) {
        Steam();
    } else {
        ScreenScraper();
    }
    return true;
}

void Finder::ScreenScraper() {
    // Query ScreenScraper when configured, looking up by serial first and falling back to exact
    // title match (matching tools/titles.py rules), preferring Japanese box art.
    const int system = ScreenScraperSystem(VndbPlatform(want.system));
    if (!sources.ScreenScraperReady() || system == 0) {
        AfterScreenScraper();
        return;
    }
    if (want.system == QStringLiteral("Nintendo Switch") || want.game_id.isEmpty() || want.game_id.startsWith(QStringLiteral("LINES-"))) {
        ScreenScraperSearch({want.title, want.english}); // its roms carry no title IDs there: by name
        return;
    }
    const QList<QPair<QString, QString>> params{
        {QStringLiteral("systemeid"), QString::number(system)},
        {QStringLiteral("romtype"), QStringLiteral("iso")},
        {QStringLiteral("romnom"), want.game_id + QStringLiteral(".iso")},
        {QStringLiteral("serialnum"), want.game_id},
    };
    QNetworkReply* reply = net->get(Request(ScreenScraperUrl(QStringLiteral("jeuInfos.php"), params)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, system] {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        const QJsonObject game = QJsonDocument::fromJson(body).object().value(QStringLiteral("response")).toObject().value(QStringLiteral("jeu")).toObject();
        if (game.isEmpty() && !body.trimmed().startsWith('{') && !body.isEmpty() && reply->error() != QNetworkReply::ContentNotFoundError) {
            const QString clean = PlainErrorBody(body);
            if (!clean.isEmpty()) {
                problem = QStringLiteral("ScreenScraper: %1").arg(clean);
            }
        }
        // Its own serial among the game's roms', and of this console: never another game.
        bool same = game.value(QStringLiteral("systeme")).toObject().value(QStringLiteral("id")).toVariant().toInt() == system;
        bool serial = false;
        const QString wanted = PlainSerial(want.game_id);
        QJsonArray roms = game.value(QStringLiteral("roms")).toArray();
        if (game.value(QStringLiteral("rom")).isObject()) {
            roms.append(game.value(QStringLiteral("rom")));
        }
        for (const QJsonValue& rom : roms) {
            const QJsonObject r = rom.toObject();
            serial = serial || PlainSerial(r.value(QStringLiteral("romserial")).toString()) == wanted;
            for (const QJsonValue& s : r.value(QStringLiteral("serials")).toArray()) {
                serial = serial || PlainSerial(s.toString()) == wanted;
            }
        }
        if (same && serial) {
            ScreenScraperGame(game);
        } else if (problem.isEmpty()) {
            ScreenScraperSearch({want.title, want.english});
        } else {
            AfterScreenScraper();
        }
    });
}

void Finder::ScreenScraperSearch(const QStringList& names) {
    QStringList left;
    for (const QString& name : names) {
        if (!name.trimmed().isEmpty()) {
            left.append(name.trimmed());
        }
    }
    const int system = ScreenScraperSystem(VndbPlatform(want.system));
    if (left.isEmpty()) {
        AfterScreenScraper();
        return;
    }
    const QString search = left.takeFirst();
    const QList<QPair<QString, QString>> params{
        {QStringLiteral("systemeid"), QString::number(system)},
        {QStringLiteral("recherche"), search},
    };
    QNetworkReply* reply = net->get(Request(ScreenScraperUrl(QStringLiteral("jeuRecherche.php"), params)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, left, system] {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        if (!body.trimmed().startsWith('{') && !body.isEmpty() && reply->error() != QNetworkReply::ContentNotFoundError) {
            const QString clean = PlainErrorBody(body);
            if (!clean.isEmpty() && problem.isEmpty()) {
                problem = QStringLiteral("ScreenScraper: %1").arg(clean);
            }
            AfterScreenScraper();
            return;
        }
        const QSet<QString> wanted = QSet<QString>{PlainName(want.title), PlainName(want.english)} - QSet<QString>{QString()};
        for (const QJsonValue& value : QJsonDocument::fromJson(body).object().value(QStringLiteral("response")).toObject().value(QStringLiteral("jeux")).toArray()) {
            const QJsonObject game = value.toObject();
            if (game.value(QStringLiteral("systeme")).toObject().value(QStringLiteral("id")).toVariant().toInt() != system) {
                continue;
            }
            for (const QJsonValue& name : game.value(QStringLiteral("noms")).toArray()) {
                const QString plain = PlainName(name.toObject().value(QStringLiteral("text")).toString());
                if (!plain.isEmpty() && wanted.contains(plain)) {
                    ScreenScraperGame(game);
                    return;
                }
            }
        }
        ScreenScraperSearch(left);
    });
}

void Finder::ScreenScraperGame(const QJsonObject& game) {
    // Its box front and spine, the Japanese ones before any other region's.
    static const QStringList regions{QStringLiteral("jp"), QStringLiteral("wor"), QStringLiteral("ss"), QStringLiteral("us"), QStringLiteral("eu")};
    const auto best = [&game](const QString& kind) {
        QString url;
        int rank = 99;
        for (const QJsonValue& value : game.value(QStringLiteral("medias")).toArray()) {
            const QJsonObject media = value.toObject();
            if (media.value(QStringLiteral("type")).toString() != kind || media.value(QStringLiteral("url")).toString().isEmpty()) {
                continue;
            }
            const int at = static_cast<int>(regions.indexOf(media.value(QStringLiteral("region")).toString()));
            const int r = at < 0 ? 50 : at;
            if (r < rank) {
                rank = r;
                url = media.value(QStringLiteral("url")).toString();
            }
        }
        return url;
    };
    const QString front = best(QStringLiteral("box-2D")), side = best(QStringLiteral("box-2D-side"));
    const auto spine = [this, side] {
        if (side.isEmpty() || got_spine) {
            AfterScreenScraper();
            return;
        }
        Save(side, SpineFile(shared, want.game_id), true, [this](bool ok) {
            if (ok) {
                got_spine = true;
                spine_from = QStringLiteral("ScreenScraper");
            }
            AfterScreenScraper();
        });
    };
    if (front.isEmpty() || got_cover) {
        spine();
        return;
    }
    Save(front, CoverFile(shared, want.game_id), false, [this, spine](bool ok) {
        if (ok) {
            got_cover = true;
            cover_from = QStringLiteral("ScreenScraper");
        }
        spine();
    });
}

QUrl Finder::ScreenScraperUrl(const QString& page, const QList<QPair<QString, QString>>& params) const {
    QList<QPair<QString, QString>> all = params;
    all.append({QStringLiteral("devid"), sources.ss_dev_id});
    all.append({QStringLiteral("devpassword"), sources.ss_dev_password});
    all.append({QStringLiteral("softname"), QStringLiteral("Furoshiki")});
    all.append({QStringLiteral("output"), QStringLiteral("json")});
    all.append({QStringLiteral("ssid"), sources.ss_user});
    all.append({QStringLiteral("sspassword"), sources.ss_password});
    QByteArray encoded;
    for (const auto& [key, val] : all) {
        if (!encoded.isEmpty()) {
            encoded += '&';
        }
        encoded += QUrl::toPercentEncoding(key) + '=' + QUrl::toPercentEncoding(val);
    }
    QUrl url(QStringLiteral("https://api.screenscraper.fr/api2/") + page);
    url.setQuery(QString::fromLatin1(encoded), QUrl::StrictMode);
    return url;
}

void Finder::AfterScreenScraper() {
    // Fall back to VNDB for any remaining missing art when enabled.
    if (sources.vndb && !(got_cover && got_spine)) {
        Vndb();
    } else {
        AfterVndb();
    }
}

void Finder::AfterVndb() {
    // Fall back to public cover collections when enabled and cover art is still missing.
    if (sources.collections && !got_cover) {
        Collections(CollectionCovers(want.system, want.game_id, want.path, want.gametdb, {want.title, want.english}));
    } else {
        Finish();
    }
}

void Finder::Collections(QStringList left) {
    if (left.isEmpty() || got_cover) {
        Finish();
        return;
    }
    const QString url = left.takeFirst();
    Save(url, CoverFile(shared, want.game_id), false, [this, left, url](bool ok) {
        if (!ok) {
            Collections(left);
            return;
        }
        got_cover = true;
        cover_from = url.contains(QStringLiteral("gametdb.com")) ? QStringLiteral("GameTDB")
                     : url.contains(QStringLiteral("libretro")) ? QStringLiteral("libretro")
                                                                 : QStringLiteral("xlenore");
        Finish();
    });
}

void Finder::Steam() {
    FindSteamApp(this, want.exe_path, want.exe_name, [this](const QString& app) { SteamArt(app); });
}

void Finder::SteamArt(const QString& app) {
    if (app.isEmpty()) {
        ScreenScraper();
        return;
    }
    // Steam's portrait art, as its library shows a game: a box's front, near enough.
    Save(QStringLiteral("https://cdn.cloudflare.steamstatic.com/steam/apps/%1/library_600x900_2x.jpg").arg(app), CoverFile(shared, want.game_id), false, [this, app](bool ok) {
        if (ok) {
            got_cover = true;
            cover_from = QStringLiteral("Steam");
            ScreenScraper(); // a spine, perhaps
            return;
        }
        Save(QStringLiteral("https://cdn.cloudflare.steamstatic.com/steam/apps/%1/library_600x900.jpg").arg(app), CoverFile(shared, want.game_id), false, [this](bool small) {
            if (small) {
                got_cover = true;
                cover_from = QStringLiteral("Steam");
            }
            ScreenScraper();
        });
    });
}

void Finder::Vndb() {
    if (VndbPlatform(want.system).isEmpty()) {
        AfterVndb();
        return;
    }
    if (!want.vndb.isEmpty()) {
        Releases(want.vndb);
        return;
    }
    const QJsonObject query = VndbSearch(want.title);
    QNetworkRequest request = Request(VndbApi + QStringLiteral("vn"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply* reply = net->post(request, QJsonDocument(query).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const QString vn = VndbMatch(reply->readAll(), want.title, want.english);
        if (vn.isEmpty()) {
            AfterVndb();
        } else {
            Releases(vn);
        }
    });
}

void Finder::Releases(const QString& vn) {
    const QString platform = VndbPlatform(want.system);
    const QJsonObject query{{QStringLiteral("filters"), QJsonArray{QStringLiteral("and"), QJsonArray{QStringLiteral("vn"), QStringLiteral("="), QJsonArray{QStringLiteral("id"), QStringLiteral("="), vn}},
                                                               QJsonArray{QStringLiteral("platform"), QStringLiteral("="), platform}}},
                            {QStringLiteral("fields"), QStringLiteral("id,languages.lang,platforms,images{type,url,dims,sexual}")},
                            {QStringLiteral("results"), 100}};
    QNetworkRequest request = Request(VndbApi + QStringLiteral("release"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply* reply = net->post(request, QJsonDocument(query).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, platform] {
        reply->deleteLater();
        // A Japanese release's pictures first; a release of this console alone before one of several.
        QString front, side;
        int front_rank = -1, side_rank = -1;
        for (const QJsonValue& value : QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("results")).toArray()) {
            const QJsonObject release = value.toObject();
            bool japanese = false;
            for (const QJsonValue& language : release.value(QStringLiteral("languages")).toArray()) {
                japanese = japanese || language.toObject().value(QStringLiteral("lang")).toString() == QStringLiteral("ja");
            }
            const QJsonArray platforms = release.value(QStringLiteral("platforms")).toArray();
            if (!platforms.contains(platform)) {
                continue; // only this console's boxes, never another's
            }
            // The edition named (Want::release) before any other.
            const bool named = !want.release.isEmpty() && release.value(QStringLiteral("id")).toString() == want.release;
            const int rank = (named ? 4 : 0) + (japanese ? 2 : 0) + (platforms.size() == 1 ? 1 : 0);
            for (const QJsonValue& picture : release.value(QStringLiteral("images")).toArray()) {
                const QJsonObject image = picture.toObject();
                if (image.value(QStringLiteral("sexual")).toDouble() >= 1) {
                    continue;
                }
                const QJsonArray dims = image.value(QStringLiteral("dims")).toArray();
                const QString type = image.value(QStringLiteral("type")).toString(), url = image.value(QStringLiteral("url")).toString();
                if (type == QStringLiteral("pkgfront") && rank > front_rank) {
                    front = url;
                    front_rank = rank;
                } else if (type == QStringLiteral("pkgside") && dims.size() == 2 && dims[1].toInt() >= 4 * std::max(1, dims[0].toInt()) && rank > side_rank) {
                    side = url; // a spine stands at least four times as tall as it is wide
                    side_rank = rank;
                }
            }
        }
        const auto spine = [this, side] {
            if (side.isEmpty() || got_spine) {
                AfterVndb();
                return;
            }
            Save(side, SpineFile(shared, want.game_id), true, [this](bool ok) {
                if (ok) {
                    got_spine = true;
                    spine_from = QStringLiteral("VNDB");
                }
                AfterVndb();
            });
        };
        if (front.isEmpty() || got_cover) {
            spine();
            return;
        }
        Save(front, CoverFile(shared, want.game_id), false, [this, spine](bool ok) {
            if (ok) {
                got_cover = true;
                cover_from = QStringLiteral("VNDB");
            }
            spine();
        });
    });
}

void Finder::Save(const QString& url, const QString& file, bool spine, std::function<void(bool)> then) {
    const QUrl parsed(url);
    if (file.isEmpty() || (parsed.scheme() != QStringLiteral("https") && parsed.scheme() != QStringLiteral("http"))) {
        then(false);
        return;
    }
    QNetworkReply* reply = net->get(Request(parsed));
    const bool switch_card = url.contains(QStringLiteral("art.gametdb.com/switch/"));
    connect(reply, &QNetworkReply::finished, this, [reply, file, spine, then, switch_card] {
        reply->deleteLater();
        QImage picture;
        if (reply->error() == QNetworkReply::NoError) {
            constexpr qint64 MaxImageBytes = 20ll * 1024 * 1024;
            const QByteArray bytes = reply->read(MaxImageBytes + 1);
            if (bytes.size() <= MaxImageBytes) {
                picture.loadFromData(bytes);
            }
        }
        if (picture.isNull() || picture.width() < 40 || (switch_card && EshopCard(picture))) {
            then(false);
            return;
        }
        // At most as large as the built-in ones are kept: 1400 high for a cover, 1000 for a spine.
        const int most = spine ? 1000 : 1400;
        if (picture.height() > most) {
            picture = picture.scaledToHeight(most, Qt::SmoothTransformation);
        }
        QSaveFile out(file);
        if (!out.open(QIODevice::WriteOnly) || !picture.save(&out, "JPEG", 90)) {
            then(false);
            return;
        }
        then(out.commit());
    });
}

void Finder::Finish() {
    busy = false;
    const bool found = got_cover || got_spine;
    QString said;
    if (got_cover && got_spine) {
        said = cover_from == spine_from ? QStringLiteral("Box art found: cover & spine (%1)").arg(cover_from)
                                        : QStringLiteral("Box art found: cover (%1), spine (%2)").arg(cover_from, spine_from);
    } else if (got_cover) {
        said = QStringLiteral("Box art found: cover (%1)").arg(cover_from);
    } else if (got_spine) {
        said = QStringLiteral("Box art found: spine (%1)").arg(spine_from);
    } else {
        said = QStringLiteral("No box art found for %1").arg(want.title);
    }
    if (!problem.isEmpty()) {
        said += QStringLiteral(" (%1)").arg(problem);
    }
    qInfo("box art: %s (%s): %s", qUtf8Printable(want.game_id), qUtf8Printable(want.system), qUtf8Printable(said));
    emit Done(want.game_id, found, said);
}


// ---- Every candidate, for the box art window ----

Lister::Lister(QObject* parent) : QObject(parent), net(new QNetworkAccessManager(this)) {}

void Lister::Stop() {
    ++generation;
    pending = 0;
    open_of.clear();
}

void Lister::Start(const Want& want_) {
    Stop();
    want = want_;
    sources = LoadSources();
    seen.clear();
    states.clear();
    found_of.clear();
    if (want.system == QStringLiteral("PC")) {
        Steam();
    }
    if (ScreenScraperSystem(VndbPlatform(want.system)) != 0) {
        if (sources.ScreenScraperReady()) {
            ScreenScraper();
        } else {
            states.append({QStringLiteral("ScreenScraper"), QStringLiteral("needs an account")});
        }
    }
    if (!VndbPlatform(want.system).isEmpty()) {
        if (sources.vndb) {
            Vndb();
        } else {
            states.append({QStringLiteral("VNDB"), QStringLiteral("off")});
        }
    }
    if (sources.collections) {
        Collections();
    }
    emit Changed();
}

QList<QPair<QString, QString>> Lister::SourceStates() const {
    return states;
}

void Lister::Began(const QString& source) {
    ++pending;
    ++open_of[source];
    for (auto& [name, state] : states) {
        if (name == source) {
            if (found_of.value(source) == 0) {
                state = QStringLiteral("searching");
            }
            return;
        }
    }
    states.append({source, QStringLiteral("searching")});
}

void Lister::Ended(const QString& source) {
    pending = std::max(0, pending - 1);
    const int open = --open_of[source];
    for (auto& [name, state] : states) {
        if (name == source) {
            const int found = found_of.value(source);
            state = found > 0 ? QStringLiteral("%1 found").arg(found) : open > 0 ? QStringLiteral("searching") : QStringLiteral("nothing found");
        }
    }
    emit Changed();
}

void Lister::Fetch(Candidate candidate, const QString& instead) {
    const QUrl parsed(candidate.url);
    if (seen.contains(candidate.url) || (parsed.scheme() != QStringLiteral("https") && parsed.scheme() != QStringLiteral("http"))) {
        return;
    }
    seen.insert(candidate.url);
    Began(candidate.source);
    const int asked = generation;
    QNetworkReply* reply = net->get(Request(parsed));
    connect(reply, &QNetworkReply::finished, this, [this, reply, candidate, instead, asked]() mutable {
        reply->deleteLater();
        if (asked != generation) {
            return;
        }
        QImage picture;
        if (reply->error() == QNetworkReply::NoError) {
            constexpr qint64 MaxImageBytes = 20ll * 1024 * 1024;
            const QByteArray bytes = reply->read(MaxImageBytes + 1);
            if (bytes.size() <= MaxImageBytes) {
                picture.loadFromData(bytes);
            }
        }
        const bool card = candidate.url.contains(QStringLiteral("art.gametdb.com/switch/")) && !picture.isNull() && EshopCard(picture);
        if (picture.isNull() || picture.width() < 40 || card) {
            if (!instead.isEmpty()) {
                Candidate next = candidate;
                next.url = instead;
                Fetch(next);
            }
            Ended(candidate.source);
            return;
        }
        const QString size = QStringLiteral("%1×%2").arg(picture.width()).arg(picture.height());
        candidate.meta = candidate.meta.isEmpty() ? size : candidate.meta + QStringLiteral(" · ") + size;
        if (picture.height() > 1400) {
            picture = picture.scaledToHeight(1400, Qt::SmoothTransformation);
        }
        candidate.picture = picture;
        ++found_of[candidate.source];
        emit Found(candidate);
        Ended(candidate.source);
    });
}

void Lister::Steam() {
    const QString source = QStringLiteral("Steam");
    Began(source);
    FindSteamApp(this, want.exe_path, want.exe_name, [this, source, asked = generation](const QString& app) {
        if (asked != generation) {
            return;
        }
        if (!app.isEmpty()) {
            SteamArt(app);
        }
        Ended(source);
        if (app.isEmpty()) {
            for (auto& [name, state] : states) {
                if (name == source) {
                    state = QStringLiteral("not a Steam game");
                }
            }
            emit Changed();
        }
    });
}

void Lister::SteamArt(const QString& app) {
    Candidate c;
    c.source = QStringLiteral("Steam");
    c.label = QStringLiteral("Library art");
    c.rank = 1;
    c.url = QStringLiteral("https://cdn.cloudflare.steamstatic.com/steam/apps/%1/library_600x900_2x.jpg").arg(app);
    Fetch(c, QStringLiteral("https://cdn.cloudflare.steamstatic.com/steam/apps/%1/library_600x900.jpg").arg(app));
}

void Lister::ScreenScraper() {
    const QString source = QStringLiteral("ScreenScraper");
    const int system = ScreenScraperSystem(VndbPlatform(want.system));
    const auto url = [this](const QString& page, const QList<QPair<QString, QString>>& params) {
        QList<QPair<QString, QString>> all = params;
        all.append({QStringLiteral("devid"), sources.ss_dev_id});
        all.append({QStringLiteral("devpassword"), sources.ss_dev_password});
        all.append({QStringLiteral("softname"), QStringLiteral("Furoshiki")});
        all.append({QStringLiteral("output"), QStringLiteral("json")});
        all.append({QStringLiteral("ssid"), sources.ss_user});
        all.append({QStringLiteral("sspassword"), sources.ss_password});
        QByteArray encoded;
        for (const auto& [key, val] : all) {
            encoded += (encoded.isEmpty() ? "" : "&") + QUrl::toPercentEncoding(key) + '=' + QUrl::toPercentEncoding(val);
        }
        QUrl out(QStringLiteral("https://api.screenscraper.fr/api2/") + page);
        out.setQuery(QString::fromLatin1(encoded), QUrl::StrictMode);
        return out;
    };
    const bool by_serial = want.system != QStringLiteral("Nintendo Switch") && !want.game_id.isEmpty() && !want.game_id.startsWith(QStringLiteral("LINES-"));
    const int asked = generation;
    const auto search = [this, url, system, source, asked] {
        Began(source);
        const QUrl address = url(QStringLiteral("jeuRecherche.php"), {{QStringLiteral("systemeid"), QString::number(system)}, {QStringLiteral("recherche"), want.title}});
        QNetworkReply* reply = net->get(Request(address));
        connect(reply, &QNetworkReply::finished, this, [this, reply, system, source, asked] {
            reply->deleteLater();
            if (asked != generation) {
                return;
            }
            const QSet<QString> wanted = QSet<QString>{PlainName(want.title), PlainName(want.english)} - QSet<QString>{QString()};
            for (const QJsonValue& value : QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("response")).toObject().value(QStringLiteral("jeux")).toArray()) {
                const QJsonObject game = value.toObject();
                if (game.value(QStringLiteral("systeme")).toObject().value(QStringLiteral("id")).toVariant().toInt() != system) {
                    continue;
                }
                bool same = false;
                for (const QJsonValue& name : game.value(QStringLiteral("noms")).toArray()) {
                    same = same || wanted.contains(PlainName(name.toObject().value(QStringLiteral("text")).toString()));
                }
                if (same) {
                    ScreenScraperGame(game, asked);
                    break;
                }
            }
            Ended(source);
        });
    };
    if (!by_serial) {
        search();
        return;
    }
    Began(source);
    const QUrl address = url(QStringLiteral("jeuInfos.php"), {{QStringLiteral("systemeid"), QString::number(system)},
                                                             {QStringLiteral("romtype"), QStringLiteral("iso")},
                                                             {QStringLiteral("romnom"), want.game_id + QStringLiteral(".iso")},
                                                             {QStringLiteral("serialnum"), want.game_id}});
    QNetworkReply* reply = net->get(Request(address));
    connect(reply, &QNetworkReply::finished, this, [this, reply, system, source, asked, search] {
        reply->deleteLater();
        if (asked != generation) {
            return;
        }
        const QJsonObject game = QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("response")).toObject().value(QStringLiteral("jeu")).toObject();
        // Its own serial among the game's roms', and of this console: never another game.
        bool serial = false;
        const QString wanted = PlainSerial(want.game_id);
        QJsonArray roms = game.value(QStringLiteral("roms")).toArray();
        if (game.value(QStringLiteral("rom")).isObject()) {
            roms.append(game.value(QStringLiteral("rom")));
        }
        for (const QJsonValue& rom : roms) {
            const QJsonObject r = rom.toObject();
            serial = serial || PlainSerial(r.value(QStringLiteral("romserial")).toString()) == wanted;
            for (const QJsonValue& s : r.value(QStringLiteral("serials")).toArray()) {
                serial = serial || PlainSerial(s.toString()) == wanted;
            }
        }
        if (serial && game.value(QStringLiteral("systeme")).toObject().value(QStringLiteral("id")).toVariant().toInt() == system) {
            ScreenScraperGame(game, asked);
        } else {
            search();
        }
        Ended(source);
    });
}

void Lister::ScreenScraperGame(const QJsonObject& game, int asked) {
    if (asked != generation) {
        return;
    }
    static const QStringList regions{QStringLiteral("jp"), QStringLiteral("wor"), QStringLiteral("ss"), QStringLiteral("us"), QStringLiteral("eu")};
    for (const QJsonValue& value : game.value(QStringLiteral("medias")).toArray()) {
        const QJsonObject media = value.toObject();
        if (media.value(QStringLiteral("type")).toString() != QStringLiteral("box-2D")) {
            continue;
        }
        const QString region = media.value(QStringLiteral("region")).toString();
        Candidate c;
        c.source = QStringLiteral("ScreenScraper");
        c.label = region.isEmpty() ? QStringLiteral("Box front") : QStringLiteral("Box front, ") + region.toUpper();
        const int at = static_cast<int>(regions.indexOf(region));
        c.rank = at < 0 ? 0 : 10 - at;
        c.url = media.value(QStringLiteral("url")).toString();
        Fetch(c);
    }
}

void Lister::Vndb() {
    const QString source = QStringLiteral("VNDB");
    if (!want.vndb.isEmpty()) {
        Releases(want.vndb, generation);
        return;
    }
    Began(source);
    const int asked = generation;
    QNetworkRequest request = Request(VndbApi + QStringLiteral("vn"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply* reply = net->post(request, QJsonDocument(VndbSearch(want.title)).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, source, asked] {
        reply->deleteLater();
        if (asked != generation) {
            return;
        }
        const QString vn = VndbMatch(reply->readAll(), want.title, want.english);
        if (!vn.isEmpty()) {
            Releases(vn, asked);
        }
        Ended(source);
    });
}

void Lister::Releases(const QString& vn, int asked) {
    const QString source = QStringLiteral("VNDB");
    const QString platform = VndbPlatform(want.system);
    const QJsonObject query{{QStringLiteral("filters"), QJsonArray{QStringLiteral("and"), QJsonArray{QStringLiteral("vn"), QStringLiteral("="), QJsonArray{QStringLiteral("id"), QStringLiteral("="), vn}},
                                                               QJsonArray{QStringLiteral("platform"), QStringLiteral("="), platform}}},
                            {QStringLiteral("fields"), QStringLiteral("id,title,released,languages.lang,platforms,images{type,url,dims,sexual}")},
                            {QStringLiteral("results"), 100}};
    Began(source);
    QNetworkRequest request = Request(VndbApi + QStringLiteral("release"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply* reply = net->post(request, QJsonDocument(query).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, platform, source, asked] {
        reply->deleteLater();
        if (asked != generation) {
            return;
        }
        for (const QJsonValue& value : QJsonDocument::fromJson(reply->readAll()).object().value(QStringLiteral("results")).toArray()) {
            const QJsonObject release = value.toObject();
            const QJsonArray platforms = release.value(QStringLiteral("platforms")).toArray();
            if (!platforms.contains(platform)) {
                continue;
            }
            QStringList languages;
            for (const QJsonValue& language : release.value(QStringLiteral("languages")).toArray()) {
                languages.append(language.toObject().value(QStringLiteral("lang")).toString().toUpper());
            }
            const bool japanese = languages.contains(QStringLiteral("JA"));
            const bool named = !want.release.isEmpty() && release.value(QStringLiteral("id")).toString() == want.release;
            QStringList meta;
            if (!languages.isEmpty()) {
                meta.append(languages.size() > 2 ? languages.mid(0, 2).join(QLatin1Char('/')) + QStringLiteral("+") : languages.join(QLatin1Char('/')));
            }
            const QString released = release.value(QStringLiteral("released")).toString();
            if (released.size() >= 4 && released.at(0).isDigit()) {
                meta.append(released.left(4));
            }
            for (const QJsonValue& picture : release.value(QStringLiteral("images")).toArray()) {
                const QJsonObject image = picture.toObject();
                if (image.value(QStringLiteral("sexual")).toDouble() >= 1 || image.value(QStringLiteral("type")).toString() != QStringLiteral("pkgfront")) {
                    continue;
                }
                Candidate c;
                c.source = source;
                c.label = release.value(QStringLiteral("title")).toString();
                c.meta = meta.join(QStringLiteral(" · "));
                c.rank = (named ? 4 : 0) + (japanese ? 2 : 0) + (platforms.size() == 1 ? 1 : 0);
                c.url = image.value(QStringLiteral("url")).toString();
                Fetch(c);
            }
        }
        Ended(source);
    });
}

void Lister::Collections() {
    const QStringList urls = CollectionCovers(want.system, want.game_id, want.path, want.gametdb, {want.title, want.english});
    for (int i = 0; i < urls.size(); ++i) {
        const QString& url = urls[i];
        Candidate c;
        c.url = url;
        c.rank = static_cast<int>(urls.size()) - i;
        if (url.contains(QStringLiteral("gametdb.com"))) {
            // A region's large picture, else its smaller one: never both.
            if (url.contains(QStringLiteral("/coverM/"))) {
                continue;
            }
            const QStringList parts = QUrl(url).path().split(QLatin1Char('/'));
            c.source = QStringLiteral("GameTDB");
            c.label = parts.size() >= 2 ? QStringLiteral("Box front, ") + parts[parts.size() - 2] : QStringLiteral("Box front");
            Fetch(c, QString(url).replace(QStringLiteral("/coverHQ/"), QStringLiteral("/coverM/")));
        } else if (url.contains(QStringLiteral("libretro"))) {
            c.source = QStringLiteral("libretro thumbnails");
            c.label = QUrl::fromPercentEncoding(QFileInfo(QUrl(url).path()).completeBaseName().toUtf8());
            Fetch(c);
        } else {
            c.source = want.system == QStringLiteral("PlayStation") ? QStringLiteral("PS1 cover collection") : QStringLiteral("PS2 cover collection");
            c.label = QStringLiteral("By disc ID");
            Fetch(c);
        }
    }
}

} // namespace Home::Art
