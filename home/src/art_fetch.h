// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Automatic box art fetching for titles without bundled art (docs/furoshiki-3.md, 14).
// Sources checked in order:
//   - Steam portrait art for Steam-installed PC games (resolved via app manifest or steam_appid.txt).
//   - ScreenScraper (when configured with personal and developer credentials).
//   - VNDB box front and spine for a matching platform release (matched by title record VNDB ID or
//     exact normalized title as in tools/titles.py).
//   - Public no-account cover collections for remaining missing covers: xlenore psx-covers /
//     ps2-covers by serial (PS1/PS2), libretro thumbnails via shared/art/catalogues.json or
//     filename (PSP/Dreamcast), and GameTDB by game code, 3DS product code, or title record ID
//     (DS/3DS/Switch).
// Fetched art is cached under <shared>/program/art as <game ID>.cover.jpg and <game ID>.spine.jpg;
// missing spines are generated in the console's shelf style.

#pragma once

#include <functional>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QUrlQuery>

class QImage;
class QNetworkAccessManager;

namespace Home::Art {

[[nodiscard]] QString CoverFile(const QString& shared, const QString& game_id);
[[nodiscard]] QString SpineFile(const QString& shared, const QString& game_id);
/// VNDB's name of a console, as the library names it ("PC" -> "win"); empty for one it has none of.
[[nodiscard]] QString VndbPlatform(const QString& system);
/// Steam's app ID of a game Steam installed: from its path (steamapps/common/<folder>, the
/// library's appmanifest_*.acf), its steam_appid.txt, or else the Steam libraries of this computer
/// searched for its program's file. Empty when it is no Steam game.
[[nodiscard]] QString SteamAppId(const QString& exe_path, const QString& exe_name, const QString& steam_root = {});
/// Letters and figures only, folded: names compared as titles.py compares them.
[[nodiscard]] QString PlainName(const QString& text);
/// A 3DS game file's product code on its cartridge ("AVSJ" of CTR-P-AVSJ): from a .3ds/.cci's
/// first partition, a .cxi's own header, or a .cia's first content where it is not encrypted.
/// Empty where the file says none.
[[nodiscard]] QString ProductCode3ds(const QString& path);
/// The addresses a cover is looked for at in the public collections, best first (no account).
/// `gametdb`: the title record's GameTDB ID of this console, where it has one.
[[nodiscard]] QStringList CollectionCovers(const QString& system, const QString& game_id, const QString& path,
                                           const QString& gametdb, const QStringList& names);
/// Whether a picture is GameTDB's stand-in for a Switch game sold only on the eShop: a card of
/// Nintendo's red, not a box.
[[nodiscard]] bool EshopCard(const QImage& picture);

/// Enabled box art sources and credentials, stored under QSettings art/*.
/// ScreenScraper requires personal account credentials plus a developer ID and password entered
/// in settings; no ScreenScraper developer credentials are ever embedded in builds.
struct Sources {
    bool vndb{true};
    bool collections{true}; ///< The public collections with no account (CollectionCovers)
    bool screenscraper{};
    QString ss_user, ss_password, ss_dev_id, ss_dev_password;
    [[nodiscard]] bool ScreenScraperReady() const {
        return screenscraper && !ss_dev_id.isEmpty() && !ss_dev_password.isEmpty();
    }
};
[[nodiscard]] Sources LoadSources();
void SaveSources(const Sources& sources);

struct Want {
    QString game_id;
    QString title, english; ///< Its names: the one it was added under, its record's English one
    QString system;         ///< The console, as the library names it
    QString exe_path, exe_name;
    QString vndb;           ///< Its record's VNDB ID ("v12345"), where it has one
    QString release;        ///< The VNDB release whose box is wanted ("r73212"; a PC game module's), else the best one
    QString path;           ///< The game's file, where the library has it (a 3DS game's product code)
    QString gametdb;        ///< Its record's GameTDB ID of this console, where it has one
};

class Finder : public QObject {
    Q_OBJECT

public:
    explicit Finder(QObject* parent = nullptr);
    /// Begins looking; false while it looks for another.
    bool Start(const Want& want, const QString& shared);
    [[nodiscard]] bool Busy() const {
        return busy;
    }
    [[nodiscard]] const QString& GameId() const {
        return want.game_id;
    }

signals:
    /// `said`: human-readable summary of what was fetched or why fetching failed.
    void Done(const QString& game_id, bool found, const QString& said);

private:
    void Steam();
    void ScreenScraper();
    void ScreenScraperGame(const QJsonObject& game);
    void ScreenScraperSearch(const QStringList& names);
    void AfterScreenScraper();
    /// Builds a ScreenScraper API request URL with configured account and developer credentials.
    [[nodiscard]] QUrl ScreenScraperUrl(const QString& page, const QList<QPair<QString, QString>>& params) const;
    void Vndb();
    void Releases(const QString& vn);
    void AfterVndb();
    void Collections(QStringList left);
    void Save(const QString& url, const QString& file, bool spine, std::function<void(bool)> then);
    void Finish();

    QNetworkAccessManager* net{};
    Want want;
    QString shared;
    bool busy{}, got_cover{}, got_spine{};
    QString cover_from, spine_from;
    Sources sources;
    QString problem; ///< Source error message (for example, rejected credentials) shown in status output
};

} // namespace Home::Art
