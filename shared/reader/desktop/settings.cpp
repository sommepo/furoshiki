// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QRandomGenerator>
#include <QSettings>
#include <QSysInfo>
#include "reader/desktop/card_builder.h"
#include "reader/desktop/settings.h"
#include "reader/desktop/stats.h"
#include "reader/core/console.h"

namespace ReaderApp {

const QString ReaderSettings::KeyScreenText = QStringLiteral("reader_screen_text");
const QString ReaderSettings::KeyScreenTextOutline = QStringLiteral("reader_screen_text_outline");
const QString ReaderSettings::KeyTouchPlay = QStringLiteral("reader_touch_play");
const QString ReaderSettings::KeyWordMark = QStringLiteral("reader_word_mark");
const QString ReaderSettings::KeyWordMarkColour = QStringLiteral("reader_word_mark_colour");
const QString ReaderSettings::KeyBacklogFont = QStringLiteral("reader_backlog_font");
const QString ReaderSettings::KeyCardCorner = QStringLiteral("reader_card_corner");
const QString ReaderSettings::KeyPopupStaysOnce = QStringLiteral("reader_popup_stays_once");
const QString ReaderSettings::KeyCardCornerMoved = QStringLiteral("reader_card_corner_top_right");
const QString ReaderSettings::KeyPopupScale = QStringLiteral("reader_popup_scale");
const QString ReaderSettings::KeyPopupHeight = QStringLiteral("reader_popup_height");
const QString ReaderSettings::KeyPopupFit = QStringLiteral("reader_popup_fit");
const QString ReaderSettings::KeyPopupAutoHide = QStringLiteral("reader_popup_autohide");
const QString ReaderSettings::KeyPopupHideOnExit = QStringLiteral("reader_popup_hide_on_exit");
const QString ReaderSettings::KeyPopupMarkUnknown = QStringLiteral("reader_popup_mark_unknown");
const QString ReaderSettings::KeyPopupLookups = QStringLiteral("reader_popup_lookups");
const QString ReaderSettings::KeyPopupTheme = QStringLiteral("reader_popup_theme");
const QString ReaderSettings::KeyDictionaryKinds = QStringLiteral("reader_dictionary_kinds");
const QString ReaderSettings::KeyDictionaryCategories = QStringLiteral("reader_dictionary_categories");
const QString ReaderSettings::KeyPopupCss = QStringLiteral("reader_popup_css");
const QString ReaderSettings::KeyPopupOpacity = QStringLiteral("reader_popup_opacity");
const QString ReaderSettings::KeyPopupRadius = QStringLiteral("reader_popup_radius");
const QString ReaderSettings::KeyPopupCompact = QStringLiteral("reader_popup_compact");
const QString ReaderSettings::KeyPopupHideTags = QStringLiteral("reader_popup_hide_tags");
const QString ReaderSettings::KeyPopupPortrait = QStringLiteral("reader_popup_portrait");
const QString ReaderSettings::KeyPopupGlossary = QStringLiteral("reader_popup_glossary");
const QString ReaderSettings::KeyPopupPitch = QStringLiteral("reader_popup_pitch");
const QString ReaderSettings::KeyPopupFold = QStringLiteral("reader_popup_fold");
const QString ReaderSettings::KeyPopupFrequency = QStringLiteral("reader_popup_frequency");
const QString ReaderSettings::KeyPopupRecall = QStringLiteral("reader_popup_recall");
const QString ReaderSettings::KeyPopupAudio = QStringLiteral("reader_popup_audio");
const QString ReaderSettings::KeyIgnoredWords = QStringLiteral("reader_often_hidden");
const QString ReaderSettings::KeyWordAudioSources = QStringLiteral("reader_word_audio_sources");
const QString ReaderSettings::KeyWordAudioLocal = QStringLiteral("reader_word_audio_local");
const QString ReaderSettings::KeyScanReplacements = QStringLiteral("reader_scan_replacements");
const QString ReaderSettings::KeyDictionaryNames = QStringLiteral("reader_dictionary_names");
const QString ReaderSettings::KeyDictionaryCss = QStringLiteral("reader_dictionary_css");
const QString ReaderSettings::KeyDictionaryFolds = QStringLiteral("reader_dictionary_folds");
const QString ReaderSettings::KeyPopupWidth = QStringLiteral("reader_popup_width");
const QString ReaderSettings::KeyPointerHoverDelay = QStringLiteral("reader_hover_delay_ms");
const QString ReaderSettings::KeyHoverLookup = QStringLiteral("reader_hover_lookup");
const QString ReaderSettings::KeyCursorButton = QStringLiteral("reader_cursor_button");
const QString ReaderSettings::KeyStatsButton = QStringLiteral("reader_stats_button");
const QString ReaderSettings::KeyMenuButton = QStringLiteral("reader_menu_button");
const QString ReaderSettings::KeyDictionariesShared = QStringLiteral("reader_dictionaries_shared");
const QString ReaderSettings::KeyBackButton = QStringLiteral("reader_back_button_");
const QString ReaderSettings::KeyStatsInstall = QStringLiteral("reader_stats_install");
const QString ReaderSettings::KeyCursorToggle = QStringLiteral("reader_cursor_toggle");
const QString ReaderSettings::KeyReadStart = QStringLiteral("reader_read_start");
const QString ReaderSettings::KeyReadHints = QStringLiteral("reader_read_hints");
const QString ReaderSettings::KeyReadSkipRank = QStringLiteral("reader_read_skip_rank");
const QString ReaderSettings::KeyReadStepSkipRank = QStringLiteral("reader_read_step_skip_rank");
const QString ReaderSettings::KeyReadMinReviews = QStringLiteral("reader_read_min_reviews");
const QString ReaderSettings::KeyPadMarks = QStringLiteral("reader_pad_marks");
const QString ReaderSettings::KeyReadMark = QStringLiteral("reader_read_mark");
const QString ReaderSettings::KeyReadInputShown = QStringLiteral("reader_read_input_shown");
const QString ReaderSettings::KeyCursorSpeed = QStringLiteral("reader_cursor_speed");
const QString ReaderSettings::KeyCursorFrame = QStringLiteral("reader_cursor_frame");
const QString ReaderSettings::KeyCursorHome = QStringLiteral("reader_cursor_home");
const QString ReaderSettings::KeyStatsPaused = QStringLiteral("reader_stats_paused");
// Stored in seconds under a separate key from the old minute-based setting so old 5-minute defaults
// are not carried over.
const QString ReaderSettings::KeyIdleSeconds = QStringLiteral("reader_idle_seconds");
const QString ReaderSettings::KeySessionHud = QStringLiteral("reader_session_hud");
const QString ReaderSettings::KeyStatsStyle = QStringLiteral("reader_stats_style");
const QString ReaderSettings::KeyStatsScope = QStringLiteral("reader_stats_scope");
const QString ReaderSettings::KeyStatsGoal = QStringLiteral("reader_stats_goal");
const QString ReaderSettings::KeyStatsScale = QStringLiteral("reader_stats_scale");
const QString ReaderSettings::KeyDiscordEnabled = QStringLiteral("reader_discord_enabled");
const QString ReaderSettings::KeyDiscordApplicationId = QStringLiteral("reader_discord_app_id");
const QString ReaderSettings::KeyHookEnabled = QStringLiteral("reader_texthook_enabled");
const QString ReaderSettings::KeyHookPort = QStringLiteral("reader_texthook_port");
const QString ReaderSettings::KeyHookLan = QStringLiteral("reader_texthook_lan");
const QString ReaderSettings::KeyHookFormat = QStringLiteral("reader_texthook_format");
const QString ReaderSettings::KeyHookSpeaker = QStringLiteral("reader_texthook_speaker");
const QString ReaderSettings::KeyClipboardAuto = QStringLiteral("reader_clipboard_auto");
const QString ReaderSettings::KeyCaptureAudio = QStringLiteral("reader_capture_audio");
const QString ReaderSettings::KeyAudioMax = QStringLiteral("reader_audio_max_seconds");
const QString ReaderSettings::KeyAudioLead = QStringLiteral("reader_audio_lead_ms");
const QString ReaderSettings::KeyAudioVoiceTrim = QStringLiteral("reader_audio_voice_trim");
const QString ReaderSettings::KeyCardContextLines = QStringLiteral("reader_card_context_lines");
const QString ReaderSettings::KeyExplainCommand = QStringLiteral("reader_explain_command");
const QString ReaderSettings::KeyExplainModel = QStringLiteral("reader_explain_model");
const QString ReaderSettings::KeyScreenshotCache = QStringLiteral("reader_screenshot_cache");
const QString ReaderSettings::KeyScreenshotWidth = QStringLiteral("reader_screenshot_width");
const QString ReaderSettings::KeyPictureFormat = QStringLiteral("reader_picture_format");
const QString ReaderSettings::KeyPictureCrop = QStringLiteral("reader_picture_crop");
const QString ReaderSettings::KeyCardAudio = QStringLiteral("reader_card_audio");
const QString ReaderSettings::KeyCardAudioGame = QStringLiteral("reader_card_audio_game_");
const QString ReaderSettings::KeyAnkiTransport = QStringLiteral("reader_anki_transport");
const QString ReaderSettings::KeyAnkiDeck = QStringLiteral("reader_anki_deck");
const QString ReaderSettings::KeyAnkiModel = QStringLiteral("reader_anki_model");
const QString ReaderSettings::KeyAnkiFields = QStringLiteral("reader_anki_fields");
const QString ReaderSettings::KeyAnkiFieldStyles = QStringLiteral("reader_anki_field_styles");
const QString ReaderSettings::KeyAnkiTags = QStringLiteral("reader_anki_tags");
const QString ReaderSettings::KeyAnkiConnectUrl = QStringLiteral("reader_ankiconnect_url");
const QString ReaderSettings::KeyAnkiConnectKey = QStringLiteral("reader_ankiconnect_key");
const QString ReaderSettings::KeyAnkiDuplicates = QStringLiteral("reader_anki_duplicates");
const QString ReaderSettings::KeyAnkiScenes = QStringLiteral("reader_anki_scenes");
const QString ReaderSettings::KeyChoiceStates = QStringLiteral("reader_choice_states");
const QString ReaderSettings::KeySessionAudio = QStringLiteral("reader_session_audio");
const QString ReaderSettings::KeyScrollColours = QStringLiteral("reader_scroll_colours");
const QString ReaderSettings::KeyAnkiUpdateExisting = QStringLiteral("reader_anki_update_existing");
const QString ReaderSettings::KeyAnkiDuplicatesAnywhere =
    QStringLiteral("reader_anki_duplicates_anywhere");
const QString ReaderSettings::KeyAnkiKeyField = QStringLiteral("reader_anki_key_field");
const QString ReaderSettings::KeyAnkiAddressField = QStringLiteral("reader_anki_address_field");
const QString ReaderSettings::KeySaveSyncMode = QStringLiteral("reader_savesync_mode");
const QString ReaderSettings::KeySaveSyncPort = QStringLiteral("reader_savesync_port");
const QString ReaderSettings::KeySaveSyncAsked = QStringLiteral("reader_savesync_asked");
const QString ReaderSettings::KeySaveSyncEnabled = QStringLiteral("reader_savesync_enabled");
const QString ReaderSettings::KeySaveSyncServer = QStringLiteral("reader_savesync_server");
const QString ReaderSettings::KeySaveSyncCode = QStringLiteral("reader_savesync_code");
const QString ReaderSettings::KeySaveSyncDevice = QStringLiteral("reader_savesync_device");

namespace {
// A line break: fine in a settings file, and in no note type's name.
constexpr QChar Separator = u'\n';
} // namespace

ReaderSettings::ReaderSettings(const QString& file_path)
    : settings{std::make_unique<QSettings>(file_path, QSettings::IniFormat)} {
    MoveCardCornerOnce();
    KeepPopupOpenOnce();
}

ReaderSettings::ReaderSettings(const QString& file_path, const QString& shared_path)
    : settings{std::make_unique<QSettings>(file_path, QSettings::IniFormat)},
      shared{std::make_unique<QSettings>(shared_path, QSettings::IniFormat)} {
    // From before the settings were shared: what the shared file has not yet goes there, and
    // the app's own file keeps only its own.
    bool moved = false;
    for (const QString& key : settings->allKeys()) {
        if (IsAppsOwn(key)) {
            continue;
        }
        if (!shared->contains(key)) {
            shared->setValue(key, settings->value(key));
        }
        settings->remove(key);
        moved = true;
    }
    if (moved) {
        shared->sync();
        settings->sync();
    }
    MoveCardCornerOnce();
    KeepPopupOpenOnce();
}

bool ReaderSettings::IsAppsOwn(const QString& key) {
    // The controller's buttons are numbered as each emulator numbers its own; the CRT picture
    // and the console's menu are the console's; the statistics ID tells this install's record
    // from the others'; a hub of the saves listens on a port of its own.
    static const QStringList own{
        KeyCursorButton, KeyStatsButton, KeyMenuButton, KeyDictionariesShared,
        QStringLiteral("reader_next_choice_button"),
        QStringLiteral("reader_stats_install"), QStringLiteral("reader_savesync_mode"),
        QStringLiteral("reader_savesync_port"),
    };
    static const QStringList own_prefixes{
        QStringLiteral("picture/"), QStringLiteral("reader_ps2_"), QStringLiteral("reader_3ds_"),
        QStringLiteral("reader_switch_"), QStringLiteral("reader_dc_"), QStringLiteral("reader_xmb_"),
    };
    if (own.contains(key)) {
        return true;
    }
    for (const QString& prefix : own_prefixes) {
        if (key.startsWith(prefix)) {
            return true;
        }
    }
    return false;
}

QSettings& ReaderSettings::For(const QString& key) const {
    return shared && !IsAppsOwn(key) ? *shared : *settings;
}

ReaderSettings::~ReaderSettings() = default;

QVariant ReaderSettings::Value(const QString& key, const QVariant& fallback) const {
    if (layered) {
        if (const auto value = layered(key)) {
            return *value;
        }
    }
    return For(key).value(key, fallback);
}

QVariant ReaderSettings::FileValue(const QString& key, const QVariant& fallback) const {
    return For(key).value(key, fallback);
}

void ReaderSettings::SetValue(const QString& key, const QVariant& value) {
    if (layered_write && layered_write(key, value)) {
        return;
    }
    For(key).setValue(key, value);
}

void ReaderSettings::SetFileValue(const QString& key, const QVariant& value) {
    For(key).setValue(key, value);
}

bool ReaderSettings::Has(const QString& key) const {
    return For(key).contains(key);
}

void ReaderSettings::Remove(const QString& key) {
    For(key).remove(key);
}

bool ReaderSettings::Sync() {
    bool written = true;
    for (std::unique_ptr<QSettings>* file : {&settings, &shared}) {
        if (!*file) {
            continue;
        }
        (*file)->sync();
        if ((*file)->status() == QSettings::AccessError) {
            // The status of an object never goes back to good. Another one for the same file has the
            // values that wait to be written, and says how its own next try went.
            *file = std::make_unique<QSettings>((*file)->fileName(), QSettings::IniFormat);
            written = false;
        }
    }
    if (!written && not_saved) {
        not_saved();
    }
    return written;
}

bool ReaderSettings::Bool(const QString& key, bool fallback) const {
    return Value(key, fallback).toBool();
}

int ReaderSettings::Int(const QString& key, int fallback, int low, int high) const {
    bool ok = false;
    const int value = Value(key, fallback).toInt(&ok);
    return std::clamp(ok ? value : fallback, low, high);
}

QString ReaderSettings::String(const QString& key, const QString& fallback) const {
    const QVariant value = Value(key, fallback);
    // A value with commas that was typed into the file without quotes is read as a list.
    if (value.typeId() == QMetaType::QStringList) {
        return value.toStringList().join(QStringLiteral(", "));
    }
    return value.toString();
}

bool ReaderSettings::ScreenText() const {
    return Bool(KeyScreenText, true);
}
bool ReaderSettings::ScreenTextOutline() const {
    return Bool(KeyScreenTextOutline, false);
}
bool ReaderSettings::TouchPlay() const {
    // Disabled by default on desktop.
    return Bool(KeyTouchPlay, false);
}
QString ReaderSettings::CardCorner() const {
    // Defaults to top right so card buttons sit in the entry headline and stay visible while
    // scrolling. Existing profiles are migrated once via MoveCardCornerOnce.
    const QString value = String(KeyCardCorner, QStringLiteral("top_right"));
    return value == QStringLiteral("bottom_right") || value == QStringLiteral("bottom_left") ||
                   value == QStringLiteral("top_left")
               ? value
               : QStringLiteral("top_right");
}

void ReaderSettings::MoveCardCornerOnce() {
    // One-time migration moving older saved card-button corner settings to top_right; guarded by a
    // flag so subsequent user choices are preserved.
    QSettings& file = For(KeyCardCorner);
    if (file.value(KeyCardCornerMoved, false).toBool()) {
        return;
    }
    if (file.contains(KeyCardCorner)) {
        file.setValue(KeyCardCorner, QStringLiteral("top_right"));
    }
    file.setValue(KeyCardCornerMoved, true);
    file.sync();
}

void ReaderSettings::KeepPopupOpenOnce() {
    // The popup used to close after 15 seconds, and a settings page may have stored that default. A
    // stored 15 is taken out once, so that the popup stays open; any other time was chosen and is kept.
    QSettings& file = For(KeyPopupAutoHide);
    if (file.value(KeyPopupStaysOnce, false).toBool()) {
        return;
    }
    if (file.value(KeyPopupAutoHide).toString() == QStringLiteral("15")) {
        file.remove(KeyPopupAutoHide);
    }
    file.setValue(KeyPopupStaysOnce, true);
    file.sync();
}

QString ReaderSettings::WordMark() const {
    const QString value = String(KeyWordMark, QStringLiteral("outline"));
    static const QStringList known{QStringLiteral("underline"), QStringLiteral("highlight"), QStringLiteral("marker"),
                                   QStringLiteral("none")};
    return known.contains(value) ? value : QStringLiteral("outline");
}
QString ReaderSettings::WordMarkColour() const {
    return String(KeyWordMarkColour, QStringLiteral("white"));
}
QString ReaderSettings::BacklogFont() const {
    return String(KeyBacklogFont, QStringLiteral("default"));
}
int ReaderSettings::PopupScale() const {
    return Int(KeyPopupScale, 100, 60, 200);
}
int ReaderSettings::PopupHeightPercent() const {
    return Int(KeyPopupHeight, 27, 10, 80);
}
bool ReaderSettings::PopupFitEntry() const {
    return Bool(KeyPopupFit, true);
}
int ReaderSettings::PopupAutoHideSeconds() const {
    return Int(KeyPopupAutoHide, 0, 0, 120);
}
bool ReaderSettings::PopupHideOnExit() const {
    return Bool(KeyPopupHideOnExit, true);
}
bool ReaderSettings::PopupMarkUnknown() const {
    return Bool(KeyPopupMarkUnknown, true);
}
QString ReaderSettings::PopupCss() const {
    return String(KeyPopupCss, {});
}
QString ReaderSettings::PopupTheme() const {
    return ResolvePopupTheme(String(KeyPopupTheme, QStringLiteral("kon")));
}
QHash<QString, QString> ReaderSettings::DictionaryKinds() const {
    static const QStringList known{QStringLiteral("word"), QStringLiteral("grammar"), QStringLiteral("kanji"),
                                   QStringLiteral("name")};
    QHash<QString, QString> out;
    const QJsonObject kinds = QJsonDocument::fromJson(String(KeyDictionaryKinds, {}).toUtf8()).object();
    for (auto it = kinds.begin(); it != kinds.end(); ++it) {
        if (known.contains(it.value().toString())) {
            out.insert(it.key(), it.value().toString());
        }
    }
    return out;
}
void ReaderSettings::SetDictionaryKind(const QString& title, const QString& kind) {
    static const QStringList known{QStringLiteral("word"), QStringLiteral("grammar"), QStringLiteral("kanji"),
                                   QStringLiteral("name")};
    QJsonObject kinds = QJsonDocument::fromJson(String(KeyDictionaryKinds, {}).toUtf8()).object();
    if (known.contains(kind)) {
        kinds.insert(title, kind);
    } else {
        kinds.remove(title);
    }
    SetFileValue(KeyDictionaryKinds, QString::fromUtf8(QJsonDocument(kinds).toJson(QJsonDocument::Compact)));
}
int ReaderSettings::PopupFold() const {
    bool ok = false;
    const int value = String(KeyPopupFold, QStringLiteral("-1")).toInt(&ok);
    return ok ? std::clamp(value, -1, 9) : -1;
}
QString ReaderSettings::PopupFrequency() const {
    return String(KeyPopupFrequency, QStringLiteral("auto")) == QStringLiteral("lists") ? QStringLiteral("lists")
                                                                                        : QStringLiteral("auto");
}
QString ReaderSettings::PopupRecall() const {
    const QString value = String(KeyPopupRecall, QStringLiteral("off"));
    return value == QStringLiteral("anki") || value == QStringLiteral("seen") ? value : QStringLiteral("off");
}
QString ReaderSettings::PopupAudio() const {
    const QString value = String(KeyPopupAudio, QStringLiteral("button"));
    return value == QStringLiteral("auto") || value == QStringLiteral("off") ? value : QStringLiteral("button");
}
QStringList ReaderSettings::IgnoredWords() const {
    return String(KeyIgnoredWords, {}).split(u'\n', Qt::SkipEmptyParts);
}

void ReaderSettings::SetIgnored(const QString& expression, const QString& reading, bool ignored) {
    QStringList words = IgnoredWords();
    const QString word = IgnoredWord(expression, reading);
    if (words.contains(word) == ignored) {
        return;
    }
    if (ignored) {
        words.append(word);
    } else {
        words.removeAll(word);
    }
    SetValue(KeyIgnoredWords, words.join(u'\n'));
    Sync();
}

QString ReaderSettings::IgnoredWord(const QString& expression, const QString& reading) {
    return expression + u'\t' + reading;
}

QString ReaderSettings::WordAudioSources() const {
    return String(KeyWordAudioSources, {});
}
QString ReaderSettings::WordAudioLocal() const {
    return String(KeyWordAudioLocal, {});
}
QString ReaderSettings::ScanReplacements() const {
    return String(KeyScanReplacements, {});
}
QJsonObject ReaderSettings::DictionaryFolds() const {
    QJsonObject out;
    const QJsonObject folds = QJsonDocument::fromJson(String(KeyDictionaryFolds, {}).toUtf8()).object();
    for (auto it = folds.begin(); it != folds.end(); ++it) {
        const QString fold = it.value().toString();
        if (fold == QStringLiteral("open") || fold == QStringLiteral("folded")) {
            out.insert(it.key(), fold);
        }
    }
    return out;
}
void ReaderSettings::SetDictionaryFold(const QString& title, const QString& fold) {
    QJsonObject folds = DictionaryFolds();
    if (fold == QStringLiteral("open") || fold == QStringLiteral("folded")) {
        folds.insert(title, fold);
    } else {
        folds.remove(title);
    }
    SetFileValue(KeyDictionaryFolds, QString::fromUtf8(QJsonDocument(folds).toJson(QJsonDocument::Compact)));
}
QJsonObject ReaderSettings::DictionaryNames() const {
    return QJsonDocument::fromJson(String(KeyDictionaryNames, {}).toUtf8()).object();
}
QJsonObject ReaderSettings::DictionaryCss() const {
    return QJsonDocument::fromJson(String(KeyDictionaryCss, {}).toUtf8()).object();
}
void ReaderSettings::SetDictionaryName(const QString& title, const QString& name) {
    QJsonObject names = DictionaryNames();
    if (name.trimmed().isEmpty() || name.trimmed() == title) {
        names.remove(title);
    } else {
        names.insert(title, name.trimmed());
    }
    SetFileValue(KeyDictionaryNames, QString::fromUtf8(QJsonDocument(names).toJson(QJsonDocument::Compact)));
}
void ReaderSettings::SetDictionaryCss(const QString& title, const QString& css) {
    QJsonObject all = DictionaryCss();
    if (css.trimmed().isEmpty()) {
        all.remove(title);
    } else {
        all.insert(title, css.trimmed());
    }
    SetFileValue(KeyDictionaryCss, QString::fromUtf8(QJsonDocument(all).toJson(QJsonDocument::Compact)));
}
namespace {
const QStringList& KnownCategories() {
    static const QStringList known{QStringLiteral("monolingual"), QStringLiteral("bilingual"), QStringLiteral("exclude"),
                                   QStringLiteral("none")};
    return known;
}
} // namespace
QHash<QString, QString> ReaderSettings::DictionaryCategories() const {
    QHash<QString, QString> out;
    const QJsonObject categories = QJsonDocument::fromJson(String(KeyDictionaryCategories, {}).toUtf8()).object();
    for (auto it = categories.begin(); it != categories.end(); ++it) {
        if (KnownCategories().contains(it.value().toString())) {
            out.insert(it.key(), it.value().toString());
        }
    }
    return out;
}
void ReaderSettings::SetDictionaryCategory(const QString& title, const QString& category) {
    QJsonObject categories = QJsonDocument::fromJson(String(KeyDictionaryCategories, {}).toUtf8()).object();
    if (KnownCategories().contains(category)) {
        categories.insert(title, category);
    } else {
        categories.remove(title);
    }
    SetFileValue(KeyDictionaryCategories, QString::fromUtf8(QJsonDocument(categories).toJson(QJsonDocument::Compact)));
}
void ReaderSettings::CarryDictionarySettings(const QString& from, const QString& to) {
    if (from.isEmpty() || to.isEmpty() || from == to) {
        return;
    }
    const QJsonObject names = DictionaryNames(), css = DictionaryCss(), folds = DictionaryFolds();
    const QHash<QString, QString> kinds = DictionaryKinds(), categories = DictionaryCategories();
    if (names.contains(from) && !names.contains(to)) {
        SetDictionaryName(to, names.value(from).toString());
        SetDictionaryName(from, QString());
    }
    if (css.contains(from) && !css.contains(to)) {
        SetDictionaryCss(to, css.value(from).toString());
        SetDictionaryCss(from, QString());
    }
    if (folds.contains(from) && !folds.contains(to)) {
        SetDictionaryFold(to, folds.value(from).toString());
        SetDictionaryFold(from, QString());
    }
    if (kinds.contains(from) && !kinds.contains(to)) {
        SetDictionaryKind(to, kinds.value(from));
        SetDictionaryKind(from, QString());
    }
    if (categories.contains(from) && !categories.contains(to)) {
        SetDictionaryCategory(to, categories.value(from));
        SetDictionaryCategory(from, QString());
    }
    Sync();
}
int ReaderSettings::PopupOpacity() const {
    const int value = Int(KeyPopupOpacity, 80, 0, 100);
    return value == 0 ? 0 : std::max(20, value);
}
int ReaderSettings::PopupRadius() const {
    return Int(KeyPopupRadius, 12, -1, 28);
}
int ReaderSettings::PopupCompact() const {
    return Int(KeyPopupCompact, 0, 0, 9);
}
bool ReaderSettings::PopupHideTags() const {
    return Bool(KeyPopupHideTags, false);
}
QString ReaderSettings::PopupPortrait() const {
    const QString value = String(KeyPopupPortrait, QStringLiteral("small"));
    return value == QStringLiteral("large") || value == QStringLiteral("off") ? value : QStringLiteral("small");
}
QString ReaderSettings::PopupGlossary() const {
    return String(KeyPopupGlossary, QStringLiteral("full")) == QStringLiteral("compact") ? QStringLiteral("compact")
                                                                                         : QStringLiteral("full");
}
QString ReaderSettings::PopupPitch() const {
    const QString value = String(KeyPopupPitch, QStringLiteral("over"));
    for (const char* form : {"graph", "text", "number", "all", "off"}) {
        if (value == QLatin1String(form)) {
            return value;
        }
    }
    return QStringLiteral("over");
}
int ReaderSettings::PopupWidth() const {
    const int value = Int(KeyPopupWidth, 0, 0, 1000);
    return value == 0 ? 0 : std::max(280, value);
}
QJsonObject ReaderSettings::PopupLook() const {
    return QJsonObject{{QStringLiteral("opacity"), PopupOpacity()},
                       {QStringLiteral("radius"), PopupRadius()},
                       {QStringLiteral("compact"), PopupCompact()},
                       {QStringLiteral("hideTags"), PopupHideTags()},
                       {QStringLiteral("portrait"), PopupPortrait()},
                       {QStringLiteral("glossary"), PopupGlossary()},
                       {QStringLiteral("pitch"), PopupPitch()},
                       {QStringLiteral("width"), PopupWidth()},
                       // The height follows the entry scrolled to (popup.js, settled).
                       {QStringLiteral("fit"), PopupFitEntry()},
                       // Dictionaries folded to a line, one combined rank, meanings kept back (popup.js).
                       {QStringLiteral("fold"), PopupFold()},
                       {QStringLiteral("folds"), DictionaryFolds()},
                       {QStringLiteral("frequency"), PopupFrequency()},
                       {QStringLiteral("recall"), PopupRecall()},
                       {QStringLiteral("audio"), PopupAudio()},
                       {QStringLiteral("names"), DictionaryNames()}};
}
QString ReaderSettings::PopupLookups() const {
    const QString value = String(KeyPopupLookups, QStringLiteral("count"));
    return value == QStringLiteral("off") || value == QStringLiteral("where") ? value
                                                                              : QStringLiteral("count");
}
int ReaderSettings::PointerHoverDelayMs() const {
    return Int(KeyPointerHoverDelay, 100, 0, 700);
}

QString ReaderSettings::HoverLookup() const {
    // Pointing at a word looks it up unless the user chose otherwise.
    const QString value = String(KeyHoverLookup, QStringLiteral("always"));
    if (value == QStringLiteral("off") || value == QStringLiteral("shift")) {
        return value;
    }
    return QStringLiteral("always");
}

int ReaderSettings::MenuButton() const {
    return Int(KeyMenuButton, Reader::ConsoleTraits::MenuButtonDefault, -1, 512);
}
int ReaderSettings::CursorButton() const {
    return Int(KeyCursorButton, Reader::ConsoleTraits::CursorButtonDefault, -1, 512);
}
QString ReaderSettings::DefaultBackButtonAction(int button) {
    switch (button) {
    case 1:
        return QStringLiteral("reader_pause_game");
    case 2:
        return QStringLiteral("reader_pause_stats");
    case 3:
        // Default R4 grip opens the Game menu on both Steam Deck and Steam Controller (no-op in
        // standalone builds without a Game menu; existing custom bindings are preserved).
        return QStringLiteral("furoshiki_game_menu");
    case 4:
        return QStringLiteral("reader_backlog");
    case 5:
        return QStringLiteral("reader_menu");
    default:
        return {};
    }
}
QString ReaderSettings::BackButtonAction(int button) const {
    const QString said = String(KeyBackButton + QString::number(button), DefaultBackButtonAction(button));
    return said == QStringLiteral("none") ? QString() : said;
}
int ReaderSettings::StatsButton() const {
    return Int(KeyStatsButton, -1, -1, 512);
}
bool ReaderSettings::CursorToggle() const {
    return Bool(KeyCursorToggle, false);
}
QString ReaderSettings::ReadStart() const {
    const QString value = String(KeyReadStart, QStringLiteral("select"));
    for (const char* known : {"l3", "r3", "select+a", "l3+r3", "lb+rb", "always"}) {
        if (value == QLatin1String(known)) {
            return value;
        }
    }
    return QStringLiteral("select");
}
QString ReaderSettings::PadMarks() const {
    return Value(KeyPadMarks).toString() == QStringLiteral("console") ? QStringLiteral("console") : QStringLiteral("controller");
}

bool ReaderSettings::ReadMark() const {
    return Bool(KeyReadMark, true);
}
bool ReaderSettings::ReadHints() const {
    return Bool(KeyReadHints, true);
}
bool ReaderSettings::ReadInputShown() const {
    return Bool(KeyReadInputShown, false);
}
int ReaderSettings::ReadSkipRank() const {
    return Int(KeyReadSkipRank, 1000, 0, 100000);
}
int ReaderSettings::ReadStepSkipRank() const {
    return Int(KeyReadStepSkipRank, 250, 0, 100000);
}

int ReaderSettings::ReadMinReviews() const {
    return Int(KeyReadMinReviews, 0, 0, 1000);
}
int ReaderSettings::CursorSpeed() const {
    return Int(KeyCursorSpeed, 100, 25, 300);
}
bool ReaderSettings::CursorFrame() const {
    return Bool(KeyCursorFrame, false);
}
bool ReaderSettings::CursorHome() const {
    return Bool(KeyCursorHome, false);
}

bool ReaderSettings::StatsPaused() const {
    return Bool(KeyStatsPaused, false);
}
void ReaderSettings::SetStatsPaused(bool paused) {
    For(KeyStatsPaused).setValue(KeyStatsPaused, paused);
}
qint64 ReaderSettings::IdleTimeoutMs() const {
    return static_cast<qint64>(Int(KeyIdleSeconds, IdleSecondsDefault, IdleSecondsMin,
                                   static_cast<int>(ReadingRules::MaxIdleTimeoutMs / 1000))) * 1000;
}
bool ReaderSettings::SessionHud() const {
    return Bool(KeySessionHud, true);
}
QString ReaderSettings::StatsStyle() const {
    // "paper" and "paper-dark" were styles of their own and are popup looks too; "card", "ink" and
    // anything else unknown follow the popup.
    const QString value = CurrentPopupTheme(String(KeyStatsStyle, QStringLiteral("popup")));
    return value == QStringLiteral("console") || PopupThemes().contains(value) ? value : QStringLiteral("popup");
}
QString ReaderSettings::StatsScope() const {
    const QString value = String(KeyStatsScope, QStringLiteral("session"));
    return value == QStringLiteral("day") ? value : QStringLiteral("session");
}
bool ReaderSettings::StatsGoal() const {
    return Bool(KeyStatsGoal, false);
}
int ReaderSettings::StatsScale() const {
    return Int(KeyStatsScale, 100, 60, 200);
}

bool ReaderSettings::DiscordEnabled() const {
    return Bool(KeyDiscordEnabled, false);
}

QString ReaderSettings::DiscordApplicationId() const {
    // Default Furoshiki Discord application ID; any user-configured ID overrides it.
    return String(KeyDiscordApplicationId, QStringLiteral("1558250174403444908")).trimmed();
}

bool ReaderSettings::TextHookEnabled() const {
    return Bool(KeyHookEnabled, false);
}
int ReaderSettings::TextHookPort() const {
    return Int(KeyHookPort, 6677, 1, 65535);
}
bool ReaderSettings::TextHookLan() const {
    return Bool(KeyHookLan, false);
}
QString ReaderSettings::TextHookFormat() const {
    return String(KeyHookFormat, QStringLiteral("plain"));
}
bool ReaderSettings::TextHookSpeaker() const {
    return Bool(KeyHookSpeaker, false);
}
bool ReaderSettings::ClipboardAuto() const {
    return Bool(KeyClipboardAuto, false);
}

QString ReaderSettings::CardAudioValue(CardAudio choice) {
    switch (choice) {
    case CardAudio::Always:
        return QStringLiteral("always");
    case CardAudio::Never:
        return QStringLiteral("never");
    case CardAudio::Ask:
        break;
    }
    return QStringLiteral("ask");
}

std::optional<ReaderSettings::CardAudio> ReaderSettings::CardAudioOfValue(const QString& value) {
    if (value == QStringLiteral("always")) {
        return CardAudio::Always;
    }
    if (value == QStringLiteral("ask")) {
        return CardAudio::Ask;
    }
    if (value == QStringLiteral("never")) {
        return CardAudio::Never;
    }
    return std::nullopt;
}

ReaderSettings::CardAudio ReaderSettings::CardAudioGeneral() const {
    return CardAudioOfValue(String(KeyCardAudio, {})).value_or(CardAudio::Ask);
}

std::optional<ReaderSettings::CardAudio> ReaderSettings::CardAudioOf(const QString& game_key) const {
    if (game_key.isEmpty()) {
        return std::nullopt;
    }
    return CardAudioOfValue(String(KeyCardAudioGame + game_key, {}));
}

void ReaderSettings::SetCardAudioOf(const QString& game_key, std::optional<CardAudio> choice) {
    if (game_key.isEmpty()) {
        return;
    }
    if (choice) {
        For(KeyCardAudioGame).setValue(KeyCardAudioGame + game_key, CardAudioValue(*choice));
    } else {
        For(KeyCardAudioGame).remove(KeyCardAudioGame + game_key);
    }
}

ReaderSettings::CardAudio ReaderSettings::CardAudioFor(
    const QString& game_key, std::optional<CardAudio> profile_default) const {
    if (const auto own = CardAudioOf(game_key)) {
        return *own;
    }
    return profile_default.value_or(CardAudioGeneral());
}

bool ReaderSettings::CaptureAudio() const {
    return Bool(KeyCaptureAudio, true);
}
int ReaderSettings::AudioClipMaxSeconds() const {
    return Int(KeyAudioMax, 20, 3, 60);
}
int ReaderSettings::AudioLeadMs() const {
    return Int(KeyAudioLead, 0, 0, 2000);
}
bool ReaderSettings::AudioVoiceTrim() const {
    return Bool(KeyAudioVoiceTrim, true);
}
QString ReaderSettings::ExplainCommand() const {
    const QString value = String(KeyExplainCommand, {}).trimmed();
    return value.isEmpty() ? QStringLiteral("claude") : value;
}
QString ReaderSettings::ExplainModel() const {
    const QString value = String(KeyExplainModel, {}).trimmed();
    return value.isEmpty() ? QStringLiteral("claude-sonnet-5-5") : value;
}
int ReaderSettings::CardContextLines() const {
    return Int(KeyCardContextLines, 2, 0, 5);
}
int ReaderSettings::ScreenshotCacheLines() const {
    return Int(KeyScreenshotCache, 30, 0, 200);
}
int ReaderSettings::ScreenshotMaxWidth() const {
    return Int(KeyScreenshotWidth, 1280, 320, 3840);
}
QString ReaderSettings::PictureFormat() const {
    return String(KeyPictureFormat, {}).trimmed().toLower() == QStringLiteral("webp") ? QStringLiteral("webp")
                                                                                     : QStringLiteral("jpeg");
}
QString ReaderSettings::PictureCrop() const {
    const QString value = String(KeyPictureCrop, {}).trimmed();
    for (const char* ratio : {"16:9", "16:10", "4:3", "3:2"}) {
        if (value == QLatin1String(ratio)) {
            return value;
        }
    }
    return QStringLiteral("bars");
}

ReaderSettings::SaveSyncMethod ReaderSettings::SaveSyncMode() const {
    const QString mode = String(KeySaveSyncMode, {}).trimmed().toLower();
    if (mode == QStringLiteral("hub")) {
        return SaveSyncMethod::Hub;
    }
    if (mode == QStringLiteral("client")) {
        return SaveSyncMethod::Client;
    }
    if (mode == QStringLiteral("off")) {
        return SaveSyncMethod::Off;
    }
    return Bool(KeySaveSyncEnabled, false) ? SaveSyncMethod::Client : SaveSyncMethod::Off;
}
QString ReaderSettings::SaveSyncModeText(SaveSyncMethod method) {
    switch (method) {
    case SaveSyncMethod::Hub:
        return QStringLiteral("hub");
    case SaveSyncMethod::Client:
        return QStringLiteral("client");
    case SaveSyncMethod::Off:
        break;
    }
    return QStringLiteral("off");
}
bool ReaderSettings::SaveSyncEnabled() const {
    return SaveSyncMode() != SaveSyncMethod::Off;
}
int ReaderSettings::SaveSyncPort() const {
    // 8642 is the standalone service's port too; below 1024 a program may not listen.
    return Int(KeySaveSyncPort, 8642, 1024, 65535);
}
bool ReaderSettings::SaveSyncAsked() const {
    return Bool(KeySaveSyncAsked, false);
}
QString ReaderSettings::SaveSyncServer() const {
    return String(KeySaveSyncServer, {}).trimmed();
}
QString ReaderSettings::SaveSyncCode() const {
    return String(KeySaveSyncCode, {}).trimmed();
}
QString ReaderSettings::StatsInstall() {
    static const QRegularExpression install{QStringLiteral("^[0-9a-f]{16}$")};
    const QString kept = String(KeyStatsInstall, {});
    if (install.match(kept).hasMatch()) {
        return kept;
    }
    const QString made =
        QStringLiteral("%1").arg(QRandomGenerator::system()->generate64(), 16, 16, QLatin1Char('0'));
    For(KeyStatsInstall).setValue(KeyStatsInstall, made);
    settings->sync();
    return made;
}

QString ReaderSettings::SaveSyncDevice() const {
    const QString name = String(KeySaveSyncDevice, {}).trimmed();
    if (!name.isEmpty()) {
        return name;
    }
    const QString host = QSysInfo::machineHostName();
    return host.isEmpty() ? QStringLiteral("Computer") : host;
}

QString ReaderSettings::AnkiTransport() const {
    // On a computer cards go through AnkiConnect, which is asked at its usual address until
    // another one is entered.
    return String(KeyAnkiTransport, QStringLiteral("ankiconnect"));
}
QString ReaderSettings::AnkiDeck() const {
    return String(KeyAnkiDeck, {});
}
QString ReaderSettings::AnkiModel() const {
    return String(KeyAnkiModel, {});
}
QString ReaderSettings::AnkiFieldMap() const {
    QString stored = String(KeyAnkiFields, {});
    // A field for the word's sound set to {audio} as a Yomitan guide says gets the word's sound.
    if (!stored.isEmpty()) {
        const QMap<QString, QString> mapping = CardBuilder::ParseMapping(stored);
        if (const QMap<QString, QString> word = CardBuilder::YomitanWordAudio(mapping); word != mapping) {
            stored = CardBuilder::MappingToJson(word);
            const_cast<ReaderSettings*>(this)->SetValue(KeyAnkiFields, stored);
        }
    }
    // Once, a mapping made before {word-audio} existed gets it in the fields that are for the
    // word's sound and were left empty. (Written from a reading function: it is the one place
    // every reader of the mapping goes through.)
    static const QString offered_key = QStringLiteral("reader_anki_word_audio_offered");
    if (stored.isEmpty() || Bool(offered_key, false)) {
        return stored;
    }
    const QString offered =
        CardBuilder::MappingToJson(CardBuilder::OfferWordAudio(CardBuilder::ParseMapping(stored)));
    auto* self = const_cast<ReaderSettings*>(this);
    self->SetValue(KeyAnkiFields, offered);
    self->SetValue(offered_key, true);
    return offered;
}
QString& ReaderSettings::AnkiTagsDefault() {
    static QString tags;
    return tags;
}
QString ReaderSettings::AnkiTags() const {
    const QString& own = AnkiTagsDefault();
    return String(KeyAnkiTags, own.isEmpty() ? QString::fromLatin1(Reader::ConsoleTraits::AppKey) : own);
}
QString ReaderSettings::AnkiFieldStyles() const {
    return String(KeyAnkiFieldStyles, {});
}
QString ReaderSettings::AnkiConnectUrl() const {
    return String(KeyAnkiConnectUrl, QStringLiteral("http://127.0.0.1:8765"));
}
QString ReaderSettings::AnkiConnectKey() const {
    return String(KeyAnkiConnectKey, {});
}
bool ReaderSettings::AnkiAllowDuplicates() const {
    return Bool(KeyAnkiDuplicates, false);
}
bool ReaderSettings::AnkiUpdateExisting() const {
    return Bool(KeyAnkiUpdateExisting, false);
}
bool ReaderSettings::AnkiScenes() const {
    return Bool(KeyAnkiScenes, false);
}
bool ReaderSettings::ChoiceStates() const {
    return Bool(KeyChoiceStates, false);
}

bool ReaderSettings::SessionAudio() const {
    return Bool(KeySessionAudio, false);
}

QString ReaderSettings::ScrollColours() const {
    const QString value = String(KeyScrollColours, QStringLiteral("ask"));
    return value == QStringLiteral("paper") || value == QStringLiteral("dark") ? value : QStringLiteral("ask");
}

bool ReaderSettings::AnkiDuplicatesAnywhere() const {
    return Bool(KeyAnkiDuplicatesAnywhere, false);
}

QString ReaderSettings::AnkiKeyField(const QString& model) const {
    const QString stored = String(KeyAnkiKeyField, {});
    const qsizetype at = stored.indexOf(Separator);
    if (at > 0 && stored.left(at) == model) {
        return stored.mid(at + 1);
    }
    return {};
}

QString ReaderSettings::KeyFieldValue(const QString& model, const QString& field) {
    return model + Separator + field;
}

QString ReaderSettings::AnkiAddressField(const QString& address) const {
    const QString stored = String(KeyAnkiAddressField, {});
    const qsizetype at = stored.indexOf(Separator);
    if (at > 0 && stored.left(at) == address.trimmed()) {
        return stored.mid(at + 1);
    }
    return {};
}

QString ReaderSettings::AddressFieldValue(const QString& address, const QString& field) {
    return address.trimmed() + Separator + field;
}

} // namespace ReaderApp
