// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Automatic box art fetching for titles without bundled art.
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
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QSet>
#include <QObject>
#include <QString>
#include <QUrlQuery>

class QNetworkAccessManager;

namespace Home::Art {

[[nodiscard]] QString CoverFile(const QString& shared, const QString& game_id);
[[nodiscard]] QString SpineFile(const QString& shared, const QString& game_id);
/// The spine chosen in the box art window, which comes before any other spine.
[[nodiscard]] QString ChosenSpineFile(const QString& shared, const QString& game_id);
/// Keeps `picture` as the game's chosen spine.
bool SaveChosenSpine(const QString& shared, const QString& game_id, QImage picture);
/// An empty file beside them whose time says when a game's cover was last looked for by itself
/// (HomeWindow::FetchMissingArt).
[[nodiscard]] QString TriedFile(const QString& shared, const QString& game_id);
/// A cover the user chose in the box art window (box_art_box.h): it comes before every other.
[[nodiscard]] QString ChosenFile(const QString& shared, const QString& game_id);
/// Keeps `picture` as the game's chosen cover, at most 1400 high. False when it cannot be written.
bool SaveChosen(const QString& shared, const QString& game_id, QImage picture);
/// VNDB's name of a console, as the library names it ("PC" -> "win"); empty for one it has none of.
[[nodiscard]] QString VndbPlatform(const QString& system);
/// What VNDB is asked to find a game by its name.
[[nodiscard]] QJsonObject VndbSearch(const QString& title);
/// The VNDB entry of such a search's answer whose name is exactly the title's (its own, an alias, or
/// its English one): never a looser match, which finds another game as readily.
[[nodiscard]] QString VndbMatch(const QByteArray& body, const QString& title, const QString& english);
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
    QString release;        ///< The VNDB release whose box is wanted ("r73212"), else the best one
    QString path;           ///< The game's file, where the library has it (a 3DS game's product code)
    QString gametdb;        ///< Its record's GameTDB ID of this console, where it has one
};

/// One picture a source offers for a game's box front.
struct Candidate {
    QString source; ///< Where it is from, as the window names it ("VNDB", "GameTDB")
    QString label;  ///< Which box: a release's name, "By disc ID", a region
    QString meta;   ///< Its languages, year and size, said briefly
    QString url;
    int rank{};     ///< Higher first within its source (the edition named, a Japanese release)
    QImage picture; ///< As downloaded, at most 1400 high
};

/// Every box front each enabled source has for a game, each downloaded as it is found: what the
/// box art window offers to choose from. Finder takes the first one by itself instead.
class Lister : public QObject {
    Q_OBJECT

public:
    explicit Lister(QObject* parent = nullptr);
    /// Begins listing; a listing still going is dropped.
    void Start(const Want& want);
    void Stop();
    [[nodiscard]] bool Busy() const {
        return pending > 0;
    }
    /// What each source said: "3 found", "searching", "nothing found", "needs an account" (by its name).
    [[nodiscard]] QList<QPair<QString, QString>> SourceStates() const;

signals:
    void Found(const Home::Art::Candidate& candidate);
    /// A source's state changed, or the listing ended (Busy false).
    void Changed();

private:
    void Steam();
    void SteamArt(const QString& app);
    void ScreenScraper();
    void ScreenScraperGame(const QJsonObject& game, int generation_);
    void Vndb();
    void Releases(const QString& vn, int generation_);
    void Collections();
    /// Downloads one picture; on success it is a candidate. `instead`: the picture to try when it fails.
    void Fetch(Candidate candidate, const QString& instead = {});
    void Began(const QString& source);
    void Ended(const QString& source);

    QNetworkAccessManager* net{};
    Want want;
    Sources sources;
    int generation{};
    int pending{};
    QSet<QString> seen; ///< Addresses asked for already
    QList<QPair<QString, QString>> states;
    QHash<QString, int> found_of, open_of;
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
    void SteamArt(const QString& app);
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
