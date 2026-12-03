// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// A title's box art found by the program itself, where none is built in (docs/furoshiki-3.md, 14;
// the maintainer, 2026-11-10: "there should be an option where box art is missing to fetch it").
// A game Steam installed: Steam's own portrait art of it (its app ID from its folder and Steam's
// manifests). Any game: VNDB's box front and spine of a release on its console, the entry found
// by its name exactly as tools/titles.py does (or by the title record's VNDB ID). Kept in the
// shared folder's program/art as <game ID>.cover.jpg and <game ID>.spine.jpg; a spine not found
// is made in its console's look on the shelf. Then, for a cover still missing, the public
// collections that need no account (the maintainer, 2026-11-30): a PS1 or PS2 game's by its
// serial (xlenore's psx-covers and ps2-covers), a PSP or Dreamcast disc's in libretro's
// thumbnails (its serial's name there from shared/art/catalogues.json, tools/art-index.py, else
// the file's own name), a DS, 3DS or Switch game's on GameTDB (its game code; a 3DS cartridge's
// product code read from its file; a Switch title's GameTDB ID from its title record).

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

/// Where box art is looked for (the maintainer, 2026-11-23: "offer screenscraper and vndb as
/// options"): kept in the program's settings (QSettings art/*). ScreenScraper needs the user's own
/// account and a developer ID and password, which the user types too: nothing of ScreenScraper's
/// is built in (the maintainer's developer account never goes into a build).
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
    /// `said`: what was found, for the user.
    void Done(const QString& game_id, bool found, const QString& said);

private:
    void Steam();
    void ScreenScraper();
    void ScreenScraperGame(const QJsonObject& game);
    void ScreenScraperSearch(const QStringList& names);
    void AfterScreenScraper();
    /// A question to ScreenScraper's API, with the user's account and developer ID.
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
    QString problem; ///< What a source said was wrong (a login refused), for the user
};

} // namespace Home::Art
