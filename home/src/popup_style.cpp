// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include "popup_style.h"
#include "popup_custom.h"
#include "popup_design.h"
#include "reader/desktop/settings.h"

namespace Home::PopupStyle {

namespace {

/// The reader's keys and the program's.
struct Pair {
    const char* reader;
    const char* program;
};
constexpr Pair Keys[] = {
    {"reader_popup_theme", "popup.theme"},
    {"reader_popup_mark_unknown", "popup.mark_unknown"},
    {"reader_popup_lookups", "popup.lookups"},
    {"reader_popup_css", "popup.design"},
    {"reader_popup_opacity", "popup.opacity"},
    {"reader_popup_radius", "popup.radius"},
    {"reader_popup_compact", "popup.compact"},
    {"reader_popup_hide_tags", "popup.hide_tags"},
    {"reader_popup_portrait", "popup.portrait"},
    {"reader_popup_glossary", "popup.glossary"},
    {"reader_popup_pitch", "popup.pitch"},
    {"reader_popup_fold", "popup.fold"},
    {"reader_popup_frequency", "popup.frequency"},
    {"reader_popup_recall", "popup.recall"},
    {"reader_popup_audio", "popup.audio"},
    {"reader_word_audio_sources", "popup.audio_sources"},
    {"reader_scan_replacements", "popup.replacements"},
    {"reader_popup_width", "popup.width"},
    {"reader_popup_scale", "popup.scale"},
};

constexpr int LeastWidth = 280; ///< The narrowest popup that lays out, on the page's scale

QString ProgramKey(const QString& reader_key) {
    for (const Pair& pair : Keys) {
        if (reader_key == QLatin1String(pair.reader)) {
            return QString::fromLatin1(pair.program);
        }
    }
    return {};
}

PlaySetting SettingOf(const QString& folder, const QString& key) {
    for (const PlaySetting& setting : Settings(folder)) {
        if (setting.key == key) {
            return setting;
        }
    }
    return {};
}

} // namespace

QJsonObject LookOf(const std::function<QString(const QString&)>& value) {
    const auto text = [&](const char* key) { return value ? value(QString::fromLatin1(key)) : QString(); };
    const QString portrait = text("reader_popup_portrait");
    const QString hide = text("reader_popup_hide_tags");
    const QString glossary = text("reader_popup_glossary");
    const QString pitch = text("reader_popup_pitch");
    bool has_width = false;
    const int width = text("reader_popup_width").toInt(&has_width);
    bool has_radius = false;
    const int radius = text("reader_popup_radius").toInt(&has_radius);
    bool has_opacity = false;
    const int opacity = text("reader_popup_opacity").toInt(&has_opacity);
    bool has_compact = false;
    const int compact = text("reader_popup_compact").toInt(&has_compact);
    bool has_fold = false;
    const int fold = text("reader_popup_fold").toInt(&has_fold);
    const QString recall = text("reader_popup_recall");
    const QString audio = text("reader_popup_audio");
    // Unset values take ReaderSettings::PopupOpacity and PopupRadius defaults: 80% and 12 px.
    return QJsonObject{{QStringLiteral("opacity"), has_opacity ? std::clamp(opacity, 0, 100) : 80},
                       {QStringLiteral("radius"), has_radius ? std::clamp(radius, -1, 28) : 12},
                       {QStringLiteral("compact"), has_compact ? std::clamp(compact, 0, 9) : 0},
                       {QStringLiteral("hideTags"), hide == QStringLiteral("true") || hide == QStringLiteral("1")},
                       {QStringLiteral("portrait"), portrait == QStringLiteral("large") || portrait == QStringLiteral("off")
                                                        ? portrait : QStringLiteral("small")},
                       {QStringLiteral("glossary"), glossary == QStringLiteral("compact") ? glossary : QStringLiteral("full")},
                       {QStringLiteral("pitch"), QStringList{QStringLiteral("graph"), QStringLiteral("text"), QStringLiteral("number"),
                                                             QStringLiteral("all"), QStringLiteral("off")}.contains(pitch)
                                                     ? pitch : QStringLiteral("over")},
                       {QStringLiteral("width"), (!has_width || width <= 0) ? 0 : std::clamp(width, LeastWidth, 1000)},
                       {QStringLiteral("fold"), has_fold ? std::clamp(fold, -1, 9) : -1},
                       {QStringLiteral("frequency"), text("reader_popup_frequency") == QStringLiteral("lists")
                                                         ? QStringLiteral("lists") : QStringLiteral("auto")},
                       {QStringLiteral("recall"), recall == QStringLiteral("anki") || recall == QStringLiteral("seen")
                                                      ? recall : QStringLiteral("off")},
                       {QStringLiteral("audio"), audio == QStringLiteral("auto") || audio == QStringLiteral("off")
                                                     ? audio : QStringLiteral("button")}};
}

QString Folder(const QString& program_folder) {
    const QString folder = program_folder + QStringLiteral("/popup-styles");
    QDir().mkpath(folder);
    return folder;
}

Layer PageLayer(const PlaySettings& play, const QString& folder, const QString& console, const QString& game) {
    if (!console.isEmpty() && !game.isEmpty() && HasOwn(play, folder, {console, game})) {
        return {console, game};
    }
    if (!console.isEmpty() && HasOwn(play, folder, {console, {}})) {
        return {console, {}};
    }
    return {};
}

bool HasOwn(const PlaySettings& play, const QString& folder, const Layer& layer) {
    const QList<PlaySetting> settings = Settings(folder);
    return std::any_of(settings.cbegin(), settings.cend(),
                       [&](const PlaySetting& setting) { return play.IsSet(setting.key, layer.console, layer.game); });
}

namespace {

/// How a design's file says whose changes it has (PopupDesign::Design::place).
QString PlaceOf(const Layer& layer) {
    return layer.console.isEmpty() ? QStringLiteral("all")
           : layer.game.isEmpty() ? layer.console
                                  : layer.console + QLatin1Char('/') + layer.game;
}

/// The layer's own place, then those it takes from.
QStringList PlacesFrom(const Layer& layer) {
    QStringList out{PlaceOf(layer)};
    if (!layer.game.isEmpty()) {
        out.append(layer.console);
    }
    if (!layer.console.isEmpty()) {
        out.append(QStringLiteral("all"));
    }
    return out;
}

const PopupDesign::Design* DesignAt(const QList<PopupDesign::Design>& designs, const QString& base, const QStringList& places) {
    for (const QString& place : places) {
        for (const PopupDesign::Design& one : designs) {
            if (one.base == base && one.place == place) {
                return &one;
            }
        }
    }
    return nullptr;
}

/// The popup's style and the design over it that apply on a layer.
struct Applied {
    QString theme; ///< popup.theme's value
    QString style; ///< The style it stands for
    std::optional<PopupDesign::Design> design;
};
Applied AppliedOn(const PlaySettings& play, const QList<PopupDesign::Design>& designs, const QString& folder, const Layer& layer) {
    Applied out;
    out.theme = play.Value(SettingOf(folder, QStringLiteral("popup.theme")), layer.console, layer.game).value;
    out.style = ReaderApp::ReaderSettings::ResolvePopupTheme(out.theme);
    const QString name = play.Value(SettingOf(folder, QStringLiteral("popup.design")), layer.console, layer.game).value;
    for (const PopupDesign::Design& one : designs) {
        if (one.name == name && one.base == out.style) {
            out.design = one;
        }
    }
    return out;
}

/// The layer's own design to be changed, over the style that applies there.
PopupDesign::Design OwnDesign(const PlaySettings& play, const QString& folder, const Layer& layer) {
    const QList<PopupDesign::Design> designs = PopupDesign::InFolder(folder);
    const Applied applied = AppliedOn(play, designs, folder, layer);
    const QString place = PlaceOf(layer);
    const bool named = applied.design && applied.design->place.isEmpty();
    if (applied.design && (applied.design->place == place ||
                           (named && play.Raw(QStringLiteral("popup.design"), layer.console, layer.game) == applied.design->name))) {
        return *applied.design; // its own, or a design with a name of its own that was chosen for this layer
    }
    PopupDesign::Design own = applied.design.value_or(PopupDesign::Design{});
    const PopupDesign::Design* before = DesignAt(designs, applied.style, {place});
    own.name = before ? before->name : PopupDesign::FreeName(folder, applied.style);
    own.base = applied.style;
    own.place = place;
    return own;
}

bool Keep(PlaySettings& play, const QString& folder, const Layer& layer, const PopupDesign::Design& design) {
    const QString theme = play.Value(SettingOf(folder, QStringLiteral("popup.theme")), layer.console, layer.game).value;
    if (!PopupDesign::Save(folder, design)) {
        return false;
    }
    // Both in this layer: a change of style in the next one does not take the changes with it.
    play.Set(QStringLiteral("popup.theme"), theme, layer.console, layer.game);
    play.Set(QStringLiteral("popup.design"), design.name, layer.console, layer.game);
    return true;
}

} // namespace

void ClearOwn(PlaySettings& play, const QString& folder, const Layer& layer) {
    for (const PlaySetting& setting : Settings(folder)) {
        play.Clear(setting.key, layer.console, layer.game);
    }
    for (const PopupDesign::Design& one : PopupDesign::InFolder(folder)) {
        if (one.place == PlaceOf(layer)) {
            PopupDesign::Remove(folder, one.name);
        }
    }
}

Choices ChoicesOn(const PlaySettings& play, const QString& folder, const Layer& layer) {
    const QList<PopupDesign::Design> designs = PopupDesign::InFolder(folder);
    const Applied applied = AppliedOn(play, designs, folder, layer);
    const QStringList places = PlacesFrom(layer);
    const PlaySetting theme = SettingOf(folder, QStringLiteral("popup.theme"));
    Choices out;
    for (const QString& value : theme.choices) {
        const QString style = ReaderApp::ReaderSettings::ResolvePopupTheme(value);
        const PopupDesign::Design* own = DesignAt(designs, style, places);
        const bool in_use = value == applied.theme;
        const bool changed = own && !own->Empty();
        if (in_use) {
            out.now = static_cast<int>(out.all.size());
        }
        out.all.append({value, own ? own->name : QString(), theme.Said(value) + (changed ? QStringLiteral(" · custom") : QString())});
        if (style != value) {
            continue; // "Match theme": the designs stand by their style's own name
        }
        for (const PopupDesign::Design& one : designs) {
            if (one.base != style || !one.place.isEmpty()) {
                continue;
            }
            QString name = PopupDesign::Shown(one.name, style);
            for (int n = 2; std::any_of(out.all.cbegin(), out.all.cend(), [&](const Choice& c) { return c.name == name; }); ++n) {
                name = PopupDesign::Shown(one.name, style) + QStringLiteral(" %1").arg(n);
            }
            if (in_use && applied.design && applied.design->name == one.name) {
                out.now = static_cast<int>(out.all.size());
            }
            out.all.append({value, one.name, name});
        }
    }
    return out;
}

void Choose(PlaySettings& play, const Choice& choice, const Layer& layer) {
    play.Set(QStringLiteral("popup.theme"), choice.theme, layer.console, layer.game);
    play.Set(QStringLiteral("popup.design"), choice.design.isEmpty() ? QStringLiteral("none") : choice.design, layer.console, layer.game);
}

InUse InUseOn(const PlaySettings& play, const QString& folder, const Layer& layer) {
    const Applied applied = AppliedOn(play, PopupDesign::InFolder(folder), folder, layer);
    return {applied.style, applied.design ? applied.design->values : QJsonObject()};
}

bool SetCustom(PlaySettings& play, const QString& folder, const Layer& layer, const QString& key, const QString& value) {
    PopupDesign::Design design = OwnDesign(play, folder, layer);
    if (value.isEmpty()) {
        design.values.remove(key);
    } else {
        design.values.insert(key, value);
    }
    if (key == PopupCustom::Ground && !PopupCustom::TextFits(design.values, PopupCustom::OwnOf(PopupCustom::StyleSheet()(design.base)))) {
        design.values.remove(PopupCustom::Text);
    }
    return Keep(play, folder, layer, design);
}

bool ResetCustom(PlaySettings& play, const QString& folder, const Layer& layer) {
    PopupDesign::Design design = OwnDesign(play, folder, layer);
    PopupCustom::Clear(design.values);
    if (design.Empty() && (design.place.isEmpty() || design.place == QStringLiteral("all"))) {
        PopupDesign::Remove(folder, design.name);
        play.Set(QStringLiteral("popup.design"), QStringLiteral("none"), layer.console, layer.game);
        return true;
    }
    // An empty one stays for a console or a game: all consoles' changes do not show there.
    return Keep(play, folder, layer, design);
}

QString Resolved(const PlaySettings& play, const QString& key, const Layer& layer) {
    if (!layer.game.isEmpty() && play.IsSet(key, layer.console, layer.game)) {
        return play.Raw(key, layer.console, layer.game);
    }
    if (!layer.console.isEmpty() && play.IsSet(key, layer.console)) {
        return play.Raw(key, layer.console);
    }
    return play.Raw(key);
}

int TallOf(const QJsonObject& size, int window, bool fit_entry, int percent) {
    const auto whole = [&](const char* key, double otherwise) {
        return static_cast<int>(std::ceil(size.value(QLatin1String(key)).toDouble(otherwise)));
    };
    const int content = whole("height", 0), entry = whole("fit", content), need = whole("need", 0);
    return fit_entry ? std::min(entry, window * ReaderApp::ReaderSettings::PopupFitLimitPercent / 100)
                                    : std::min(content, std::max(need, window * percent / 100));
}

int CarryOver(PlaySettings& play) {
    const QString key = QStringLiteral("popup.theme");
    int moved = 0;
    for (const auto& [console, game] : play.LayersWith(key)) {
        const QString kept = play.Raw(key, console, game);
        if (const QString now = ReaderApp::ReaderSettings::CurrentPopupTheme(kept); now != kept) {
            play.Set(key, now, console, game);
            ++moved;
        }
    }
    return moved;
}

QList<PlaySetting> Settings(const QString& folder) {
    PlaySetting theme;
    theme.key = QStringLiteral("popup.theme");
    theme.label = QStringLiteral("Style");
    theme.kind = PlaySetting::Choice;
    // "auto" matches the current shelf theme (ReaderSettings::PopupThemeOfShelf).
    theme.default_value = QStringLiteral("kon");
    theme.choices = {QStringLiteral("auto"), QStringLiteral("console")};
    theme.choices += ReaderApp::ReaderSettings::PopupThemes();
    PlaySetting mark;
    mark.key = QStringLiteral("popup.mark_unknown");
    mark.label = QStringLiteral("Highlight words not in Anki");
    mark.kind = PlaySetting::Switch;
    mark.default_value = QStringLiteral("1");
    PlaySetting lookups;
    lookups.key = QStringLiteral("popup.lookups");
    lookups.label = QStringLiteral("Lookup count");
    lookups.kind = PlaySetting::Choice;
    lookups.default_value = QStringLiteral("count");
    lookups.choices = {QStringLiteral("count"), QStringLiteral("where"), QStringLiteral("off")};
    // The design over the look (popup_design.h): "none", the look as it is, or one of the designs.
    PlaySetting design;
    design.key = QStringLiteral("popup.design");
    design.label = QStringLiteral("Design");
    design.kind = PlaySetting::Choice;
    design.default_value = QStringLiteral("none");
    design.choices = {QStringLiteral("none")};
    for (const PopupDesign::Design& one : PopupDesign::InFolder(folder)) {
        design.choices.append(one.name);
    }
    // The look's own settings (shared/popup/README.md, "look"): 0 and -1 leave a look as it is.
    const auto number = [](const char* key, const char* label, double low, double high, double step, const char* otherwise) {
        PlaySetting setting;
        setting.key = QString::fromLatin1(key);
        setting.label = QString::fromLatin1(label);
        setting.kind = PlaySetting::Number;
        setting.low = low;
        setting.high = high;
        setting.step = step;
        setting.default_value = QString::fromLatin1(otherwise);
        return setting;
    };
    PlaySetting width = number("popup.width", "Maximum width", 0, 1000, 20, "0");
    width.least = LeastWidth;
    PlaySetting hide;
    hide.key = QStringLiteral("popup.hide_tags");
    hide.label = QStringLiteral("Hide grammar tags");
    hide.kind = PlaySetting::Switch;
    hide.default_value = QStringLiteral("0");
    PlaySetting portrait;
    portrait.key = QStringLiteral("popup.portrait");
    portrait.label = QStringLiteral("Character portraits");
    portrait.kind = PlaySetting::Choice;
    portrait.default_value = QStringLiteral("small");
    portrait.choices = {QStringLiteral("small"), QStringLiteral("large"), QStringLiteral("off")};
    // How a word's definitions are laid out: as its dictionary sets them (Yomitan's way, with the
    // dictionary's own styles and pictures), or compact (each sense's glosses on a line).
    PlaySetting glossary;
    glossary.key = QStringLiteral("popup.glossary");
    glossary.label = QStringLiteral("Definition layout");
    glossary.kind = PlaySetting::Choice;
    glossary.default_value = QStringLiteral("full");
    glossary.choices = {QStringLiteral("full"), QStringLiteral("compact")};
    PlaySetting pitch;
    pitch.key = QStringLiteral("popup.pitch");
    pitch.label = QStringLiteral("Pitch accent");
    pitch.kind = PlaySetting::Choice;
    pitch.default_value = QStringLiteral("over");
    pitch.choices = {QStringLiteral("over"), QStringLiteral("graph"), QStringLiteral("text"), QStringLiteral("number"), QStringLiteral("all"),
                     QStringLiteral("off")};
    // With many dictionaries: how many of a word's are open at first, the rest a line each.
    PlaySetting fold;
    fold.key = QStringLiteral("popup.fold");
    fold.label = QStringLiteral("Collapse dictionaries");
    fold.kind = PlaySetting::Choice;
    fold.default_value = QStringLiteral("-1");
    fold.choices = {QStringLiteral("-1"), QStringLiteral("0"), QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3")};
    PlaySetting frequency;
    frequency.key = QStringLiteral("popup.frequency");
    frequency.label = QStringLiteral("Frequency");
    frequency.kind = PlaySetting::Choice;
    frequency.default_value = QStringLiteral("auto");
    frequency.choices = {QStringLiteral("auto"), QStringLiteral("lists")};
    PlaySetting recall;
    recall.key = QStringLiteral("popup.recall");
    recall.label = QStringLiteral("Hide meanings");
    recall.kind = PlaySetting::Choice;
    recall.default_value = QStringLiteral("off");
    recall.choices = {QStringLiteral("off"), QStringLiteral("anki"), QStringLiteral("seen")};
    PlaySetting audio;
    audio.key = QStringLiteral("popup.audio");
    audio.label = QStringLiteral("Word audio");
    audio.kind = PlaySetting::Choice;
    audio.default_value = QStringLiteral("button");
    audio.choices = {QStringLiteral("button"), QStringLiteral("auto"), QStringLiteral("off")};
    // A line a source, tried in order: "jpod", or an address with {term} and {reading}.
    PlaySetting sources;
    sources.key = QStringLiteral("popup.audio_sources");
    sources.label = QStringLiteral("Audio sources");
    sources.kind = PlaySetting::Text;
    // A line a rule, "pattern => replacement", made before a lookup (ReaderApp::ScanText).
    PlaySetting replacements;
    replacements.key = QStringLiteral("popup.replacements");
    replacements.label = QStringLiteral("Text replacements");
    replacements.kind = PlaySetting::Text;
    // The design right after the look it is made over.
    return {theme,
            design,
            mark,
            lookups,
            number("popup.opacity", "Opacity", 0, 100, 5, "80"),
            number("popup.radius", "Corners", -1, 28, 1, "12"),
            width,
            // A console's or a game's own; all consoles' is the reader's (ReaderSettings::PopupScale).
            number("popup.scale", "Popup text size", 60, 200, 5, "100"),
            glossary,
            number("popup.compact", "Meanings before \"more\"", 0, 9, 1, "0"),
            fold,
            frequency,
            pitch,
            hide,
            portrait,
            recall,
            audio,
            sources,
            replacements};
}

std::optional<QString> Layered(const PlaySettings& play, const QString& folder, const QString& reader_key,
                               const QString& console, const QString& game) {
    const QString key = ProgramKey(reader_key);
    if (key.isEmpty()) {
        return std::nullopt;
    }
    const PlaySettings::Resolved resolved = play.Value(SettingOf(folder, key), console, game);
    if (key == QStringLiteral("popup.design")) {
        // Compile the active design's CSS when its base matches the resolved theme; otherwise return
        // an empty string. Legacy custom CSS files are ignored in favor of structured designs, and
        // reader-level CSS settings are never used here.
        const QString theme = ReaderApp::ReaderSettings::ResolvePopupTheme(
            play.Value(SettingOf(folder, QStringLiteral("popup.theme")), console, game).value);
        const auto chosen = PopupDesign::Load(folder, resolved.value);
        return chosen && chosen->base == theme ? PopupDesign::Css(*chosen) : QString();
    }
    if (resolved.from == PlaySettings::Layer::Default) {
        return std::nullopt; // no layer has it: the reader's own setting counts
    }
    if (key == QStringLiteral("popup.mark_unknown") || key == QStringLiteral("popup.hide_tags")) {
        return resolved.value == QStringLiteral("1") ? QStringLiteral("true") : QStringLiteral("false");
    }
    if (SettingOf(folder, key).kind == PlaySetting::Number) {
        return QString::number(static_cast<int>(resolved.value.toDouble())); // "70", not "70.0"
    }
    return resolved.value;
}

QJsonObject Export(const PlaySettings& play, const QString& folder, const QString& console, const QString& game,
                   const std::function<QString(const QString&)>& fallback) {
    const auto value = [&](const char* reader_key) {
        const QString key = QString::fromLatin1(reader_key);
        if (const auto layered = Layered(play, folder, key, console, game)) {
            return *layered;
        }
        return fallback ? fallback(key) : QString();
    };
    const QString mark = value("reader_popup_mark_unknown");
    // The design in use there, whole, for a Furoshiki to take as a design; its stylesheet as "css"
    // for an app that draws it that way (the Android apps).
    QJsonObject design;
    if (const auto chosen = PopupDesign::Load(folder, play.Value(SettingOf(folder, QStringLiteral("popup.design")), console, game).value)) {
        design = PopupDesign::ToJson(*chosen);
    }
    return QJsonObject{{QStringLiteral("format"), 1},
                       {QStringLiteral("design"), design},
                       {QStringLiteral("kind"), QStringLiteral("reader-popup-style")},
                       {QStringLiteral("theme"), value("reader_popup_theme")},
                       {QStringLiteral("markUnknown"), mark != QStringLiteral("false") && mark != QStringLiteral("0")},
                       {QStringLiteral("lookups"), value("reader_popup_lookups")},
                       {QStringLiteral("css"), value("reader_popup_css")},
                       // Since the looks' own settings: a reader from before them passes these by.
                       {QStringLiteral("look"), LookOf([&](const QString& key) { return value(key.toLatin1().constData()); })}};
}

QString Import(const QJsonObject& style, PlaySettings& play, const QString& folder, const QString& name,
               const QString& console, const QString& game) {
    if (style.value(QStringLiteral("kind")).toString() != QStringLiteral("reader-popup-style") ||
        style.value(QStringLiteral("format")).toInt() != 1) {
        return QStringLiteral("Not a popup style file");
    }
    const QString theme = ReaderApp::ReaderSettings::CurrentPopupTheme(style.value(QStringLiteral("theme")).toString());
    if (!theme.isEmpty() && SettingOf(folder, QStringLiteral("popup.theme")).choices.contains(theme)) {
        play.Set(QStringLiteral("popup.theme"), theme, console, game);
    }
    if (style.contains(QStringLiteral("markUnknown"))) {
        play.Set(QStringLiteral("popup.mark_unknown"),
                 style.value(QStringLiteral("markUnknown")).toBool() ? QStringLiteral("1") : QStringLiteral("0"), console,
                 game);
    }
    const QString lookups = style.value(QStringLiteral("lookups")).toString();
    if (SettingOf(folder, QStringLiteral("popup.lookups")).choices.contains(lookups)) {
        play.Set(QStringLiteral("popup.lookups"), lookups, console, game);
    }
    if (const QJsonObject look = style.value(QStringLiteral("look")).toObject(); !look.isEmpty()) {
        const auto whole = [&](const char* name, const char* key, int low, int high) {
            if (look.contains(QLatin1String(name))) {
                play.Set(QString::fromLatin1(key), QString::number(std::clamp(look.value(QLatin1String(name)).toInt(), low, high)),
                         console, game);
            }
        };
        whole("opacity", "popup.opacity", 0, 100);
        whole("radius", "popup.radius", -1, 28);
        whole("compact", "popup.compact", 0, 9);
        whole("width", "popup.width", 0, 1000);
        for (const char* name : {"glossary", "pitch"}) {
            const QString chosen = look.value(QLatin1String(name)).toString();
            const QString key = QStringLiteral("popup.") + QLatin1String(name);
            if (SettingOf(folder, key).choices.contains(chosen)) {
                play.Set(key, chosen, console, game);
            }
        }
        if (look.contains(QStringLiteral("hideTags"))) {
            play.Set(QStringLiteral("popup.hide_tags"), look.value(QStringLiteral("hideTags")).toBool() ? QStringLiteral("1") : QStringLiteral("0"),
                     console, game);
        }
        const QString portrait = look.value(QStringLiteral("portrait")).toString();
        if (SettingOf(folder, QStringLiteral("popup.portrait")).choices.contains(portrait)) {
            play.Set(QStringLiteral("popup.portrait"), portrait, console, game);
        }
    }
    // Its design, as a design of this folder (a file's CSS alone is no longer taken: designs took
    // its place).
    if (const QJsonObject json = style.value(QStringLiteral("design")).toObject(); !json.isEmpty()) {
        PopupDesign::Design design = PopupDesign::FromJson(json);
        design.place.clear(); // one of its own beside the styles, whoever's it was where it came from
        if (design.base.isEmpty()) {
            design.base = style.value(QStringLiteral("theme")).toString();
        }
        design.name = PopupDesign::ImportName(folder, design, name);
        if (!QFileInfo::exists(folder + QLatin1Char('/') + design.name + QStringLiteral(".json")) && !PopupDesign::Save(folder, design)) {
            return QStringLiteral("Couldn't save design to %1").arg(folder);
        }
        play.Set(QStringLiteral("popup.design"), design.name, console, game);
    } else {
        play.Set(QStringLiteral("popup.design"), QStringLiteral("none"), console, game);
    }
    return play.Save() ? QString() : QStringLiteral("Couldn't save settings to %1").arg(play.File());
}

} // namespace Home::PopupStyle
