// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include "play_settings.h"
#include "reader/desktop/json_file.h"

namespace Home {

namespace {

const QString All = QStringLiteral("all");
const QString Consoles = QStringLiteral("consoles");
const QString Games = QStringLiteral("games");

QString NumberText(double value) {
    // Whole numbers as such ("3", not "3.0"); others as short as they go.
    if (std::fabs(value - std::round(value)) < 1e-9) {
        return QString::number(static_cast<qint64>(std::llround(value)));
    }
    return QString::number(value, 'g', 6);
}

} // namespace

bool PlaySetting::Common() const {
    // A console's own key begins with its console's key and a dot; the common ones are the
    // interface's (picture.*, sound.*, emulation.*).
    // The program's own popup.* (popup_style.h) are common too.
    return key.startsWith(QStringLiteral("picture.")) || key.startsWith(QStringLiteral("sound.")) ||
           key.startsWith(QStringLiteral("emulation.")) || key.startsWith(QStringLiteral("popup."));
}

bool PlaySetting::Hidden() const {
    return key == QStringLiteral("picture.crt") || key == QStringLiteral("picture.screen") || key == QStringLiteral("emulation.speed") ||
           (kind == Text && !key.startsWith(QStringLiteral("anki."))) || kind == Folder;
}

double Stepped(double now, int steps, double step, double low, double high) {
    const double by = step > 0 ? step : 1;
    constexpr double close = 1e-6;
    const double at = now / by;
    return std::clamp(((steps > 0 ? std::floor(at + close) : std::ceil(at - close)) + steps) * by, low, high);
}

QString PlaySetting::Moved(const QString& value, int steps) const {
    switch (kind) {
    case Switch:
        return (steps % 2 != 0) == (value == QStringLiteral("1")) ? QStringLiteral("0") : QStringLiteral("1");
    case Choice: {
        if (choices.isEmpty()) {
            return value;
        }
        const int at = std::max(0, static_cast<int>(choices.indexOf(value)));
        const int n = static_cast<int>(choices.size());
        return choices[((at + steps) % n + n) % n];
    }
    case Number: {
        bool ok = false;
        double now = value.toDouble(&ok);
        if (!ok) {
            now = default_value.toDouble();
        }
        const double next = Stepped(now, steps, step, low, high);
        if (least > 0 && next > low && next < least) {
            return NumberText(steps > 0 ? least : low);
        }
        return NumberText(next);
    }
    default:
        return value;
    }
}

double PlaySetting::Nearest(double typed) const {
    const double inside = std::clamp(typed, low, high);
    if (least <= 0 || inside <= low || inside >= least) {
        return inside;
    }
    return inside - low < least - inside ? low : least;
}

QString PlaySetting::Said(const QString& value) const {
    switch (kind) {
    case Text:
        return !value.isEmpty() ? value : key == QStringLiteral("anki.deck") ? QStringLiteral("Same as Anki setup") : QStringLiteral("None");
    case Switch:
        return value == QStringLiteral("1") ? QStringLiteral("On") : QStringLiteral("Off");
    case Number:
        if (key == QStringLiteral("picture.resolution")) {
            return value + QStringLiteral("×");
        }
        if (key == QStringLiteral("sound.volume") || key == QStringLiteral("ps2.cas_sharpness") ||
            key == QStringLiteral("ps2.shade_brightness") || key == QStringLiteral("ps2.shade_contrast") ||
            key == QStringLiteral("ps2.shade_saturation") || key == QStringLiteral("ps2.shade_gamma") ||
            key == QStringLiteral("switch.fsr_sharpness") || key == QStringLiteral("switch.sample_shading")) {
            return value + QStringLiteral("%");
        }
        if (key == QStringLiteral("nds.gap")) {
            return value.toInt() == 0 ? QStringLiteral("Off") : value + QStringLiteral(" px");
        }
        if (key == QStringLiteral("psvita.loading_delay")) {
            return value + QStringLiteral(" ms");
        }
        // The popup's numbers: the one that leaves its theme as it is, or shows everything, by a word.
        if (key == QStringLiteral("popup.opacity")) {
            return value.toInt() == 0 ? QStringLiteral("Default") : value + QStringLiteral("%");
        }
        if (key == QStringLiteral("popup.radius")) {
            return value.toInt() < 0 ? QStringLiteral("Style default") : value + QStringLiteral(" px");
        }
        if (key == QStringLiteral("popup.compact")) {
            return value.toInt() == 0 ? QStringLiteral("All") : value;
        }
        if (key == QStringLiteral("popup.width")) {
            // One kept from before the smallest width counts as that width (PopupStyle::LookOf).
            return value.toInt() <= 0 ? QStringLiteral("Default") : QStringLiteral("%1 px").arg(std::max(value.toInt(), static_cast<int>(least)));
        }
        return value;
    default: {
        // The name the core gives it first (reader_core_info.setting_choice_labels).
        if (const qsizetype at = choices.indexOf(value); at >= 0 && at < choice_labels.size() && !choice_labels[at].isEmpty()) {
            return choice_labels[at];
        }
        // A choice by its name where it has one, else its own word without the hyphen or
        // underscore it is written with ("yomitan-dark", "top_bottom").
        static const QList<QPair<QString, QString>> names{
            {QStringLiteral("popup.theme/auto"), QStringLiteral("Match theme")},
            {QStringLiteral("popup.theme/console"), QStringLiteral("Console colours")},
            {QStringLiteral("popup.theme/furoshiki"), QStringLiteral("Yuka")},
            {QStringLiteral("popup.theme/yomitan-dark"), QStringLiteral("Serif noir")},
            {QStringLiteral("popup.lookups/where"), QStringLiteral("Count and first seen")},
            {QStringLiteral("popup.glossary/full"), QStringLiteral("Dictionary layout")},
            {QStringLiteral("popup.glossary/compact"), QStringLiteral("Compact")},
            {QStringLiteral("popup.pitch/over"), QStringLiteral("Line over reading")},
            {QStringLiteral("popup.pitch/graph"), QStringLiteral("Graph")},
            {QStringLiteral("popup.pitch/text"), QStringLiteral("Reading with drop")},
            {QStringLiteral("popup.pitch/number"), QStringLiteral("Number")},
            {QStringLiteral("popup.pitch/all"), QStringLiteral("Graph, reading & number")},
            {QStringLiteral("popup.fold/-1"), QStringLiteral("Automatic")},
            {QStringLiteral("popup.fold/0"), QStringLiteral("Never")},
            {QStringLiteral("popup.fold/1"), QStringLiteral("After 1st")},
            {QStringLiteral("popup.fold/2"), QStringLiteral("After 2nd")},
            {QStringLiteral("popup.fold/3"), QStringLiteral("After 3rd")},
            {QStringLiteral("popup.frequency/auto"), QStringLiteral("One combined rank")},
            {QStringLiteral("popup.frequency/lists"), QStringLiteral("Every list")},
            {QStringLiteral("popup.recall/anki"), QStringLiteral("Words in Anki")},
            {QStringLiteral("popup.recall/seen"), QStringLiteral("Previously looked up")},
            {QStringLiteral("popup.audio/button"), QStringLiteral("Speaker button")},
            {QStringLiteral("popup.audio/auto"), QStringLiteral("Auto-play on lookup")},
            {QStringLiteral("popup.audio/off"), QStringLiteral("Off")},
        };
        const QString full = key + QLatin1Char('/') + value;
        for (const auto& [which, name] : names) {
            if (which == full) {
                return name;
            }
        }
        QString said = QString(value).replace(QLatin1Char('_'), QLatin1Char(' '));
        if (key.startsWith(QStringLiteral("popup."))) {
            said.replace(QLatin1Char('-'), QLatin1Char(' '));
        }
        if (!said.isEmpty() && said.at(0).isLower() && said == said.toLower()) {
            said[0] = said.at(0).toUpper();
        }
        return said;
    }
    }
}

QString PlaySetting::Shown(const QString& value) const {
    if (kind == Text && !value.isEmpty()) {
        return value; // a deck's name and tags as they are written
    }
    return Said(value).toUpper();
}

namespace {
struct GroupTable {
    QHash<QString, QString> of;
    QStringList order;
};

const GroupTable& Groups() {
    static const GroupTable table = [] {
        GroupTable out;
        QFile file(QStringLiteral(":/cores/setting_groups.json"));
        if (!file.open(QIODevice::ReadOnly)) {
            return out;
        }
        for (const QJsonValue& group : QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("groups")).toArray()) {
            const QString name = group.toObject().value(QStringLiteral("name")).toString();
            out.order.append(name);
            for (const QJsonValue& key : group.toObject().value(QStringLiteral("keys")).toArray()) {
                out.of.insert(key.toString(), name);
            }
        }
        return out;
    }();
    return table;
}
} // namespace

QString GroupOf(const QString& key) {
    return Groups().of.value(key);
}

const QStringList& GroupOrder() {
    return Groups().order;
}

GroupedSettings Grouped(const QList<PlaySetting>& settings) {
    GroupedSettings out;
    for (const QString& name : GroupOrder()) {
        QList<PlaySetting> inside;
        for (const PlaySetting& setting : settings) {
            if (setting.group == name) {
                inside.append(setting);
            }
        }
        if (!inside.isEmpty()) {
            out.groups.append({name, inside});
        }
    }
    for (const PlaySetting& setting : settings) {
        const bool in_group = std::any_of(out.groups.begin(), out.groups.end(),
                                          [&](const auto& group) { return group.first == setting.group; });
        if (!in_group) {
            out.loose.append(setting);
        }
    }
    return out;
}

const QList<PlaySetting>& AnkiSettings() {
    static const QList<PlaySetting> settings = [] {
        PlaySetting deck;
        deck.key = QStringLiteral("anki.deck");
        deck.label = QStringLiteral("Deck");
        deck.kind = PlaySetting::Text;
        deck.group = GroupOf(deck.key);
        PlaySetting tags = deck;
        tags.key = QStringLiteral("anki.tags");
        tags.label = QStringLiteral("Extra tags");
        PlaySetting scenes;
        scenes.key = QStringLiteral("anki.scenes");
        scenes.label = QStringLiteral("Scene links");
        scenes.kind = PlaySetting::Switch;
        scenes.default_value = QStringLiteral("1");
        scenes.group = GroupOf(scenes.key);
        return QList<PlaySetting>{deck, tags, scenes};
    }();
    return settings;
}

QString CommonLabel(const QString& key) {
    static const QList<QPair<QString, QString>> labels{
        {QStringLiteral("picture.resolution"), QStringLiteral("Internal resolution")},
        {QStringLiteral("picture.renderer"), QStringLiteral("Renderer")},
        {QStringLiteral("picture.aspect"), QStringLiteral("Aspect ratio")},
        {QStringLiteral("picture.vsync"), QStringLiteral("Vertical sync")},
        {QStringLiteral("picture.frame_limit"), QStringLiteral("Limit frame rate")},
        {QStringLiteral("sound.volume"), QStringLiteral("Volume")},
    };
    for (const auto& [name, label] : labels) {
        if (name == key) {
            return label;
        }
    }
    return key;
}

PlaySettings::PlaySettings(QString file_) : file(std::move(file_)) {
    found = ReadFile();
}

PlaySettings::Found PlaySettings::ReadFile() {
    root = QJsonObject();
    if (file.isEmpty() || !QFileInfo::exists(file)) {
        return Found::Missing;
    }
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly)) {
        return Found::Unreadable;
    }
    const QByteArray text = in.readAll();
    if (in.error() != QFileDevice::NoError) {
        return Found::Unreadable;
    }
    if (text.trimmed().isEmpty()) {
        return Found::Missing;
    }
    const QJsonDocument document = QJsonDocument::fromJson(text);
    if (!document.isObject()) {
        return Found::Damaged;
    }
    root = document.object();
    return Found::Read;
}

void PlaySettings::Make(const Change& change) {
    Apply(change);
    if (found == Found::Unreadable) {
        unsaved.append(change);
    }
}

QList<QPair<QString, QString>> PlaySettings::GamesKept() const {
    QList<QPair<QString, QString>> out;
    const QJsonObject games = root.value(Games).toObject();
    for (auto console = games.begin(); console != games.end(); ++console) {
        for (const QString& game : console.value().toObject().keys()) {
            out.append({console.key(), game});
        }
    }
    return out;
}

QList<QPair<QString, QString>> PlaySettings::LayersWith(const QString& key) const {
    QList<QPair<QString, QString>> out;
    if (root.value(All).toObject().value(key).isString()) {
        out.append({QString(), QString()});
    }
    const QJsonObject consoles = root.value(Consoles).toObject();
    for (auto it = consoles.begin(); it != consoles.end(); ++it) {
        if (it.value().toObject().value(key).isString()) {
            out.append({it.key(), QString()});
        }
    }
    const QJsonObject games = root.value(Games).toObject();
    for (auto console = games.begin(); console != games.end(); ++console) {
        const QJsonObject of = console.value().toObject();
        for (auto game = of.begin(); game != of.end(); ++game) {
            if (game.value().toObject().value(key).isString()) {
                out.append({console.key(), game.key()});
            }
        }
    }
    return out;
}

QJsonObject PlaySettings::LayerOf(const QString& console, const QString& game) const {
    if (console.isEmpty()) {
        return root.value(All).toObject();
    }
    if (game.isEmpty()) {
        return root.value(Consoles).toObject().value(console).toObject();
    }
    return root.value(Games).toObject().value(console).toObject().value(game).toObject();
}

PlaySettings::Resolved PlaySettings::Value(const PlaySetting& setting, const QString& console,
                                           const QString& game) const {
    if (!game.isEmpty()) {
        const QJsonValue value = LayerOf(console, game).value(setting.key);
        if (value.isString()) {
            return {value.toString(), Layer::Game};
        }
    }
    if (!console.isEmpty()) {
        const QJsonValue value = LayerOf(console, {}).value(setting.key);
        if (value.isString()) {
            return {value.toString(), Layer::Console};
        }
    }
    if (setting.Common()) {
        const QJsonValue value = LayerOf({}, {}).value(setting.key);
        if (value.isString()) {
            return {value.toString(), Layer::All};
        }
    }
    return {setting.default_value, Layer::Default};
}

bool PlaySettings::IsSet(const QString& key, const QString& console, const QString& game) const {
    return LayerOf(console, game).value(key).isString();
}

void PlaySettings::Set(const QString& key, const QString& value, const QString& console, const QString& game) {
    Make(Change{Change::Kind::Set, key, value, console, game, {}});
}

void PlaySettings::Apply(const Change& change) {
    if (change.kind == Change::Kind::OldAppsRead) {
        root.insert(QStringLiteral("old_apps_read"), true);
        root.insert(QStringLiteral("format"), 1);
        return;
    }
    if (change.kind == Change::Kind::Folders) {
        QJsonObject all = root.value(QStringLiteral("folders")).toObject();
        if (change.folders.isEmpty()) {
            all.remove(change.console);
        } else {
            all.insert(change.console, QJsonArray::fromStringList(change.folders));
        }
        root.insert(QStringLiteral("folders"), all);
        return;
    }
    const QString& key = change.key;
    const QString& value = change.value;
    const QString& console = change.console;
    const QString& game = change.game;
    QJsonObject layer = LayerOf(console, game);
    if (value.isEmpty()) {
        layer.remove(key);
    } else {
        layer.insert(key, value);
    }
    if (console.isEmpty()) {
        root.insert(All, layer);
    } else if (game.isEmpty()) {
        QJsonObject consoles = root.value(Consoles).toObject();
        consoles.insert(console, layer);
        root.insert(Consoles, consoles);
    } else {
        QJsonObject games = root.value(Games).toObject();
        QJsonObject of_console = games.value(console).toObject();
        of_console.insert(game, layer);
        games.insert(console, of_console);
        root.insert(Games, games);
    }
    root.insert(QStringLiteral("format"), 1);
}

QList<QPair<QString, QString>> PlaySettings::ValuesFor(const PlayConsole& console, const QString& game) const {
    QList<QPair<QString, QString>> out;
    for (const PlaySetting& setting : console.settings) {
        // The reader's own (the CRT picture) are handed over by the reader itself.
        // The popup's (popup_style.h) are the program's: no core is handed them.
        if (setting.key == QStringLiteral("picture.crt") || setting.key == QStringLiteral("emulation.speed") ||
            setting.key.startsWith(QStringLiteral("popup.")) || setting.key.startsWith(QStringLiteral("anki."))) {
            continue;
        }
        const Resolved resolved = Value(setting, console.key, game);
        if (!resolved.value.isEmpty()) {
            out.append({setting.key, resolved.value});
        }
    }
    return out;
}

QStringList PlaySettings::Folders(const QString& console) const {
    QStringList out;
    for (const QJsonValue& value : root.value(QStringLiteral("folders")).toObject().value(console).toArray()) {
        if (!value.toString().isEmpty()) {
            out.append(value.toString());
        }
    }
    return out;
}

void PlaySettings::SetFolders(const QString& console, const QStringList& folders) {
    Make(Change{Change::Kind::Folders, {}, {}, console, {}, folders});
}

bool PlaySettings::HasGame(const QString& console, const QString& game) const {
    return !game.isEmpty() && !LayerOf(console, game).isEmpty();
}

bool PlaySettings::OldAppsRead() const {
    return root.value(QStringLiteral("old_apps_read")).toBool();
}

void PlaySettings::SetOldAppsRead() {
    Make(Change{Change::Kind::OldAppsRead, {}, {}, {}, {}, {}});
}

bool PlaySettings::Save() {
    const bool written = Write();
    if (saved) {
        saved(written);
    }
    return written;
}

bool PlaySettings::Write() {
    if (file.isEmpty()) {
        return false;
    }
    if (found == Found::Unreadable) {
        // Read again: what the file holds is the base, the changes made meanwhile go on top.
        const QJsonObject shown = root;
        const Found now = ReadFile();
        if (now == Found::Unreadable) {
            root = shown;
            return false;
        }
        for (const Change& change : unsaved) {
            Apply(change);
        }
        unsaved.clear();
        found = now;
    }
    if (found == Found::Damaged) {
        // Kept for recovery before it is replaced. An earlier copy is not written over.
        QString copy = file + QStringLiteral(".damaged");
        for (int n = 2; QFileInfo::exists(copy); ++n) {
            copy = file + QStringLiteral(".damaged-%1").arg(n);
        }
        if (!QFile::copy(file, copy)) {
            return false;
        }
        found = Found::Read;
    }
    if (!JsonFile::Write(file, root)) {
        return false;
    }
    found = Found::Read;
    return true;
}

} // namespace Home
