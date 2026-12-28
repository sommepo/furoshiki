// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "settings_file.h"

#include <algorithm>
#include <initializer_list>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSettings>
#include <QStringList>
#include "logs/log_rules.h"

namespace Home::SettingsFile {

namespace {

constexpr int Format = 1;
constexpr qint64 LargestFile = 16 * 1024 * 1024;

bool HasPrefix(const QString& key, std::initializer_list<const char*> prefixes) {
    return std::any_of(prefixes.begin(), prefixes.end(), [&key](const char* prefix) { return key.startsWith(QLatin1String(prefix)); });
}

bool IsOneOf(const QString& key, std::initializer_list<const char*> names) {
    return std::any_of(names.begin(), names.end(), [&key](const char* name) { return key == QLatin1String(name); });
}

/// The window's own choices.
bool ProgramKey(const QString& key) {
    return IsOneOf(key, {"sounds", "full_screen", "games_windowed", "crt_in_menus", "crt_allow_nsfw", "resume/on", "library/all_games",
                         "library/titles", "library/missing_games", "window/fit_game", "window/remember", "statistics/list_by_day",
                         "stats/goal", "stats/weekly_goal", "stats/monthly_goal", "stats/yearly_goal", "art/collections",
                         "art/screenscraper", "art/vndb", "dictionaries/faster_imports", "dictionaries/show_categories",
                         "companion/pin", "companion/text"}) ||
           HasPrefix(key, {"look/", "shelf/", "pad_layouts/"});
}

/// reader.ini's.
bool ReaderKey(const QString& key) {
    return IsOneOf(key, {"reader_touch_play", "reader_backlog_font", "reader_often_hidden", "reader_scan_replacements",
                         "reader_stats_button", "reader_stats_style", "reader_stats_scope", "reader_stats_goal", "reader_stats_scale",
                         "reader_menu_button", "reader_next_choice_button", "reader_idle_seconds", "reader_session_hud",
                         "reader_discord_enabled", "reader_clipboard_auto", "reader_capture_audio", "reader_explain_model"}) ||
           HasPrefix(key, {"picture/", "reader_popup_", "reader_dictionary_", "reader_word_mark", "reader_screen_text", "reader_card_",
                           "reader_hover_", "reader_cursor_", "reader_back_button_", "reader_read_", "reader_audio_",
                           "reader_screenshot_", "reader_picture_", "reader_anki_"});
}

/// The layers' own: any but the account's.
bool PlayKey(const QString& key) {
    return key != QLatin1String("achievements.user");
}

/// The trackpad's sliders and switches are numbers and switches only.
bool PlainValue(const QJsonValue& value) {
    return value.isBool() || value.isDouble();
}

/// A path means something on one computer only, and has the account's name in it.
bool IsPath(const QString& text) {
    return QDir::isAbsolutePath(text) || text.startsWith(QLatin1String("~/")) || text.startsWith(QLatin1String("file:")) ||
           (text.size() > 2 && text[0].isLetter() && text[1] == QLatin1Char(':') && (text[2] == QLatin1Char('\\') || text[2] == QLatin1Char('/')));
}

bool PathWithin(const QJsonValue& value) {
    if (value.isArray()) {
        const QJsonArray list = value.toArray();
        return std::any_of(list.begin(), list.end(), [](const QJsonValue& item) { return PathWithin(item); });
    }
    return value.isString() && IsPath(value.toString());
}

/// Whether a setting may be in the file at all, by its name and by what it says.
bool Allowed(bool listed, const QString& key, const QJsonValue& value) {
    return listed && !Logs::PrivateName(key.toStdString()) && !value.isNull() && !value.isUndefined() && !value.isObject() && !PathWithin(value);
}

bool HasSecret(const QJsonValue& value, const std::set<std::string>& secrets) {
    if (value.isArray()) {
        const QJsonArray list = value.toArray();
        return std::any_of(list.begin(), list.end(), [&secrets](const QJsonValue& item) { return HasSecret(item, secrets); });
    }
    const std::string text = value.toVariant().toString().toStdString();
    return std::any_of(secrets.begin(), secrets.end(), [&text](const std::string& secret) { return !secret.empty() && text.find(secret) != text.npos; });
}

using Listed = bool (*)(const QString& key);

QJsonObject Only(const QJsonObject& from, Listed listed) {
    QJsonObject out;
    for (auto it = from.begin(); it != from.end(); ++it) {
        if (Allowed(listed(it.key()), it.key(), it.value())) {
            out.insert(it.key(), it.value());
        }
    }
    return out;
}

/// A layered file's settings, each layer with only what `Only` leaves; without empty layers.
QJsonObject OnlyLayers(const QJsonObject& from) {
    QJsonObject out;
    const auto put = [](QJsonObject& in, const QString& key, const QJsonObject& layer) {
        if (!layer.isEmpty()) {
            in.insert(key, layer);
        }
    };
    put(out, QStringLiteral("all"), Only(from.value(QStringLiteral("all")).toObject(), PlayKey));
    QJsonObject consoles, games;
    const QJsonObject from_consoles = from.value(QStringLiteral("consoles")).toObject();
    for (auto it = from_consoles.begin(); it != from_consoles.end(); ++it) {
        put(consoles, it.key(), Only(it.value().toObject(), PlayKey));
    }
    const QJsonObject from_games = from.value(QStringLiteral("games")).toObject();
    for (auto it = from_games.begin(); it != from_games.end(); ++it) {
        QJsonObject of_console;
        const QJsonObject each = it.value().toObject();
        for (auto game = each.begin(); game != each.end(); ++game) {
            put(of_console, game.key(), Only(game.value().toObject(), PlayKey));
        }
        put(games, it.key(), of_console);
    }
    put(out, QStringLiteral("consoles"), consoles);
    put(out, QStringLiteral("games"), games);
    return out;
}

QJsonObject TakeOut(QJsonObject from, const std::set<std::string>& secrets) {
    for (auto it = from.begin(); it != from.end();) {
        if (it.value().isObject()) {
            *it = TakeOut(it.value().toObject(), secrets);
            ++it;
        } else if (HasSecret(it.value(), secrets)) {
            it = from.erase(it);
        } else {
            ++it;
        }
    }
    return from;
}

QJsonObject Kept(const QSettings& settings, Listed listed) {
    QJsonObject out;
    for (const QString& key : settings.allKeys()) {
        const QVariant value = settings.value(key);
        // A window's place and the like (bytes) are this computer's.
        if (value.typeId() == QMetaType::QByteArray) {
            continue;
        }
        out.insert(key, QJsonValue::fromVariant(value));
    }
    return Only(out, listed);
}

/// A settings.json: missing is empty. False when it is there and cannot be read.
bool ReadJson(const QString& path, QJsonObject& out) {
    out = {};
    QFile file(path);
    if (!file.exists()) {
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray text = file.readAll();
    if (text.trimmed().isEmpty()) {
        return true;
    }
    const QJsonDocument read = QJsonDocument::fromJson(text);
    out = read.object();
    return read.isObject();
}

bool WriteFile(const QString& path, const QByteArray& text) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(text) == text.size() && file.commit();
}

/// The settings of `now` that a file may have replaced by those of `file`; the others stay.
QJsonObject Replaced(QJsonObject now, const QJsonObject& file, Listed listed) {
    const QJsonObject ours = Only(now, listed);
    for (auto it = ours.begin(); it != ours.end(); ++it) {
        now.remove(it.key());
    }
    for (auto it = file.begin(); it != file.end(); ++it) {
        now.insert(it.key(), it.value());
    }
    return now;
}

QStringList KeysOf(const QJsonObject& first, const QJsonObject& second) {
    QStringList keys = first.keys() + second.keys();
    keys.removeDuplicates();
    return keys;
}

QJsonObject ReplacedLayers(QJsonObject now, const QJsonObject& file) {
    const auto put = [](QJsonObject& in, const QString& key, const QJsonObject& value) {
        if (value.isEmpty()) {
            in.remove(key);
        } else {
            in.insert(key, value);
        }
    };
    const QString all = QStringLiteral("all"), consoles = QStringLiteral("consoles"), games = QStringLiteral("games");
    put(now, all, Replaced(now.value(all).toObject(), file.value(all).toObject(), PlayKey));
    QJsonObject now_consoles = now.value(consoles).toObject();
    const QJsonObject file_consoles = file.value(consoles).toObject();
    for (const QString& console : KeysOf(now_consoles, file_consoles)) {
        put(now_consoles, console, Replaced(now_consoles.value(console).toObject(), file_consoles.value(console).toObject(), PlayKey));
    }
    put(now, consoles, now_consoles);
    QJsonObject now_games = now.value(games).toObject();
    const QJsonObject file_games = file.value(games).toObject();
    for (const QString& console : KeysOf(now_games, file_games)) {
        QJsonObject now_each = now_games.value(console).toObject();
        const QJsonObject file_each = file_games.value(console).toObject();
        for (const QString& game : KeysOf(now_each, file_each)) {
            put(now_each, game, Replaced(now_each.value(game).toObject(), file_each.value(game).toObject(), PlayKey));
        }
        put(now_games, console, now_each);
    }
    put(now, games, now_games);
    return now;
}

void Replace(QSettings& settings, const QJsonObject& file, Listed listed, const std::function<bool(const QString&)>& here = {}) {
    const QJsonObject ours = Kept(settings, listed);
    for (auto it = ours.begin(); it != ours.end(); ++it) {
        if (!file.contains(it.key())) {
            settings.remove(it.key());
        }
    }
    for (auto it = file.begin(); it != file.end(); ++it) {
        if (!here || here(it.key())) {
            settings.setValue(it.key(), it.value().toVariant());
        }
    }
    settings.sync();
}

/// The file's parts cut to what they may have: for a file read, and for one from somewhere else.
QJsonObject Cut(const QJsonObject& file) {
    QJsonObject out;
    out.insert(QStringLiteral("program"), Only(file.value(QStringLiteral("program")).toObject(), ProgramKey));
    out.insert(QStringLiteral("reading"), Only(file.value(QStringLiteral("reading")).toObject(), ReaderKey));
    out.insert(QStringLiteral("play"), OnlyLayers(file.value(QStringLiteral("play")).toObject()));
    QJsonObject trackpad = Only(file.value(QStringLiteral("trackpad")).toObject(), PlayKey);
    for (auto it = trackpad.begin(); it != trackpad.end();) {
        it = PlainValue(it.value()) ? it + 1 : trackpad.erase(it);
    }
    out.insert(QStringLiteral("trackpad"), trackpad);
    return out;
}

} // namespace

QJsonObject Read(const Places& places, const std::set<std::string>& secrets) {
    QJsonObject file;
    file.insert(QStringLiteral("program"), Kept(*places.program, ProgramKey));
    const QSettings shared_ini(places.reader_shared, QSettings::IniFormat);
    const QSettings own_ini(places.reader, QSettings::IniFormat);
    QJsonObject reading = Kept(shared_ini, ReaderKey);
    const QJsonObject own = Kept(own_ini, ReaderKey);
    for (auto it = own.begin(); it != own.end(); ++it) {
        reading.insert(it.key(), it.value());
    }
    file.insert(QStringLiteral("reading"), reading);
    QJsonObject play, shared;
    if (ReadJson(places.play, play)) {
        file.insert(QStringLiteral("play"), play);
    }
    if (ReadJson(places.shared, shared)) {
        file.insert(QStringLiteral("trackpad"), shared.value(QStringLiteral("steam")));
    }
    file = TakeOut(Cut(file), secrets);
    file.insert(QStringLiteral("furoshiki_settings"), Format);
    return file;
}

QByteArray Text(const QJsonObject& file) {
    return QJsonDocument(file).toJson();
}

QJsonObject Parse(const QByteArray& text, QString& error) {
    const QJsonObject read = text.size() > LargestFile ? QJsonObject() : QJsonDocument::fromJson(text).object();
    const int format = read.value(QStringLiteral("furoshiki_settings")).toInt();
    if (format < 1) {
        error = QStringLiteral("Couldn't import settings: this isn't a Furoshiki settings file");
        return {};
    }
    if (format > Format) {
        error = QStringLiteral("Couldn't import settings: this file is from a newer version. Update Furoshiki first");
        return {};
    }
    QJsonObject out = Cut(read);
    out.insert(QStringLiteral("furoshiki_settings"), format);
    return out;
}

bool Apply(const QJsonObject& file, const Places& places) {
    QJsonObject play, shared;
    // Both are read before anything is written, so that a damaged one stops it all.
    if (!ReadJson(places.play, play) || !ReadJson(places.shared, shared)) {
        return false;
    }
    play = ReplacedLayers(play, file.value(QStringLiteral("play")).toObject());
    if (!play.contains(QStringLiteral("format"))) {
        play.insert(QStringLiteral("format"), 1);
    }
    const QJsonObject trackpad = file.value(QStringLiteral("trackpad")).toObject();
    if (trackpad.isEmpty()) {
        shared.remove(QStringLiteral("steam"));
    } else {
        shared.insert(QStringLiteral("steam"), trackpad);
    }
    if (!WriteFile(places.play, QJsonDocument(play).toJson()) || !WriteFile(places.shared, QJsonDocument(shared).toJson())) {
        return false;
    }
    Replace(*places.program, file.value(QStringLiteral("program")).toObject(), ProgramKey);
    const QJsonObject reading = file.value(QStringLiteral("reading")).toObject();
    QSettings own_ini(places.reader, QSettings::IniFormat);
    QSettings shared_ini(places.reader_shared, QSettings::IniFormat);
    Replace(own_ini, reading, ReaderKey, places.own);
    Replace(shared_ini, reading, ReaderKey, [&places](const QString& key) { return !places.own(key); });
    return places.program->status() == QSettings::NoError && own_ini.status() == QSettings::NoError && shared_ini.status() == QSettings::NoError;
}

QString LeaveForNextStart(const QString& folder, const QJsonObject& file, const QJsonObject& now) {
    const QString copies = folder + QStringLiteral("/settings-backups/");
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString copy = copies + QStringLiteral("furoshiki-settings-%1.json").arg(stamp);
    for (int n = 2; QFileInfo::exists(copy); ++n) {
        copy = copies + QStringLiteral("furoshiki-settings-%1-%2.json").arg(stamp).arg(n);
    }
    if (!WriteFile(copy, Text(now)) || !WriteFile(Waiting(folder), Text(file))) {
        return {};
    }
    return copy;
}

QString Waiting(const QString& folder) {
    return folder + QStringLiteral("/settings-to-import.json");
}

} // namespace Home::SettingsFile
