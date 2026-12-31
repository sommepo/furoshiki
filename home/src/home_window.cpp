// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QProcess>
#include <QDateTime>
#include <QDesktopServices>
#include <QFile>
#include <QJsonObject>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QUrl>
#include "core_hooks.h"
#include "library/console_rules.h"
#include "library/missing_games.h"
#include "library/spine_styles.h"
#include "../../cores/install_discs.h"
#include "edition.h"
#include "paint_util.h"
#include "panel_paint.h"
#include "shared_stats.h"
#include "log_report.h"
#include "jiten_list.h"
#include "pad_names.h"
#include "area_pad.h"
#include "hook_fetch.h"
#include "hook_processes.h"
#include "art_fetch.h"
#include "preview_shots.h"
#include "hook_runner.h"
#include "hook_scripts.h"
#include "line_feed.h"
#include "line_titles.h"
#include "jiten.h"
#include "ocr_client.h"
#include "ocr_service.h"
#include "ocr_engines.h"
#include "ocr_local.h"
#include "window_list.h"
#include "reader/desktop/json_file.h"
#include "reader/desktop/reader_database.h"
#include "reader/desktop/recommended_dictionaries.h"
#include "reader/qt/reader_overlay.h"
#include "reader/qt/reader_session.h"
#include "stats/reading_history.h"
#include <QGuiApplication>
#include <QThreadPool>
#include <QImageReader>
#include <QRawFont>
#include <QRegularExpression>
#include <QTextLayout>
#include <QTime>
#ifdef HOME_TRACKER
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#endif
#include <QJsonArray>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSettings>
#include <QWheelEvent>
#include "app_icon.h"
#include "popup_custom.h"
#include "home_window.h"
#include "add_check.h"
#include "add_strip.h"
#include "hook_try.h"
#include "game_id.h"
#include "goal_abacus.h"
#include "dictionary_panel.h"
#include "scripts_panel.h"
#include "saves_panel.h"
#include "ocr_panel.h"
#include "resume_note.h"
#include "cores_panel.h"
#include "box_art_box.h"
#include "ask_card.h"
#include "choice_picker.h"
#include "setting_search.h"
#include "panel_paint.h"
#include "reader/desktop/japanese_text.h"
#include "services.h"
#include "look_paint.h"
#include "shelf_time.h"
#include "tea_check.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/settings.h" // the popup's look follows the shelf's (SetShelfTheme)
#include "menu_text.h"
#include "reader/qt/reduced_motion.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace Home {

namespace {

/// A game's file as a resume note and the library both name it, whatever the separators (and
/// the case, on Windows).
QString ResumePathKey(const QString& path) {
    const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
    return clean.toLower();
#else
    return clean;
#endif
}

/// Every console's resume notes (MainWindow::StopGame): `program/consoles/<key>/states/resume/<ID>.json`,
/// each with the file it is of and when it was written. None while resuming is off. A note whose
/// game has saved since it was written is left out, by the rule the game's start uses
/// (Saves::DecideResume): the shelf then promises no place that the start would not offer.
QHash<QString, qint64> ResumeNotes(const QString& ds_saves) {
    QHash<QString, qint64> notes;
    if (!QSettings().value(QStringLiteral("resume/on"), true).toBool()) {
        return notes;
    }
    const QDir consoles(SharedFolder() + QStringLiteral("/program/consoles"));
    for (const QString& key : consoles.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QDir resume(consoles.filePath(key + QStringLiteral("/states/resume")));
        for (const QFileInfo& file : resume.entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
            const Home::ResumeNote::Note note = Home::ResumeNote::Read(file.filePath());
            if (!note.found || note.saved_ms <= 0) {
                continue;
            }
            std::vector<Saves::SaveSpot> spots = note.spots;
            if (spots.empty() && key == QStringLiteral("nds") && !ds_saves.isEmpty()) {
                spots.push_back(Saves::DsSave(std::filesystem::path(ds_saves.toStdU16String()), note.path.toStdString()));
            }
            Saves::ResumeFacts facts = Home::ResumeNote::Facts(note, spots);
            facts.game_path = facts.note_path;
            // A note written before the notes said where the saves are cannot be checked here.
            if (!note.has_spots && spots.empty()) {
                facts.saves_ms = note.saves_ms;
            }
            facts.state = true; // looked at where a game is asked about (HomeWindow::ResumeSaved)
            if (Saves::DecideResume(facts) == Saves::Resume::Offer) {
                notes.insert(file.completeBaseName() + QLatin1Char('\n') + ResumePathKey(note.path), note.saved_ms);
            }
        }
    }
    return notes;
}

/// What the shelf calls a game (shelf_page.inc).
QString ShelfTitleOf(const QString& id, const QString& title);
bool JapaneseTitles();
void SetJapaneseTitles(bool on);

// Every page is laid out on a sheet of 1280x720, scaled to the window. Colours and type are the
// theme's (shelf/*.json).
constexpr double SheetW = 1280, SheetH = 720;

/// A console's name on its tab, and the gradient a game of it without a cover is shown on.
struct SystemLook {
    const char* name;
    const char* label;
    const char* art;
};
constexpr SystemLook SystemLooks[] = {
    {"Nintendo Switch", "Switch", "linear-gradient(135deg,#b8323c,#3a1016)"},
    {"Nintendo 3DS", "3DS", "linear-gradient(135deg,#8a8f99,#2c2f36)"},
    {"Nintendo DS", "DS", "linear-gradient(135deg,#9a9da6,#30333a)"},
    {"PlayStation", "PS1", "linear-gradient(135deg,#5b5b66,#16161c)"},
    {"PlayStation Portable", "PSP", "linear-gradient(135deg,#2d3a52,#0c0f18)"},
    {"PSP", "PSP", "linear-gradient(135deg,#2d3a52,#0c0f18)"},
    {"PlayStation Vita", "PS Vita", "linear-gradient(135deg,#3b4a63,#10141c)"},
    {"PlayStation 2", "PS2", "radial-gradient(ellipse at 40% 30%,#3c5466,#121a22 75%)"},
    {"Dreamcast", "Dreamcast", "linear-gradient(135deg,#d9752b,#4a2210)"},
    {"PC", "PC", "linear-gradient(135deg,#3a3f4a,#101216)"},
    {"PlayStation 3", "PS3", "linear-gradient(135deg,#3d3d44,#0e0e12)"},
    {"Nintendo Wii", "Wii", "linear-gradient(135deg,#c9d3dc,#5c6b78)"},
    {"Nintendo GameCube", "GameCube", "linear-gradient(135deg,#5a4b9a,#1d1638)"},
    {"Xbox", "Xbox", "linear-gradient(135deg,#4f8a2f,#13230b)"},
    {"Game Boy Advance", "GBA", "linear-gradient(135deg,#4a4f9c,#171a3a)"},
    {"Mega Drive", "Mega Drive", "linear-gradient(135deg,#34343a,#0b0b0e)"},
    {"Famicom", "Famicom", "linear-gradient(135deg,#a8343c,#e0d6c2)"},
    {"PC Engine", "PC Engine", "linear-gradient(135deg,#e4ded0,#7c7566)"},
    {"Programs", "Programs", "linear-gradient(135deg,#3a3f4a,#101216)"},
};

const SystemLook* LookOf(const QString& system) {
    for (const SystemLook& known : SystemLooks) {
        if (system == QString::fromUtf8(known.name)) {
            return &known;
        }
    }
    return nullptr;
}

QString SystemLabel(const Library& library, const QString& system) {
    const SystemLook* known = LookOf(system);
    return known != nullptr ? QString::fromUtf8(known->label) : ShortSystem(library, system);
}

Fill SystemArt(const QString& system) {
    const SystemLook* known = LookOf(system);
    return ParseFill(QString::fromUtf8(known != nullptr ? known->art : "linear-gradient(135deg,#6b6f7a,#1c1e24)"));
}

/// Formats reading time as "6m" or "1h 05m".
QString PlayClock(qint64 active_ms) {
    const qint64 minutes = active_ms / 60000;
    return minutes < 60 ? QStringLiteral("%1m").arg(minutes)
                        : QStringLiteral("%1h %2m").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0'));
}

QString DayText(const QString& day, bool year);

/// How long a game was played here and when last, in place of its reading figures.
QString PlayedText(qint64 active_ms, const QString& day) {
    QStringList said;
    if (active_ms >= 60000) {
        said.append(PlayClock(active_ms));
    }
    said.append(day.isEmpty() ? QStringLiteral("NOT PLAYED") : QStringLiteral("LAST PLAYED ") + DayText(day, true));
    return said.join(QStringLiteral(" · "));
}

/// Formats an ISO date ("YYYY-MM-DD") as "YYYY/MM/DD", or "MM/DD" when `year` is false.
QString DayText(const QString& day, bool year) {
    if (day.size() < 10) {
        return QStringLiteral("- -");
    }
    return (year ? day.left(4) + QLatin1Char('/') : QString()) + day.mid(5, 2) + QLatin1Char('/') + day.mid(8, 2);
}

/// The Settings page's rows. A slider has a key in the shared settings' "steam" (the Steam
/// Controller without Steam, which every reader app plays itself on Windows), its ends and
/// its step; a switch there has a key and no ends.
struct SettingRow {
    const char* name;
    const char* about;
    const char* key; ///< In "steam"; null for a row of Furoshiki's own
    double low, high, step, normal;
    /// The settings page it stands on (SettingSections).
    const char* section;
    /// Whose it is: 0 this window's, by its name; else the program's (SetSettingValue says it,
    /// SetSettingStep changes it): 1 a switch or a choice (Enter goes on to the next), 2
    /// something Enter opens, 3 a number (the arrows only), 4 a group: Enter shows the rows
    /// under it or puts them away.
    int host;
    /// Stands behind its page's "More" row: what few change.
    bool more;
    /// The group it is in, by its row's name; the group's rows stand right after it.
    const char* group{};
};
constexpr SettingRow SettingRows[] = {
    {"Popup theme", "", nullptr, 0, 0, 0, 0, "Popup", 1, false},
    {"Customise the popup", "", nullptr, 0, 0, 0, 0, "Popup", 2, false},
    {"Corner radius", "", nullptr, 0, 0, 0, 0, "Popup", 1, false},
    {"How solid", "", nullptr, 0, 0, 0, 0, "Popup", 1, false},
    {"Group: Size", "", nullptr, 0, 0, 0, 0, "Popup", 4, false},
    {"Text size", "", nullptr, 0, 0, 0, 0, "Popup", 3, false, "Group: Size"},
    {"Fit height to entry", "", nullptr, 0, 0, 0, 0, "Popup", 1, false, "Group: Size"},
    {"Height, at most", "", nullptr, 0, 0, 0, 0, "Popup", 3, true, "Group: Size"},
    {"Maximum width", "", nullptr, 0, 0, 0, 0, "Popup", 3, true, "Group: Size"},
    {"Group: Style files", "", nullptr, 0, 0, 0, 0, "Popup", 4, false},
    {"Import style", "", nullptr, 0, 0, 0, 0, "Popup", 2, true, "Group: Style files"},
    {"Export style", "", nullptr, 0, 0, 0, 0, "Popup", 2, true, "Group: Style files"},
    // What a click or the pointer on the game's text does.
    {"Group: Looking up", "", nullptr, 0, 0, 0, 0, "Popup", 4, false},
    {"Click words in the game's text", "", nullptr, 0, 0, 0, 0, "Popup", 1, false, "Group: Looking up"},
    {"Look up by pointing", "", nullptr, 0, 0, 0, 0, "Popup", 1, false, "Group: Looking up"},
    {"Pointer hover delay", "", nullptr, 0, 0, 0, 0, "Popup", 1, false, "Group: Looking up"},
    {"Close after", "", nullptr, 0, 0, 0, 0, "Popup", 3, true, "Group: Looking up"},
    {"Close when the pointer leaves", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Looking up"},
    {"Text replacements", "", nullptr, 0, 0, 0, 0, "Popup", 2, true, "Group: Looking up"},
    {"Group: Highlights", "", nullptr, 0, 0, 0, 0, "Popup", 4, false},
    {"Mark the word looked up", "", nullptr, 0, 0, 0, 0, "Popup", 1, false, "Group: Highlights"},
    {"Mark colour", "", nullptr, 0, 0, 0, 0, "Popup", 1, false, "Group: Highlights"},
    {"Highlight words not in Anki", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Highlights"},
#ifndef READER_NO_EXPLAIN
    {"Explain with", "", nullptr, 0, 0, 0, 0, "Popup", 1, false},
#endif
    {"More", "", nullptr, 0, 0, 0, 0, "Popup", 0, false},
    {"Group: Definitions", "", nullptr, 0, 0, 0, 0, "Popup", 4, false},
    {"Definition layout", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Definitions"},
    {"Meanings before \"more\"", "", nullptr, 0, 0, 0, 0, "Popup", 3, true, "Group: Definitions"},
    {"Collapse dictionaries", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Definitions"},
    {"Hide meanings", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Definitions"},
    {"Hide grammar tags", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Definitions"},
    {"Group: Word details", "", nullptr, 0, 0, 0, 0, "Popup", 4, false},
    {"Pitch accent", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Word details"},
    {"Frequency", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Word details"},
    {"Lookup count", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Word details"},
    {"Character portraits", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Word details"},
    {"Group: Word audio", "", nullptr, 0, 0, 0, 0, "Popup", 4, false},
    {"Word audio", "", nullptr, 0, 0, 0, 0, "Popup", 1, true, "Group: Word audio"},
    {"Offline word audio", "", nullptr, 0, 0, 0, 0, "Popup", 2, true, "Group: Word audio"},
    {"Audio sources", "", nullptr, 0, 0, 0, 0, "Popup", 2, true, "Group: Word audio"},
    {"Add button's corner", "", nullptr, 0, 0, 0, 0, "Popup", 1, true},
    {"Anki", "", nullptr, 0, 0, 0, 0, "Anki", 2, false},
    {"Group: Audio on cards", "", nullptr, 0, 0, 0, 0, "Anki", 4, false},
    {"Line audio", "", nullptr, 0, 0, 0, 0, "Anki", 1, false, "Group: Audio on cards"},
    {"Cut the clip to the voice", "", nullptr, 0, 0, 0, 0, "Anki", 1, false, "Group: Audio on cards"},
    {"Keep the game's audio", "", nullptr, 0, 0, 0, 0, "Anki", 1, true, "Group: Audio on cards"},
    {"Session audio", "condensed voices quit immersion listening", nullptr, 0, 0, 0, 0, "Anki", 1, true, "Group: Audio on cards"},
    {"Clip, at most", "", nullptr, 0, 0, 0, 0, "Anki", 3, true, "Group: Audio on cards"},
    {"Start the clip earlier by", "", nullptr, 0, 0, 0, 0, "Anki", 3, true, "Group: Audio on cards"},
    {"Often looked up", "Words without a card yet", nullptr, 0, 0, 0, 0, "Anki", 2, false},
    {"Lines before, in {context}", "", nullptr, 0, 0, 0, 0, "Anki", 3, false},
    {"More", "", nullptr, 0, 0, 0, 0, "Anki", 0, false},
    {"Group: Screenshots", "", nullptr, 0, 0, 0, 0, "Anki", 4, false},
    {"Pictures kept", "", nullptr, 0, 0, 0, 0, "Anki", 3, true, "Group: Screenshots"},
    {"Picture width, at most", "", nullptr, 0, 0, 0, 0, "Anki", 3, true, "Group: Screenshots"},
    {"Picture format", "", nullptr, 0, 0, 0, 0, "Anki", 1, true, "Group: Screenshots"},
    {"Crop pictures to", "", nullptr, 0, 0, 0, 0, "Anki", 1, true, "Group: Screenshots"},
    {"Reading mode", "popup game scripts hooks OCR Anki dictionaries statistics", nullptr, 0, 0, 0, 0, "Library", 0, false},
    {"Add a title", "", nullptr, 0, 0, 0, 0, "Library", 0, false},
    {"Add a texthooker title", "websocket clipboard textractor", nullptr, 0, 0, 0, 0, "Library", 0, false},
    {"Hook a console game", "lunahook agent hook emulator", nullptr, 0, 0, 0, 0, "Library", 0, false},
    // Where Find box art and the Game scripts page look (art_fetch.h, Sources).
    {"Sort by", "", nullptr, 0, 0, 0, 0, "Library", 0, false},
    {"Library layout", "", nullptr, 0, 0, 0, 0, "Library", 0, false},
    {"Game titles", "", nullptr, 0, 0, 0, 0, "Library", 0, false},
    {"Show games", "", nullptr, 0, 0, 0, 0, "Library", 0, false},
    {"Show supported games not in the library", "missing games scripts", nullptr, 0, 0, 0, 0, "Library", 0, false},
    {"Group: Game folders", "", nullptr, 0, 0, 0, 0, "Library", 4, false},
    {"Find game folders", "", nullptr, 0, 0, 0, 0, "Library", 0, false, "Group: Game folders"},
    {"Game folders", "", nullptr, 0, 0, 0, 0, "Library", 0, false, "Group: Game folders"},
    // Found by the search only: it opens the Saves page (GoToSetting), which has no rows of this table.
    {"Save folders", "", nullptr, 0, 0, 0, 0, "Saves", 0, false},
#ifndef READER_NO_DEV_FEATURES
    {"Save state at each choice", "go back branch", nullptr, 0, 0, 0, 0, "Saves", 0, false},
#endif
    // Found by the search only: it opens the Dictionaries page, whose toolbar has the switch.
    {"Import several dictionaries at once", "parallel several", nullptr, 0, 0, 0, 0, "Dictionaries", 0, false},
    // Found by the search only: each opens the OCR page (GoToSetting) at its tab.
    {"Games read by OCR", "", nullptr, 0, 0, 0, 0, "OCR", 0, false},
    {"Read games without a game script", "", nullptr, 0, 0, 0, 0, "OCR", 0, false},
    {"OCR engine", "meikiocr VOCR6 OneOCR Screen AI Google Lens download", nullptr, 0, 0, 0, 0, "OCR", 0, false},
#ifndef HOME_PUBLIC
    {"OCR service", "", nullptr, 0, 0, 0, 0, "OCR", 0, false},
#endif
    {"Group: Box art", "", nullptr, 0, 0, 0, 0, "Library", 4, false},
    {"Set box art", "", nullptr, 0, 0, 0, 0, "Library", 0, false, "Group: Box art"},
    {"Set box art for supported games not in library", "missing games", nullptr, 0, 0, 0, 0, "Library", 0, false, "Group: Box art"}, // only while those are shown (RowAbsent)
    {"Box art from VNDB", "", nullptr, 0, 0, 0, 0, "Library", 0, false, "Group: Box art"},
    {"Box art from public collections", "", nullptr, 0, 0, 0, 0, "Library", 0, false, "Group: Box art"},
    {"Box art from ScreenScraper", "", nullptr, 0, 0, 0, 0, "Library", 0, false, "Group: Box art"},
    {"ScreenScraper account", "", nullptr, 0, 0, 0, 0, "Library", 0, false, "Group: Box art"},
    {"More", "", nullptr, 0, 0, 0, 0, "Library", 0, false},
    {"Read again what the reader apps say", "", nullptr, 0, 0, 0, 0, "Library", 0, true},
    {"Map the controller", "", nullptr, 0, 0, 0, 0, "Controls", 2, false},
    {"Controller layout", "", nullptr, 0, 0, 0, 0, "Controls", 1, false},
    {"Buttons shown in games", "console controller letters icons prompts", nullptr, 0, 0, 0, 0, "Controls", 1, false},
    {"Set up this controller again", "", nullptr, 0, 0, 0, 0, "Controls", 2, false},
    {"Group: Pointer", "", nullptr, 0, 0, 0, 0, "Controls", 4, false},
    {"Pointer button: press once", "", nullptr, 0, 0, 0, 0, "Controls", 1, false, "Group: Pointer"},
    {"Pointer speed", "", nullptr, 0, 0, 0, 0, "Controls", 3, false, "Group: Pointer"},
    {"Frame the character pointed at", "", nullptr, 0, 0, 0, 0, "Controls", 1, true, "Group: Pointer"},
    {"Pointer jumps to each new line", "", nullptr, 0, 0, 0, 0, "Controls", 1, true, "Group: Pointer"},
    {"Group: Lookup mode", "", nullptr, 0, 0, 0, 0, "Controls", 4, false},
    {"Lookup mode with", "", nullptr, 0, 0, 0, 0, "Controls", 1, false, "Group: Lookup mode"},
    {"Lookup mode mark", "", nullptr, 0, 0, 0, 0, "Controls", 1, false, "Group: Lookup mode"},
    {"Lookup mode hints", "", nullptr, 0, 0, 0, 0, "Controls", 1, false, "Group: Lookup mode"},
    {"Frequency threshold for Lookup mode", "frequency limit rank rare", nullptr, 0, 0, 0, 0, "Controls", 3, true, "Group: Lookup mode"},
    {"D-pad frequency threshold for Lookup mode", "frequency limit rank rare particles", nullptr, 0, 0, 0, 0, "Controls", 3, true, "Group: Lookup mode"},
    {"Reviews threshold for Lookup mode", "Anki limit known mature next new", nullptr, 0, 0, 0, 0, "Controls", 3, true, "Group: Lookup mode"},
#ifndef HOME_PUBLIC
    {"Show controller input", "buttons pressed lookup mode", nullptr, 0, 0, 0, 0, "Controls", 1, true, "Group: Lookup mode"},
#endif
    {"More", "", nullptr, 0, 0, 0, 0, "Controls", 0, false},
    {"Play by touch", "", nullptr, 0, 0, 0, 0, "Controls", 1, true},
    {"Outline what can be clicked", "", nullptr, 0, 0, 0, 0, "Controls", 1, true},
#if defined(_WIN32) || (defined(__linux__) && !defined(__ANDROID__))
    // Trackpad settings via the Steam pad bridge (steam_pad.h): Steam Controller on Windows and
    // Steam Deck on Linux when launched under Steam. Shown once one was found (RowUnused).
    {"Group: Trackpad", "", nullptr, 0, 0, 0, 0, "Controls", 4, false},
    {"Trackpad speed", "", "sensitivity", 0.2, 3.0, 0.1, 1.0, "Controls", 0, false, "Group: Trackpad"},
    {"Trackpad acceleration", "", "acceleration", 0.0, 2.0, 0.25, 1.0, "Controls", 0, true, "Group: Trackpad"},
    {"Scroll speed", "", "scroll", 0.2, 3.0, 0.1, 1.0, "Controls", 0, true, "Group: Trackpad"},
    {"Pointer rolls on", "", "trackball", 0, 0, 0, 1, "Controls", 0, true, "Group: Trackpad"},
    {"Glide length", "", "glide", 0.25, 2.0, 0.25, 1.0, "Controls", 0, true, "Group: Trackpad"},
    {"Pad ticks", "", "haptics", 0, 0, 0, 1, "Controls", 0, true, "Group: Trackpad"},
    {"Tick strength", "", "tick_strength", 0.0, 3.0, 0.25, 1.0, "Controls", 0, true, "Group: Trackpad"},
    {"Click strength", "", "click_strength", 0.0, 3.0, 0.25, 1.0, "Controls", 0, true, "Group: Trackpad"},
    // Trackpad haptic feedback settings (Steam Controller and Steam Deck).
#endif
    // Keyboard shortcuts reference (controller bindings are on the Controls page).
    {"Game's d-pad", "Arrow keys", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Game's confirm button", "Space", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Game's face buttons", "Z, X, A, S", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Game's L1 and R1", "Q, W", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Game's L2 and R2", "1, 2", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Game's L3 and R3", "3, 4", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Game's Start and Select", "Enter, Backspace", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"A card of the sentence", "Ctrl+D", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"A card of the word looked up", "Ctrl+W", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Play word audio", "Ctrl+P · Controller: L3", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Copy the word or definition", "Ctrl+C · Mouse: right click", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Go through a word's dictionaries", "Controller: D-pad left and right, B opens or closes", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Take the last card back", "Ctrl+Z", nullptr, 0, 0, 0, 0, "Keys", 0, false},
#ifndef READER_NO_EXPLAIN
    {"Explain the line", "Ctrl+E", nullptr, 0, 0, 0, 0, "Keys", 0, false},
#endif
    {"Backlog", "Ctrl+H", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Pause the game", "Ctrl+G", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Pause the reading clock", "Ctrl+T", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Next choice", "Ctrl+N", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Lookup mode", "Controller: Select", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Read the on-request boxes (OCR)", "Ctrl+Shift+R", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Guide's next step over the game", "Ctrl+Shift+G · Select+L1", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Tick the guide's step shown", "Ctrl+Shift+N · Select+R1", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Previous guide step", "Ctrl+Shift+B", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Reader menu", "F1 · Right-click", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Menu over the game", "Esc · Guide button", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Settings", "F2", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Find a setting", "/ in Settings", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Full screen", "F11", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Next look", "F4 in Library", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Sort the shelf", "S", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Find box art", "F on a game", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Quick save", "F5 in a game", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Quick load", "F8 in a game", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    {"Quit Furoshiki", "Ctrl+Q", nullptr, 0, 0, 0, 0, "Keys", 0, false},
    // Display: how the program and the games look and sound.
    {"Look", "", nullptr, 0, 0, 0, 0, "Display", 0, false},
    {"Background", "animated dots tea cycle sencha genmaicha hojicha vermilion sakura indigo", nullptr, 0, 0, 0, 0, "Display", 0, false},
    {"Menu text size", "accessibility larger font", nullptr, 0, 0, 0, 0, "Display", 0, false},
    {"Reduce motion", "accessibility animations", nullptr, 0, 0, 0, 0, "Display", 0, false},
    {"Translucent overlays", "", nullptr, 0, 0, 0, 0, "Display", 0, false},
    {"Icon", "", nullptr, 0, 0, 0, 0, "Display", 0, false},
    {"CRT picture", "scan lines television monitor retro", nullptr, 0, 0, 0, 0, "Display", 4, false},
    {"Backlog font", "", nullptr, 0, 0, 0, 0, "Display", 1, false},
    {"Picture scroll colours", "backlog session export colours paper theme", nullptr, 0, 0, 0, 0, "Display", 1, false},
    {"Group: Window", "", nullptr, 0, 0, 0, 0, "Display", 4, false},
    {"Full screen", "", nullptr, 0, 0, 0, 0, "Display", 0, false, "Group: Window"},
    {"Window size", "monitor remember", nullptr, 0, 0, 0, 0, "Display", 0, false, "Group: Window"},
    {"Fit window to game", "aspect ratio", nullptr, 0, 0, 0, 0, "Display", 0, false, "Group: Window"},
    {"Menu sounds", "", nullptr, 0, 0, 0, 0, "Display", 0, false},
    // Statistics: reading clock, goals, in-game stats, and storage.
    {"Pause the reading clock", "", nullptr, 0, 0, 0, 0, "Statistics", 1, false},
    {"Idle after", "", nullptr, 0, 0, 0, 0, "Statistics", 3, false},
    {"Tidy reading time", "", nullptr, 0, 0, 0, 0, "Statistics", 2, false},
    {"Statistics management", "delete remove session day", nullptr, 0, 0, 0, 0, "Statistics", 2, false},
    {"Restore deleted statistics", "undo delete", nullptr, 0, 0, 0, 0, "Statistics", 2, false}, // only while there are any
    {"Export statistics", "csv json save spreadsheet", nullptr, 0, 0, 0, 0, "Statistics", 2, false},
    {"Daily goal", "", nullptr, 0, 0, 0, 0, "Statistics", 0, false},
    {"Show statistics tab", "", nullptr, 0, 0, 0, 0, "Statistics", 0, false},
    {"Group: Reading stats", "", nullptr, 0, 0, 0, 0, "Statistics", 4, false},
    {"Session line over the game", "", nullptr, 0, 0, 0, 0, "Statistics", 1, false, "Group: Reading stats"},
    {"Session line's look", "", nullptr, 0, 0, 0, 0, "Statistics", 1, false, "Group: Reading stats"},
    {"Reading stats period", "", nullptr, 0, 0, 0, 0, "Statistics", 1, false, "Group: Reading stats"},
    {"Show daily goal", "", nullptr, 0, 0, 0, 0, "Statistics", 1, false, "Group: Reading stats"},
    {"Reading stats size", "", nullptr, 0, 0, 0, 0, "Statistics", 3, false, "Group: Reading stats"},
    {"Statistics folder", "", nullptr, 0, 0, 0, 0, "Statistics", 2, false},
#ifdef HOME_TRACKER // the study tracker is the dev line's (CMakeLists.txt): no row where nothing asks it
    {"Study tracker", "", nullptr, 0, 0, 0, 0, "Statistics", 2, false},
#endif
    // Integrations: sync, external services, and text input/output.
#ifndef READER_NO_SAVE_SYNC
    {"Save sync", "", nullptr, 0, 0, 0, 0, "Integrations", 0, false},
#endif
#ifndef HOME_PUBLIC
    {"Home server's services", "", nullptr, 0, 0, 0, 0, "Integrations", 2, false},
#endif
    {"RetroAchievements", "achievements hardcore", nullptr, 0, 0, 0, 0, "Integrations", 4, false},
    {"RetroAchievements username", "", nullptr, 0, 0, 0, 0, "Integrations", 2, false, "RetroAchievements"},
    {"RetroAchievements token", "", nullptr, 0, 0, 0, 0, "Integrations", 2, false, "RetroAchievements"},
    {"RetroAchievements hardcore mode", "", nullptr, 0, 0, 0, 0, "Integrations", 1, false, "RetroAchievements"},
    {"Sign in to RetroAchievements", "password login", nullptr, 0, 0, 0, 0, "Integrations", 2, false, "RetroAchievements"},
    {"Sign out of RetroAchievements", "logout", nullptr, 0, 0, 0, 0, "Integrations", 2, false, "RetroAchievements"},
    {"Group: Jiten", "", nullptr, 0, 0, 0, 0, "Integrations", 4, false},
    {"Jiten API key", "account list", nullptr, 0, 0, 0, 0, "Integrations", 2, false, "Group: Jiten"},
    {"Send characters read to Jiten", "progress", nullptr, 0, 0, 0, 0, "Integrations", 1, false, "Group: Jiten"},
    {"Discord status", "", nullptr, 0, 0, 0, 0, "Integrations", 1, false},
    {"Lines address", "", nullptr, 0, 0, 0, 0, "Integrations", 0, false},
    {"Copy each line to the clipboard", "", nullptr, 0, 0, 0, 0, "Integrations", 1, false},
#ifndef READER_NO_TEXT_SERVER
    {"Group: Text server", "", nullptr, 0, 0, 0, 0, "Integrations", 4, false},
    {"Text server", "", nullptr, 0, 0, 0, 0, "Integrations", 1, false, "Group: Text server"},
    {"Text server's port", "", nullptr, 0, 0, 0, 0, "Integrations", 3, false, "Group: Text server"},
    {"Other devices may connect", "", nullptr, 0, 0, 0, 0, "Integrations", 1, false, "Group: Text server"},
    {"Text server's format", "", nullptr, 0, 0, 0, 0, "Integrations", 1, false, "Group: Text server"},
    {"Speaker's name before the line", "", nullptr, 0, 0, 0, 0, "Integrations", 1, false, "Group: Text server"},
#endif
    // About: updates, diagnostics, licences, setup, and quit.
    {"Update", "", nullptr, 0, 0, 0, 0, "About", 2, false},
    {"Version", "", nullptr, 0, 0, 0, 0, "About", 0, false},
    {"Share log", "", nullptr, 0, 0, 0, 0, "About", 0, false},
    {"Export settings", "backup save", nullptr, 0, 0, 0, 0, "About", 2, false},
    {"Import settings", "restore load", nullptr, 0, 0, 0, 0, "About", 2, false},
    {"Open-source licences", "", nullptr, 0, 0, 0, 0, "About", 0, false},
    {"Setup", "", nullptr, 0, 0, 0, 0, "About", 0, false},
    {"Exit", "", nullptr, 0, 0, 0, 0, "About", 0, false},
    // The Developer label-renaming page has been removed from all builds, though existing custom
    // labels in program/labels.json are still loaded.
};
constexpr int SettingCount = static_cast<int>(sizeof(SettingRows) / sizeof(SettingRows[0]));

/// What stands for a file in a card's cover: this and an icon's key.

bool IsSetting(int row, const char* name) {
    return row >= 0 && row < SettingCount && qstrcmp(SettingRows[row].name, name) == 0;
}

/// The shelf's settings pages, in their order.
constexpr const char* SettingSections[] = {"Library", "Popup", "Anki", "Controls", "Keys", "Display", "Statistics", "Integrations", "About"};

/// Display labels for settings rows where the UI text differs from the internal table key.
/// Internal keys remain stable for code, persisted settings, and tests. Ambiguous keys shared
/// across pages are qualified as "Page/Name". Custom overrides in program/labels.json take
/// precedence over this table.
struct RowLabel {
    const char* name;
    const char* label;
};
constexpr RowLabel RowLabels[] = {
    // The groups; the switch a group is named after is "Enabled" in it.
    {"Group: Size", "Size"},
    {"Group: Style files", "Style files"},
    {"Group: Looking up", "Looking up words"},
    {"Group: Highlights", "Highlights"},
    {"Group: Definitions", "Definitions"},
    {"Group: Word details", "Word details"},
    {"Group: Word audio", "Word audio"},
    {"Word audio", "Play"},
    {"Group: Audio on cards", "Audio on cards"},
    {"Group: Screenshots", "Screenshots"},
    {"Group: Game folders", "Game folders"},
    {"Library/Game folders", "All consoles"},
    {"Consoles/Anki", "Anki"},
    {"Group: Box art", "Box art"},
    {"Group: Pointer", "Pointer"},
    {"Group: Lookup mode", "Lookup mode"},
    {"Group: Trackpad", "Trackpad"},
    {"Group: Window", "Window"},
    {"Group: Reading stats", "Reading stats over the game"},
    {"Group: Text server", "Text server"},
    {"Text server", "Enabled"},
    {"Reading stats period", "Period"},
    {"Reading stats size", "Size"},
    {"Click words in the game's text", "Click to look up"},
    {"Look up by pointing", "Look up on hover"},
    {"Mark the word looked up", "Highlight looked-up word"},
    {"Mark colour", "Highlight colour"},
    {"Explain with", "Explain lines with"},
    {"Play by touch", "Click to advance"},
    {"Outline what can be clicked", "Outline clickable text"},
    {"Session line over the game", "Enabled"},
    {"Session line's look", "Style"},
    {"Pause the reading clock", "Pause stats"},
    {"Idle after", "Idle timeout"},
    {"Tidy reading time", "Recalculate reading time"},
    {"Statistics management", "Manage statistics"},
    {"Popup theme", "Style"},
    {"Customise the popup", "Popup editor"},
    {"Corner radius", "Corners"},
    {"How solid", "Opacity"},
    {"Height, at most", "Maximum height"},
    {"Meanings before \"more\"", "Definitions before \"more\""},
    {"Close after", "Auto-close after"},
    {"Close when the pointer leaves", "Close when pointer leaves"},
    {"Add button's corner", "Add to Anki button position"},
    {"Anki", "Anki setup"},
    {"Line audio", "Card audio"},
    {"Cut the clip to the voice", "Trim audio to the voice"},
    {"Lines before, in {context}", "Context lines"},
    {"Keep the game's audio", "Record game audio"},
    {"Session audio", "Save condensed audio after quitting"},
    {"Picture scroll colours", "Reading log background"},
    {"Clip, at most", "Maximum clip length"},
    {"Start the clip earlier by", "Clip lead-in"},
    {"Pictures kept", "Screenshots kept"},
    {"Picture width, at most", "Maximum screenshot width"},
    {"Picture format", "Screenshot format"},
    {"Crop pictures to", "Crop screenshots to"},
    {"Add a title", "Add game"},
    {"Add a texthooker title", "Add game from texthooker"},
    {"Hook a console game", "Console text hooks"},
    {"Show supported games not in the library", "Supported games not in library"},
    {"Import several dictionaries at once", "Faster imports"},
    {"Games read by OCR", "OCR games"},
    {"Read games without a game script", "Auto-OCR unscripted games"},
    {"Lines address", "Texthooker address"},
    {"Copy each line to the clipboard", "Copy lines to clipboard"},
    {"Text server's port", "Port"},
    {"Other devices may connect", "Allow other devices"},
    {"Text server's format", "Format"},
    {"Speaker's name before the line", "Include speaker name"},
    {"Read again what the reader apps say", "Refresh library"},
    {"Map the controller", "Button mapping"},
    {"Set up this controller again", "Re-run controller setup"},
    {"Lookup mode with", "Trigger"},
    {"Lookup mode mark", "Mark"},
    {"Lookup mode hints", "Hints"},
    {"Frequency threshold for Lookup mode", "Skip words more common than"},
    {"D-pad frequency threshold for Lookup mode", "D-pad skips words more common than"},
    {"Reviews threshold for Lookup mode", "Skip words reviewed at least"},
    {"Pointer button: press once", "Pointer button toggles"},
    {"Frame the character pointed at", "Highlight character under pointer"},
    {"Pointer jumps to each new line", "Move pointer to new lines"},
    {"Pointer rolls on", "Trackball glide"},
    {"Pad ticks", "Trackpad haptics"},
    {"Tick strength", "Haptic tick strength"},
    {"Click strength", "Haptic click strength"},
    {"Game's d-pad", "D-pad in games"},
    {"Game's confirm button", "Confirm in games"},
    {"Game's face buttons", "Face buttons (bottom, right, left, top)"},
    {"Game's L1 and R1", "L1 and R1 in games"},
    {"Game's L2 and R2", "L2 and R2 in games"},
    {"Game's L3 and R3", "L3 and R3 in games"},
    {"Game's Start and Select", "Start and Select in games"},
    {"A card of the sentence", "Add sentence card"},
    {"A card of the word looked up", "Add word card"},
    {"Go through a word's dictionaries", "Switch dictionaries"},
    {"Take the last card back", "Undo last card"},
    {"Explain the line", "Explain line"},
    {"Pause the game", "Pause game"},
    {"Next choice", "Skip to next choice"},
    {"Read the on-request boxes (OCR)", "Read text now"},
    {"Guide's next step over the game", "Show guide step"},
    {"Tick the guide's step shown", "Check off guide step"},
    {"Reader menu", "Game menu › Reading"},
    {"Menu over the game", "Game menu"},
    {"Find a setting", "Search settings"},
    {"Next look", "Next theme"},
    {"Sort the shelf", "Sort library"},
    {"Look", "Theme"},
    {"CRT picture", "CRT filter"},
    {"Home server's services", "Home server"},
    {"Update", "Check for updates"},
    {"Often looked up", "Lookup records"},
    {"Exit", "Quit Furoshiki"},
    {"About/Setup", "Run setup again"},
    {"Group: Jiten", "Jiten"},
    {"Jiten API key", "API key"},
    {"Send characters read to Jiten", "Send characters read"},
    {"RetroAchievements username", "Username"},
    {"RetroAchievements token", "API token"},
    {"RetroAchievements hardcore mode", "Hardcore mode"},
    {"Sign in to RetroAchievements", "Sign in"},
    {"Sign out of RetroAchievements", "Sign out"},
};

/// The label a row has by itself: RowLabels', else its name.
QString OwnLabel(const QString& page, const QString& name) {
    const QString full = page + QLatin1Char('/') + name;
    for (const RowLabel& each : RowLabels) {
        if (full == QLatin1String(each.name)) {
            return QString::fromUtf8(each.label);
        }
    }
    for (const RowLabel& each : RowLabels) {
        if (name == QLatin1String(each.name)) {
            return QString::fromUtf8(each.label);
        }
    }
    return name;
}

/// The row whose setting makes this one do nothing just now, so that it is left off its page
/// meanwhile (HomeWindow::SetRowIdle); empty for a row that does something.
std::function<QString(const QString& name)>& RowIdle() {
    static std::function<QString(const QString&)> idle;
    return idle;
}

bool Idle(int index) {
    return RowIdle() && !RowIdle()(QString::fromLatin1(SettingRows[index].name)).isEmpty();
}

/// Whether a controller with trackpads that this program plays was found (SteamPad::Found).
bool& PadsFound() {
    static bool found = false;
    return found;
}

/// Whether a row is left out of the settings: the trackpads' without one, Reading mode's own outside an edition, and what
/// reading alone uses while Reading mode is off.
bool RowUnused(const SettingRow& row) {
    if (!PadsFound() && (qstrcmp(row.name, "Group: Trackpad") == 0 || qstrcmp(row.group, "Group: Trackpad") == 0)) {
        return true;
    }
    const QString name = QString::fromLatin1(row.name);
    if (name == QStringLiteral("Reading mode")) {
        return !TheEdition().present;
    }
    if (ReadingMode()) {
        return false;
    }
    static const QSet<QString> sections{QStringLiteral("Popup"), QStringLiteral("Anki"), QStringLiteral("Dictionaries"),
                                        QStringLiteral("OCR"), QStringLiteral("Statistics")};
    static const QSet<QString> names{
        QStringLiteral("Add a title"), QStringLiteral("Add a texthooker title"), QStringLiteral("Hook a console game"), QStringLiteral("Show games"), QStringLiteral("Show supported games not in the library"), QStringLiteral("Set box art for supported games not in library"), QStringLiteral("Read again what the reader apps say"),
        QStringLiteral("Pointer button: press once"), QStringLiteral("Pointer speed"), QStringLiteral("Lookup mode with"),
        QStringLiteral("Lookup mode mark"), QStringLiteral("Lookup mode hints"), QStringLiteral("Frequency threshold for Lookup mode"),
        QStringLiteral("D-pad frequency threshold for Lookup mode"), QStringLiteral("Show controller input"),
        QStringLiteral("Reviews threshold for Lookup mode"), QStringLiteral("Frame the character pointed at"),
        QStringLiteral("Pointer jumps to each new line"), QStringLiteral("Play by touch"), QStringLiteral("Outline what can be clicked"),
        QStringLiteral("A card of the sentence"), QStringLiteral("A card of the word looked up"), QStringLiteral("Play word audio"),
        QStringLiteral("Go through a word's dictionaries"), QStringLiteral("Take the last card back"), QStringLiteral("Explain the line"),
        QStringLiteral("Backlog"), QStringLiteral("Pause the reading clock"), QStringLiteral("Next choice"), QStringLiteral("Lookup mode"),
        QStringLiteral("Read the on-request boxes (OCR)"), QStringLiteral("Guide's next step over the game"),
        QStringLiteral("Tick the guide's step shown"), QStringLiteral("Reader menu"), QStringLiteral("Backlog font"), QStringLiteral("Picture scroll colours"),
        QStringLiteral("Home server's services"), QStringLiteral("Lines address"), QStringLiteral("Copy each line to the clipboard"),
        QStringLiteral("Text server"), QStringLiteral("Text server's port"), QStringLiteral("Other devices may connect"),
        QStringLiteral("Text server's format"), QStringLiteral("Speaker's name before the line"), QStringLiteral("Setup")};
    return sections.contains(QString::fromLatin1(row.section)) || names.contains(name);
}

/// The groups open on the settings pages, by their rows' names.
QSet<QString>& OpenGroups() {
    static QSet<QString> open;
    return open;
}

/// The row of the group a row is in, or -1.
int GroupOfSetting(int index) {
    if (SettingRows[index].group == nullptr) {
        return -1;
    }
    while (--index >= 0 && SettingRows[index].host != 4) {
    }
    return index;
}

/// Whether a group stands on its page: it has at least two rows, those left off meanwhile counted
/// too, so that turning off what the others wait for does not take the group away. With one, that
/// row stands on the page by itself. (The CRT filter's rows are the program's.)
bool GroupShown(int group) {
    int used = IsSetting(group, "CRT picture") ? 2 : 0;
    for (int i = group + 1; i < SettingCount && SettingRows[i].group != nullptr; ++i) {
        used += RowUnused(SettingRows[i]) ? 0 : 1;
    }
    return used >= 2;
}

/// Returns whether `SettingRows[index]` is visible on the page `section`.
bool SettingShown(int index, const QString& section, bool more) {
    const SettingRow& row = SettingRows[index];
    if (section != QLatin1String(row.section)) {
        return false;
    }
    if (RowUnused(row)) {
        return false;
    }
    if (Idle(index)) {
        return false;
    }
    if (row.host == 4 && !GroupShown(index)) {
        return false;
    }
    if (const int group = GroupOfSetting(index); group >= 0 && GroupShown(group) &&
                                                 !OpenGroups().contains(QString::fromLatin1(SettingRows[group].name))) {
        return false;
    }
    // On desktop all rows on a page are shown directly, so "More" toggle rows are omitted.
    Q_UNUSED(more);
    return qstrcmp(row.name, "More") != 0;
}

/// The daily goal's steps: off, then every 500 characters.
constexpr int GoalStep = 500, GoalMost = 50000;

/// Whether every key the page takes is written to the log (with where it came from): while a
/// file "trace-keys" is in the shared folder's "program" folder (a controller that doubles keys).
bool TraceKeys() {
    static const bool on = QFileInfo::exists(SharedFolder() + QStringLiteral("/program/trace-keys"));
    return on;
}

/// Whether the time each frame and each key takes is written to the log: while a file
/// "trace-frames" is in the shared folder's "program" folder (scrolling that lags).
bool TraceFrames() {
    static const bool on = QFileInfo::exists(SharedFolder() + QStringLiteral("/program/trace-frames"));
    return on;
}

/// The frames' times while traced, and how long a key waited for the frame that shows it.
struct FrameTrace {
    QElapsedTimer since;
    qint64 key_waiting{-1}; ///< When the first key not yet shown came (ns), or -1
    QList<double> frames, waits;

    void Key() {
        if (!since.isValid()) {
            since.start();
        }
        if (key_waiting < 0) {
            key_waiting = since.nsecsElapsed();
        }
    }
    void Frame(double ms, const char* what) {
        if (!since.isValid()) {
            since.start();
        }
        frames.append(ms);
        double wait = -1;
        if (key_waiting >= 0) {
            wait = (since.nsecsElapsed() - key_waiting) / 1e6;
            waits.append(wait);
            key_waiting = -1;
        }
        qInfo("frame %.1f ms%s%s", ms, what, wait >= 0 ? qPrintable(QStringLiteral(", a key %1 ms before").arg(wait, 0, 'f', 1)) : "");
    }
    void Summary() {
        const auto line = [](const char* name, QList<double> v) {
            if (v.isEmpty()) {
                return;
            }
            std::sort(v.begin(), v.end());
            double sum = 0;
            for (const double x : v) {
                sum += x;
            }
            qInfo("%s: %lld, mean %.1f ms, median %.1f, 90th %.1f, most %.1f", name, static_cast<long long>(v.size()), sum / v.size(),
                  v[v.size() / 2], v[std::min<qsizetype>(v.size() - 1, v.size() * 9 / 10)], v.last());
        };
        line("frames", frames);
        line("key to its frame", waits);
        frames.clear();
        waits.clear();
    }
};

FrameTrace& Trace() {
    static FrameTrace trace;
    return trace;
}

/// Whether the system asks for less motion (Windows: its animations are off).
bool SystemWantsStillness() {
#ifdef _WIN32
    BOOL animate = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0)) {
        return animate == FALSE;
    }
#endif
    return false;
}

/// The library's layouts, in the order of shelf/layout.
QStringList LayoutNames() {
    return {QStringLiteral("Spine shelf"), QStringLiteral("Case stage"), QStringLiteral("Cover flow"),
            QStringLiteral("Shelf Neo"), QStringLiteral("Stage Neo"), QStringLiteral("Flow Neo")};
}

/// The menu text sizes' names, in MenuText::Sizes' order.
QStringList MenuTextNames() {
    return {QStringLiteral("Normal"), QStringLiteral("Large"), QStringLiteral("Extra large")};
}

} // namespace

void HomeWindow::PlaceFirst() {
    // The control scripts use a fixed canvas for their clicks and screenshots.
    if (QGuiApplication::platformName() != QStringLiteral("offscreen") &&
        !qEnvironmentVariableIsSet("READER_DESKTOP_CONTROL")) {
        sizing.PlaceFirst(window());
    }
}

HomeWindow::HomeWindow(QWidget* parent) : QWidget(parent) {
    setWindowTitle(QStringLiteral("Furoshiki"));
    setMinimumSize(QSize(960, 540).boundedTo(QGuiApplication::primaryScreen() != nullptr ? QGuiApplication::primaryScreen()->availableSize() : QSize(960, 540)));
    resize(1280, 720);
    if (parent == nullptr) {
        PlaceFirst();
    }
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true); // the pointer shows what it is over
    SetRowIdle({});
    AskCard::Theme() = [this](QWidget* over) { return AskColours(over); };
    AskCard::Sound() = [this](int which) {
        static constexpr Sound all[] = {Sound::Move, Sound::Select, Sound::Back, Sound::Refuse};
        sounds.Play(all[std::clamp(which, 0, 3)]);
    };
    refresh_soon.setSingleShot(true);
    refresh_soon.setInterval(60);
    connect(&refresh_soon, &QTimer::timeout, this, [this] { Refresh(); });
    // Where the system lists no windows (not Windows), the program's own stands in for one.
    // While the wizard that lists the windows is open, as it looked before that.
    Windows::SetOwn(QStringLiteral("Furoshiki"), [this] { return wizard_on ? own_picture : grab().toImage(); });
    QSettings settings;
    sound_on = settings.value(QStringLiteral("sounds"), true).toBool();
    // Until chosen, in a window; full screen where the start script asks it (the Steam Deck's,
    // READER_HOME_FULL_SCREEN=1: under gamescope the screen is the game's).
    full_screen = settings.value(QStringLiteral("full_screen"), qEnvironmentVariableIntValue("READER_HOME_FULL_SCREEN") == 1).toBool();
#ifdef _WIN32
    const bool windowed_as_it_comes = true; // a desk with a monitor
#else
    const bool windowed_as_it_comes = false;
#endif
    games_windowed = settings.value(QStringLiteral("games_windowed"), windowed_as_it_comes).toBool();
    ReaderUi::SetReducedMotion(settings.value(QStringLiteral("look/reduced_motion"), SystemWantsStillness()).toBool());
    MenuText::chosen = std::clamp(settings.value(QStringLiteral("look/menu_text"), 0).toInt(), 0, static_cast<int>(MenuText::Sizes.size()) - 1);
    sounds.SetEnabled(sound_on);
    clock.start();
    Reload();
    ShelfLoad();
    Clamp();
    connect(&ticker, &QTimer::timeout, this, &HomeWindow::Step);
    EnableOcr();
    ticker.setTimerType(Qt::PreciseTimer); // a coarse timer's frames come unevenly
    ticker.start(16);
    Pace(frame_cost);
    connect(&child, &QProcess::finished, this, [this] { Finished(); });
    // The trackpads' settings are there once a controller with them was found.
    PadsFound() = pad.Found();
    connect(&pad, &SteamPad::FoundChanged, this, [this] {
        PadsFound() = pad.Found();
        SettingsChanged();
    });
    // The controller's buttons arrive from the thread that reads it.
    connect(&pad, &SteamPad::KeyPressed, this, [this](int key) {
        if (TraceKeys()) {
            qInfo("key from the Steam Controller: %s", qPrintable(QKeySequence(key).toString()));
        }
        if (AreaPadOn()) {
            return; // its buttons and sticks go to AreaPad
        }
        Key(key);
    }, Qt::QueuedConnection);
    connect(&child, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            const QString what = running;
            running.clear();
            TellPlaying({});
            ShowAsSet();
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("Couldn't start %1: %2").arg(what, child.errorString()));
        }
    });
}

HomeWindow::~HomeWindow() {
    RowIdle() = {};
}

void HomeWindow::SetRowIdle(std::function<QString(const QString& row)> idle) {
    RowIdle() = [this, idle = std::move(idle)](const QString& row) -> QString {
        const auto on = [this](const char* key) {
            return shared.value(QStringLiteral("steam")).toObject().value(QLatin1String(key)).toBool(true);
        };
        if (row == QStringLiteral("Glide length") && !on("trackball")) {
            return QStringLiteral("Pointer rolls on");
        }
        if ((row == QStringLiteral("Tick strength") || row == QStringLiteral("Click strength")) && !on("haptics")) {
            return QStringLiteral("Pad ticks");
        }
        if (row == QStringLiteral("ScreenScraper account") && !Art::LoadSources().screenscraper) {
            return QStringLiteral("Box art from ScreenScraper");
        }
        if (row == QStringLiteral("Show daily goal") && DailyGoal() == 0) {
            return QStringLiteral("Daily goal");
        }
        return idle ? idle(row) : QString();
    };
}

void HomeWindow::Changed() {
    update();
}

void HomeWindow::ShowAsSet() {
    // The window this page is in: itself, or the one program's window (main_window.h).
    QWidget* top = window();
    if (full_screen && !window_forced) {
        if (!top->isFullScreen()) {
            was_maximized = top->isMaximized(); // Qt forgets it in full screen
        }
        top->showFullScreen();
    } else if (top->isMaximized() || (top->isFullScreen() && was_maximized)) {
        top->showMaximized();
    } else {
        top->showNormal();
    }
}

void HomeWindow::ReloadKeepingChoice() {
    // What is chosen, by what it is rather than where it is: the order changes as games are
    // read (the last read first) and as apps add consoles.
    QList<Item> items = Items();
    const QString label = items.isEmpty() ? QString() : items[axis_choice].label;
    QHash<QString, QString> games; // a console's label -> the chosen game's app and ID
    for (const Item& item : items) {
        if (item.kind == Item::System) {
            const QList<Game> list = GamesOf(item.system);
            const int row = row_choice.value(item.label);
            if (row >= 0 && row < list.size()) {
                games.insert(item.label, list[row].app + QLatin1Char('\n') + list[row].id + QLatin1Char('\n') + list[row].path);
            }
        }
    }
    Reload();
    items = Items();
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].label == label) {
            axis_choice = i;
        }
        if (items[i].kind == Item::System && games.contains(items[i].label)) {
            const QList<Game> list = GamesOf(items[i].system);
            for (int row = 0; row < list.size(); ++row) {
                if (list[row].app + QLatin1Char('\n') + list[row].id + QLatin1Char('\n') + list[row].path ==
                    games.value(items[i].label)) {
                    row_choice[items[i].label] = row;
                }
            }
        }
    }
    // Every page's row within its rows, not only the one shown.
    for (const Item& item : items) {
        if (row_choice.contains(item.label)) {
            int& row = row_choice[item.label];
            row = std::clamp(row, 0, std::max(0, static_cast<int>(Rows(item).size()) - 1));
        }
    }
    Clamp();
}

void HomeWindow::Reload() {
    library = Load(SharedFolder());
    hooks_to_try.clear();
    for (const Lines::Title& title : Lines::Load(SharedFolder()).titles) {
        if (title.by == QStringLiteral("ocr") && !Lines::CanRead(title, QStringLiteral("hook")) && title.hooks != QStringLiteral("try") && HookTry::CanTry(title)) {
            hooks_to_try.insert(title.id);
        }
    }
    games_of.clear();
    ForgetMissing();
    // This computer's reading into the shared statistics folder, then every other device's
    // reading out of it (shared_stats.h).
    {
        const QString folder = SharedStats::Folder();
        SharedStats::WriteOwn(folder, SharedStats::Record(library));
        shared_devices = SharedStats::AddOthers(library, folder);
        // A goal set on another device since this one last set its own.
        const SharedStats::Goals goals = SharedStats::ReadGoals(folder);
        QSettings settings;
        if (goals.written > settings.value(QStringLiteral("stats/goals_written"), 0).toLongLong()) {
            settings.setValue(QStringLiteral("stats/goal"), goals.daily);
            settings.setValue(QStringLiteral("stats/weekly_goal"), goals.weekly);
            settings.setValue(QStringLiteral("stats/monthly_goal"), goals.monthly);
            settings.setValue(QStringLiteral("stats/yearly_goal"), goals.yearly);
            settings.setValue(QStringLiteral("stats/goals_written"), goals.written);
            goal_cache.reset();
        }
    }
    shelf_stale = true;
    tracker_asked = 0; // asked again, as the files are read again
    resume_notes = ResumeNotes(ds_saves ? ds_saves() : QString()); // the games quit with their place kept (MainWindow::StopGame)
    resume_discs.clear();
    for (auto note = resume_notes.cbegin(); note != resume_notes.cend(); ++note) {
        const QString file = note.key().section(QLatin1Char('\n'), 1);
        const QString key = Home::ResumeNote::KeptDiscKey(file);
        const QString kept = QSettings().value(key).toString();
        if (kept.isEmpty() || !QFileInfo::exists(kept)) {
            continue;
        }
        DiscNote& disc = resume_discs[key];
        disc.file = ResumePathKey(kept);
        if (disc.file == file) {
            disc.id = note.key().section(QLatin1Char('\n'), 0, 0);
            disc.saved_ms = note.value();
        }
    }
    resume_states.reset();
    title_readings.clear();
    shared = LoadShared(SharedFolder());
    pad.SetTuning(TuningOf(shared.value(QStringLiteral("steam")).toObject()));
    // Pictures whose file is as it was stay: reading them all again is a pause that shows.
    covers.removeIf([](const auto& each) { return each->stamp != StampOf(each.key()); });
    art_missing.clear();
    ForgetShapes();
    // Covers the library lacks, looked for once the reading of files has settled.
    if (missing_art_timer == nullptr) {
        missing_art_timer = new QTimer(this);
        missing_art_timer->setSingleShot(true);
        missing_art_timer->setInterval(5000);
        connect(missing_art_timer, &QTimer::timeout, this, &HomeWindow::FetchMissingArt);
    }
    missing_art_timer->start();
}

QStringList HomeWindow::Systems() const {
    QStringList out;
    for (const App& app : library.apps) {
        for (const Game& game : app.games) {
            if (!out.contains(game.system)) {
                out.append(game.system);
            }
        }
    }
    return out;
}

QList<HomeWindow::Item> HomeWindow::Items() const {
    QList<Item> items;
    for (const QString& system : Systems()) {
        items.append({Item::System, ShortSystem(library, system), system});
    }
    // The settings by what they are for, the consoles' among them.
    for (const char* section : SettingSections) {
        const QString name = QString::fromLatin1(section);
        if (!ReadingMode() && (name == QStringLiteral("Popup") || name == QStringLiteral("Anki") || name == QStringLiteral("Statistics"))) {
            continue;
        }
        items.append({Item::Settings, name.toUpper(), name});
        if (name == QStringLiteral("Library") && dictionaries != nullptr && ReadingMode()) {
            // Dedicated Dictionaries settings page (home_dictionaries.inc).
            items.append({Item::Dictionaries, QStringLiteral("DICTIONARIES"), QStringLiteral("Dictionaries")});
        }
        if (name == QStringLiteral("Library") && scripts != nullptr && ReadingMode()) {
            // Dedicated Game scripts settings page covering scripts, names, and box art (home_dictionaries.inc).
            items.append({Item::Scripts, QStringLiteral("GAME SCRIPTS"), QStringLiteral("Game scripts")});
        }
        if (name == QStringLiteral("Library") && cores != nullptr) {
            // Settings › Cores, before Saves and OCR: what plays each system, installed and updated here
            // (core_shelf.h), and each core's options.
            items.append({Item::Cores, QStringLiteral("CORES"), QStringLiteral("Cores")});
        }
        if (name == QStringLiteral("Library") && saves_panel) {
            // Settings › Saves: save states, the games' saves, and save sync (saves_panel.h).
            items.append({Item::Saves, QStringLiteral("SAVES"), QStringLiteral("Saves")});
        }
        if (name == QStringLiteral("Library") && ocr_panel && ReadingMode()) {
            // Settings › OCR: the games read by OCR and where OCR runs (ocr_panel.h).
            items.append({Item::Ocr, QStringLiteral("OCR"), QStringLiteral("OCR")});
        }
        if (name == QStringLiteral("Library") && !consoles.isEmpty() && play != nullptr) {
            items.append({Item::Consoles, QStringLiteral("CONSOLES"), {}});
        }
    }
    return items;
}

QList<Game> HomeWindow::GamesOf(const QString& system) const {
    if (const auto known = games_of.constFind(system); known != games_of.constEnd()) {
        return *known;
    }
    // A game the program plays itself (its file "reader-home-<console>") and an app lists too
    // is one row: the program's, with what was read of it in the app added to its figures.
    const auto own = [](const Game& game) { return game.app.startsWith(QStringLiteral("reader-home-")); };
    QList<Game> out;
    for (const Game& game : library.games) {
        if (game.system == system && own(game)) {
            out.append(game);
        }
    }
    for (const Game& game : library.games) {
        if (game.system != system || own(game)) {
            continue;
        }
        bool merged = false;
        for (Game& kept : out) {
            if (own(kept) && kept.id == game.id && !game.id.isEmpty()) {
                kept.chars += game.chars;
                kept.active_ms += game.active_ms;
                kept.last_day = std::max(kept.last_day, game.last_day);
                if (kept.cover.isEmpty()) {
                    kept.cover = game.cover;
                }
                merged = true;
                break;
            }
        }
        if (!merged) {
            out.append(game);
        }
    }
    // The last read first, as the library has them.
    std::stable_sort(out.begin(), out.end(), [](const Game& a, const Game& b) { return a.last_day > b.last_day; });
    games_of.insert(system, out);
    return out;
}

QList<HomeWindow::Row> HomeWindow::Rows(const Item& item) {
    QList<Row> rows;
    switch (item.kind) {
    case Item::System:
        for (const Game& game : GamesOf(item.system)) {
            rows.append({game.title, {}, {}, -1});
        }
        break;
    case Item::Consoles: {
        // The settings for playing (play_settings.h): for all consoles, or where one differs.
        const QString console = LayerConsole();
        const QString game = LayerGame();
        // A core's options (the shelf's Settings › Cores) are the core's layer, or every core's
        // (Default settings), with no row to choose it; a value names the layer it comes from
        // only when it is not its own.
        const bool core_mode = CoreOptionsMode();
        const bool valid_layer = console_layer > 0 && console_layer <= consoles.size();
        const QString layer_name = !valid_layer ? QStringLiteral("ALL CONSOLES") : consoles[console_layer - 1].name;
        if (!core_mode) {
            rows.append({QStringLiteral("Settings for"), QStringLiteral(""), layer_name, -1});
            rows.last().steps = true;
            rows.last().sign = Sign::List;
        }
        if (console.isEmpty()) {
            // Folders of games of any console: each file goes to the console it is a game of.
            const QStringList folders = play->Folders(QStringLiteral("all"));
            rows.append({QStringLiteral("Game folders"), {},
                         folders.isEmpty() ? QStringLiteral("NONE") : QString::number(folders.size()), -1});
            rows.last().sign = Sign::Opens;
        }
        if (!console.isEmpty()) {
            const QList<ConsoleGame> games = console_games.value(console);
            rows.append({QStringLiteral("Game"),
                         games.isEmpty() ? QStringLiteral("NO GAMES FOUND")
                                         : QStringLiteral("%1 GAMES").arg(games.size()),
                         game.isEmpty() ? QStringLiteral("ALL GAMES") : games[console_game - 1].title, -1});
            rows.last().steps = true;
            rows.last().sign = Sign::List;
            const QStringList folders = play->Folders(console);
            rows.append({QStringLiteral("Game folders"), {},
                         folders.isEmpty() ? QStringLiteral("NONE") : QString::number(folders.size()), -1});
            rows.last().sign = Sign::Opens;
            const ConsoleSetup setup = console_setup ? console_setup(console) : ConsoleSetup{};
            rows.append({QStringLiteral("System files"), QDir::toNativeSeparators(setup.system_folder).toUpper(),
                         setup.ready ? QStringLiteral("READY") : setup.status.toUpper(), -1, setup.ready});
            rows.last().sign = Sign::Opens;
            // What reads its games' text: installed from the console's published list.
            rows.append({QStringLiteral("Game scripts"), {}, {}, -1});
            rows.last().sign = Sign::Opens;
        }
        for (const PlaySetting& setting : LayerSettings()) {
            if (setting.kind == PlaySetting::Group) {
                // How many it has while closed (as More says), and how many are changed here.
                int changed = 0;
                if (valid_layer) {
                    for (const PlaySetting& inside : ConsoleSettings()) {
                        changed += inside.group == setting.group && play->IsSet(inside.key, console, game) ? 1 : 0;
                    }
                }
                const bool open = console_group == setting.group;
                const int inside = static_cast<int>(setting.high);
                rows.append({setting.label, changed > 0 ? QStringLiteral("%1 CHANGED").arg(changed) : QString(),
                             inside == 1 ? QStringLiteral("1 SETTING") : QStringLiteral("%1 SETTINGS").arg(inside), -1, !open});
                rows.last().nest = open ? 2 : 1;
                continue;
            }
            const QString label = setting.label.isEmpty() ? CommonLabel(setting.key) : setting.label;
            QString meta;
            bool dim = false;
            bool yours = false;
            QString value;
            if (core_mode) {
                // Said beside the value: where an inherited one comes from, and on every core's
                // layer which cores have their own.
                if (console.isEmpty()) {
                    yours = play->IsSet(setting.key);
                    value = play->Value(setting, {}).value;
                    dim = !yours;
                    QStringList changing;
                    for (const PlayConsole& one : std::as_const(consoles)) {
                        if (play->IsSet(setting.key, one.key)) {
                            changing.append(ShortSystem(library, one.name).toUpper());
                        }
                    }
                    meta = changing.isEmpty() ? QString() : QStringLiteral("CHANGED FOR ") + changing.join(QStringLiteral(", "));
                } else {
                    const PlaySettings::Resolved resolved = play->Value(setting, console, game);
                    const PlaySettings::Layer own = game.isEmpty() ? PlaySettings::Layer::Console : PlaySettings::Layer::Game;
                    value = resolved.value;
                    yours = resolved.from == own;
                    dim = !yours;
                    meta = resolved.from == PlaySettings::Layer::All       ? QStringLiteral("DEFAULT SETTINGS")
                           : resolved.from == PlaySettings::Layer::Console && !game.isEmpty() ? CoreSystem(console_layer).toUpper()
                                                                                                 : QString();
                }
                rows.append({label, meta, setting.Shown(value), -1, dim, yours});
                rows.last().steps = setting.kind != PlaySetting::Text;
                rows.last().sign = SignOf(setting);
                rows.last().on = value == QStringLiteral("1");
                rows.last().nest = !setting.group.isEmpty() && setting.group == console_group ? 3 : 0;
                continue;
            }
            if (!game.isEmpty()) {
                const PlaySettings::Resolved resolved = play->Value(setting, console, game);
                value = resolved.value;
                dim = resolved.from != PlaySettings::Layer::Game;
                meta = resolved.from == PlaySettings::Layer::Game ? QStringLiteral("THIS GAME") : QStringLiteral("CONSOLE SETTING");
            } else if (console.isEmpty()) {
                const bool set = play->IsSet(setting.key);
                value = play->Value(setting, {}).value; // all consoles' layer, or the core's own
                meta = set ? QStringLiteral("ALL CONSOLES") : QStringLiteral("DEFAULT");
                dim = !set;
            } else {
                const PlaySettings::Resolved resolved = play->Value(setting, console);
                value = resolved.value;
                dim = resolved.from != PlaySettings::Layer::Console;
                if (!setting.Common()) {
                    meta = resolved.from == PlaySettings::Layer::Console ? layer_name : QStringLiteral("%1 · DEFAULT").arg(layer_name);
                } else if (resolved.from == PlaySettings::Layer::Console) {
                    meta = layer_name;
                } else {
                    meta = QStringLiteral("ALL CONSOLES");
                }
            }
            rows.append({label, meta, setting.Shown(value), -1, dim});
            rows.last().steps = true;
            rows.last().sign = SignOf(setting);
            rows.last().on = value == QStringLiteral("1");
            rows.last().nest = !setting.group.isEmpty() && setting.group == console_group ? 3 : 0;
        }
        // The open group's last setting ends the line that joins its settings to it.
        for (int i = static_cast<int>(rows.size()) - 1; i >= 0; --i) {
            if (rows[i].nest == 3) {
                rows[i].nest = 4;
                break;
            }
        }
        break;
    }
    case Item::Dictionaries:
    case Item::Scripts:
    case Item::Cores:
    case Item::Saves:
    case Item::Ocr:
        break; // a list of its own (dictionary_panel.h, scripts_panel.h, cores_panel.h, saves_panel.h, ocr_panel.h)
    case Item::Settings:
        for (const SettingLine& line : SettingLines(item)) {
            const int i = line.setting;
            const bool opened = more_open.contains(item.system);
            const SettingRow& setting = SettingRows[i];
            const QString name = QString::fromLatin1(setting.name);
            QString value;
            if (line.sub >= 0) {
                // One of the program's rows under a group.
                const SubRow one = sub_rows[name].rows().value(line.sub);
                rows.append({one.name, {}, one.value, -1, !one.own});
                rows.last().nest = 3;
                rows.last().sign = Sign::Opens;
                continue;
            }
            if (setting.host == 4) {
                const bool open = OpenGroups().contains(name);
                rows.append({name, {}, GroupSaid(i), i});
                rows.last().nest = open ? 2 : 1;
                continue;
            }
            if (name == QStringLiteral("More")) {
                // How many stand behind it; opened, the way to put them away again.
                int behind = 0;
                for (int other = 0; other < SettingCount; ++other) {
                    behind += SettingRows[other].more && item.system == QLatin1String(SettingRows[other].section) ? 1 : 0;
                }
                rows.append({opened ? QStringLiteral("Less") : QStringLiteral("More"), {},
                             opened ? QString() : QStringLiteral("+%1").arg(behind), i, true});
                continue;
            }
            if (qstrcmp(setting.section, "Keys") == 0) {
                // The keys that are a setting or a controller's buttons say them as they are now
                // (Settings, Controls; the controller in the hand's own words).
                const bool asked = name == QStringLiteral("Lookup mode") || name == QStringLiteral("Guide's next step over the game") ||
                                   name == QStringLiteral("Tick the guide's step shown");
                const QString set = asked && setting_value ? setting_value(name) : QString();
                rows.append({name, {}, set.isEmpty() ? QString::fromUtf8(setting.about) : set, i});
                continue;
            }
            value = SettingSaid(i);
            // Show Steam Controller connection status as metadata on the first trackpad row.
            QString meta;
            if (setting.key != nullptr && qstrcmp(setting.key, "sensitivity") == 0) {
                meta = pad.Describe().toUpper();
            }
            // Mark rows that differ from their default value (either a modified trackpad setting
            // or a host setting with an explicit override stored).
            rows.append({name, meta, value, i, false, RowChanged(i)});
            Row& made = rows.last();
            made.sign = SignOf(i);
            made.on = value.startsWith(QStringLiteral("ON"));
            made.steps = made.sign == Sign::Switch || made.sign == Sign::List || made.sign == Sign::Number || (made.sign == Sign::Typed && NumberOf(i));
            if (const int group = GroupOfSetting(i); group >= 0 && OpenGroups().contains(QString::fromLatin1(SettingRows[group].name)) &&
                                                     !item.system.isEmpty() && GroupShown(group)) {
                rows.last().nest = 3;
            }
        }
        // A group's last row ends the line that joins its rows to it.
        for (int i = 0; i < rows.size(); ++i) {
            if (rows[i].nest == 3 && (i + 1 == rows.size() || rows[i + 1].nest != 3)) {
                rows[i].nest = 4;
            }
        }
        break;
    }
    return rows;
}

QString HomeWindow::SettingSaid(int i) {
    const SettingRow& setting = SettingRows[i];
    const QString name = QString::fromLatin1(setting.name);
    QString value;
    if (name == QStringLiteral("Daily goal")) {
        value = DailyGoal() > 0 ? CountText(DailyGoal()) : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Restore deleted statistics")) {
        value = QStringLiteral("%1 CHARACTERS").arg(CountText(deleted_chars));
    } else if (setting.key != nullptr) {
        value = setting.step != 0 ? QStringLiteral("%1%").arg(std::lround(Slide(i, 0) * 100))
                                  : (Slide(i, 0) != 0 ? QStringLiteral("ON") : QStringLiteral("OFF"));
    } else if (name == QStringLiteral("Look")) {
        value = ShelfThemeName();
    } else if (name == QStringLiteral("Library layout")) {
        value = LayoutNames().value(shelf_layout).toUpper();
    } else if (name == QStringLiteral("Background")) {
        for (const auto& [key, said] : Backgrounds()) {
            value = key == BackgroundShown() ? said.toUpper() : value;
        }
    } else if (name == QStringLiteral("Show statistics tab")) {
        value = show_stats_tab ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Menu text size")) {
        value = MenuTextNames()[MenuText::chosen].toUpper();
    } else if (name == QStringLiteral("Reduce motion")) {
        value = ReaderUi::ReducedMotion() ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Translucent overlays")) {
        value = overlay_blur ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Version")) {
        value = QStringLiteral(FUROSHIKI_VERSION);
    } else if (name == QStringLiteral("Icon")) {
        value = IconLabel(ChosenIcon()).toUpper();
    } else if (name == QStringLiteral("Menu sounds")) {
        value = sound_on ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Full screen")) {
        value = window()->isFullScreen() ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Window size")) {
        value = sizing.Remember() ? QStringLiteral("REMEMBER LAST SIZE") : QStringLiteral("AUTOMATIC");
    } else if (name == QStringLiteral("Fit window to game")) {
        value = sizing.AutomaticFit() ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Sort by")) {
        value = SortNames().value(SortFirst());
    } else if (name == QStringLiteral("Game titles")) {
        value = JapaneseTitles() ? QStringLiteral("JAPANESE FIRST") : QStringLiteral("ENGLISH FIRST");
    } else if (name == QStringLiteral("Reading mode")) {
        value = ReadingMode() ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Show games")) {
        value = all_games ? QStringLiteral("ALL GAMES") : QStringLiteral("SCRIPTED ONLY");
    } else if (name == QStringLiteral("Show supported games not in the library")) {
        value = missing_on ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Game folders")) {
        // The folders added for games of any console (Core options' Default settings has the same).
        const qsizetype n = play != nullptr ? play->Folders(QStringLiteral("all")).size() : 0;
        value = n == 0 ? QStringLiteral("NONE") : QString::number(n);
    } else if (name == QStringLiteral("Find game folders")) {
        // On: how many of the usual places are here (FoundGameFolders), once looked through.
        value = !find_folders                 ? QStringLiteral("OFF")
                : found_folders.size() == 1   ? QStringLiteral("ON · 1 FOLDER")
                : !found_folders.isEmpty()    ? QStringLiteral("ON · %1 FOLDERS").arg(found_folders.size())
                                              : QStringLiteral("ON");
    } else if (name == QStringLiteral("Set box art") || name == QStringLiteral("Set box art for supported games not in library")) {
        const qsizetype missing = GamesWithoutArt(name == QStringLiteral("Set box art") ? ArtGames::Library : ArtGames::NotInLibrary).size();
        value = name != QStringLiteral("Set box art") && FindingArt() && !script_art_quiet
                    ? QStringLiteral("FINDING · %1 OF %2").arg(std::min(script_art_done + 1, script_art_total)).arg(script_art_total)
                : missing == 0 ? QString()
                               : QStringLiteral("%1 MISSING").arg(missing);
    } else if (name == QStringLiteral("Box art from VNDB")) {
        value = Art::LoadSources().vndb ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Box art from public collections")) {
        value = Art::LoadSources().collections ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Import several dictionaries at once")) {
        // The dictionary engine's import queue reads the same key (dictionary_shelf.cpp).
        value = QSettings().value(QStringLiteral("dictionaries/faster_imports"), true).toBool() ? QStringLiteral("ON") : QStringLiteral("OFF");
    } else if (name == QStringLiteral("Box art from ScreenScraper")) {
        const Art::Sources sources = Art::LoadSources();
        value = !sources.screenscraper ? QStringLiteral("OFF") : sources.ScreenScraperReady() ? QStringLiteral("ON") : QStringLiteral("ON · CREDENTIALS NEEDED");
    } else if (name == QStringLiteral("ScreenScraper account")) {
        const Art::Sources sources = Art::LoadSources();
        value = sources.ss_dev_id.isEmpty() ? QStringLiteral("NOT SET") : sources.ss_user.isEmpty() ? QStringLiteral("DEVELOPER ID ONLY") : sources.ss_user;
    } else if (name == QStringLiteral("Save sync")) {
        value = save_sync_state ? save_sync_state() : QStringLiteral("NONE");
    } else if (name == QStringLiteral("Lines address")) {
        value = Lines::Load(SharedFolder()).address;
    } else if (setting_value) {
        value = setting_value(name);
    }
    return value;
}

QString HomeWindow::GroupSaid(int i) {
    const QString name = QString::fromLatin1(SettingRows[i].name);
    if (name == QStringLiteral("CRT picture") || name == QStringLiteral("RetroAchievements")) {
        return setting_value ? setting_value(name) : QString();
    }
    if (name == QStringLiteral("Group: Game folders")) {
        // The folders added, for all consoles and for each.
        qsizetype n = play != nullptr ? play->Folders(QStringLiteral("all")).size() : 0;
        for (const PlayConsole& console : std::as_const(consoles)) {
            n += play != nullptr ? play->Folders(console.key).size() : 0;
        }
        return n == 0 ? QStringLiteral("NONE ADDED") : n == 1 ? QStringLiteral("1 FOLDER") : QStringLiteral("%1 FOLDERS").arg(n);
    }
    // The row a group is mostly about says its state while the group is closed too.
    static const QHash<QString, QString> about{
        {QStringLiteral("Group: Size"), QStringLiteral("Text size")},
        {QStringLiteral("Group: Highlights"), QStringLiteral("Mark the word looked up")},
        {QStringLiteral("Group: Word audio"), QStringLiteral("Word audio")},
        {QStringLiteral("Group: Audio on cards"), QStringLiteral("Line audio")},
        {QStringLiteral("Group: Box art"), QStringLiteral("Set box art")},
        {QStringLiteral("Group: Lookup mode"), QStringLiteral("Lookup mode with")},
        {QStringLiteral("Group: Reading stats"), QStringLiteral("Session line over the game")},
        {QStringLiteral("Group: Text server"), QStringLiteral("Text server")}};
    const QString row = about.value(name);
    for (int at = i + 1; !row.isEmpty() && at < SettingCount && SettingRows[at].group != nullptr; ++at) {
        if (row == QLatin1String(SettingRows[at].name)) {
            return SettingSaid(at);
        }
    }
    return {};
}

bool HomeWindow::RowAbsent(int index) const {
    return (deleted_chars <= 0 && IsSetting(index, "Restore deleted statistics")) ||
           (!missing_on && IsSetting(index, "Set box art for supported games not in library"));
}

QList<HomeWindow::SettingLine> HomeWindow::SettingLines(const Item& item) const {
    QList<SettingLine> lines;
    if (item.kind != Item::Settings) {
        return lines;
    }
    for (int i = 0; i < SettingCount; ++i) {
        if (RowAbsent(i)) {
            continue;
        }
        if (SettingShown(i, item.system, more_open.contains(item.system))) {
            lines.append({i, -1});
        }
        // After a group's last row, the program's rows under it.
        const bool last = i + 1 >= SettingCount || SettingRows[i + 1].group == nullptr;
        const int group = SettingRows[i].host == 4 ? i : GroupOfSetting(i);
        if (!last || group < 0 || item.system != QLatin1String(SettingRows[group].section)) {
            continue;
        }
        const QString name = QString::fromLatin1(SettingRows[group].name);
        if (const auto under = sub_rows.constFind(name); under != sub_rows.cend() && OpenGroups().contains(name)) {
            for (int sub = 0; sub < under->rows().size(); ++sub) {
                lines.append({group, sub});
            }
        }
    }
    return lines;
}

int HomeWindow::SettingOf(const Item& item, int row) const {
    const SettingLine line = SettingLines(item).value(row);
    return line.sub < 0 ? line.setting : -1;
}

HomeWindow::SettingLine HomeWindow::SubOf(const Item& item, int row) const {
    const SettingLine line = SettingLines(item).value(row);
    return line.sub >= 0 ? line : SettingLine{};
}

void HomeWindow::OpenGroup(const Item& item, int group, bool open) {
    const QString name = QString::fromLatin1(SettingRows[group].name);
    if (open == OpenGroups().contains(name)) {
        return;
    }
    if (open) {
        OpenGroups().insert(name);
    } else {
        OpenGroups().remove(name);
    }
    // The group's own row stays in hand.
    const QList<SettingLine> lines = SettingLines(item);
    for (int row = 0; row < lines.size(); ++row) {
        if (lines[row].setting == group && lines[row].sub < 0) {
            RowChoice(item) = row;
            // Opened near the page's end, the page goes on until the group's rows are seen.
            const bool under = row + 1 < lines.size() && (lines[row + 1].sub >= 0 || GroupOfSetting(lines[row + 1].setting) == group);
            int last = row;
            while (open && under && last + 1 < lines.size() &&
                   (lines[last + 1].sub >= 0 || GroupOfSetting(lines[last + 1].setting) == group)) {
                ++last;
            }
            pages_show_to = last;
        }
    }
    sounds.Play(Sound::Select);
    Changed();
}

int& HomeWindow::RowChoice(const Item& item) {
    return row_choice[item.label];
}

void HomeWindow::Clamp() {
    const QList<Item> items = Items();
    axis_choice = std::clamp(axis_choice, 0, static_cast<int>(items.size()) - 1);
    int& row = RowChoice(items[axis_choice]);
    row = std::clamp(row, 0, std::max(0, static_cast<int>(Rows(items[axis_choice]).size()) - 1));
}

const App* HomeWindow::AppOf(const QString& app) const {
    for (const App& candidate : library.apps) {
        if (candidate.app == app) {
            return &candidate;
        }
    }
    return nullptr;
}

HomeWindow::PictureStamp HomeWindow::StampOf(const QString& path) {
    const QFileInfo file(path);
    return file.exists() ? PictureStamp{file.lastModified().toMSecsSinceEpoch(), file.size()} : PictureStamp{};
}

QPixmap HomeWindow::Cover(const QString& path) {
    if (path.isEmpty()) {
        return {};
    }
    const auto found = covers.constFind(path);
    if (found != covers.constEnd()) {
        return found->picture;
    }
    const PictureStamp stamp = StampOf(path);
    QPixmap picture(path);
    // No larger than a large screen shows it.
    if (!picture.isNull() && (picture.width() > 1024 || picture.height() > 1024)) {
        picture = picture.scaled(1024, 1024, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    covers.insert(path, {picture, stamp});
    return picture;
}

QPointF HomeWindow::ToSheet(const QPointF& point) const {
    const double scale = std::min(width() / SheetW, height() / SheetH);
    return {(point.x() - (width() - SheetW * scale) / 2) / scale, (point.y() - (height() - SheetH * scale) / 2) / scale};
}

const std::array<int, 4>& HomeWindow::Goals() const {
    if (!goal_cache) {
        const QSettings settings;
        goal_cache = std::array<int, 4>{std::clamp(settings.value(QStringLiteral("stats/goal"), 0).toInt(), 0, GoalMost),
                                   std::clamp(settings.value(QStringLiteral("stats/weekly_goal"), 0).toInt(), 0, 500000),
                                   std::clamp(settings.value(QStringLiteral("stats/monthly_goal"), 0).toInt(), 0, 3000000),
                                   std::clamp(settings.value(QStringLiteral("stats/yearly_goal"), 0).toInt(), 0, 50000000)};
    }
    return *goal_cache;
}

int HomeWindow::DailyGoal() const {
    return Goals()[0];
}

void HomeWindow::SetDailyGoal(int characters) {
    QSettings().setValue(QStringLiteral("stats/goal"), std::clamp(characters, 0, GoalMost));
    goal_cache.reset();
    ShareGoals();
}

void HomeWindow::ShareGoals() const {
    // Every goal into the shared statistics folder, so the other devices take them too.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QSettings().setValue(QStringLiteral("stats/goals_written"), now);
    SharedStats::WriteGoals(SharedStats::Folder(), {DailyGoal(), WeeklyGoal(), MonthlyGoal(), YearlyGoal(), now});
}

int HomeWindow::WeeklyGoal() const {
    return Goals()[1];
}

void HomeWindow::SetWeeklyGoal(int characters) {
    QSettings().setValue(QStringLiteral("stats/weekly_goal"), std::clamp(characters, 0, 500000));
    goal_cache.reset();
    ShareGoals();
}

int HomeWindow::MonthlyGoal() const {
    return Goals()[2];
}

void HomeWindow::SetMonthlyGoal(int characters) {
    QSettings().setValue(QStringLiteral("stats/monthly_goal"), std::clamp(characters, 0, 3000000));
    goal_cache.reset();
    ShareGoals();
}

int HomeWindow::YearlyGoal() const {
    return Goals()[3];
}

void HomeWindow::SetYearlyGoal(int characters) {
    QSettings().setValue(QStringLiteral("stats/yearly_goal"), std::clamp(characters, 0, 50000000));
    goal_cache.reset();
    ShareGoals();
}

double HomeWindow::Slide(int row, int steps) {
    const SettingRow& setting = SettingRows[row];
    if (setting.key == nullptr) {
        return 0;
    }
    const QJsonObject steam = shared.value(QStringLiteral("steam")).toObject();
    if (setting.step == 0) { // a switch
        bool on = steam.value(QLatin1String(setting.key)).toBool(setting.normal != 0);
        if (steps != 0) {
            on = !on;
            SetSlide(row, on ? 1 : 0);
        }
        return on ? 1 : 0;
    }
    double value = steam.value(QLatin1String(setting.key)).toDouble(setting.normal);
    if (steps != 0) {
        value = Stepped(value, steps, setting.step, setting.low, setting.high);
        SetSlide(row, value);
    }
    return value;
}

void HomeWindow::SetSlide(int row, double value) {
    const SettingRow& setting = SettingRows[row];
    QJsonObject steam = shared.value(QStringLiteral("steam")).toObject();
    if (setting.step == 0) {
        steam.insert(QLatin1String(setting.key), value != 0);
    } else {
        steam.insert(QLatin1String(setting.key), std::clamp(value, setting.low, setting.high));
    }
    shared.insert(QStringLiteral("steam"), steam);
    pad.SetTuning(TuningOf(steam)); // felt here at once
    if (!SaveShared(SharedFolder(), shared)) {
        Say(QStringLiteral("Couldn't save settings to %1").arg(SharedFolder()));
    }
}

HomeWindow::ReadBy HomeWindow::HowRead(const Game& game) const {
    // A title of lines (line_titles.h) is read by another program or by OCR; a core's game by
    // one of Furoshiki's scripts, else by OCR where it is set to be.
    const QString way = Lines::WayOf(game.path);
    if (!way.isEmpty()) {
        return way == QStringLiteral("OCR") ? ReadBy::Ocr : ReadBy::Hook;
    }
    if (game.script) {
        return ReadBy::Script;
    }
    return ocr_games.contains(game.id) ? ReadBy::Ocr : ReadBy::None;
}

bool HomeWindow::ResumeStateKept(const Game& game) const {
    return ResumeStateNamed(game.path);
}

bool HomeWindow::ResumeStateNamed(const QString& name) const {
    if (name.isEmpty() || saves_panel == nullptr) {
        return false;
    }
    if (!resume_states) {
        resume_states = saves_panel->ResumeStates();
    }
    return resume_states->contains(name);
}

qint64 HomeWindow::ResumeSaved(const Game& game) const {
    if (game.id.isEmpty() || game.path.isEmpty() || resume_notes.isEmpty()) {
        return 0;
    }
    const QString file = ResumePathKey(game.path);
    // Another disc of the game was in last: the next start is with that one, unless the game
    // always starts from its install disc.
    if (const auto disc = resume_discs.isEmpty() ? resume_discs.constEnd() : resume_discs.constFind(Home::ResumeNote::KeptDiscKey(file));
        disc != resume_discs.constEnd() && disc->file != file && InstallDiscs::For(game.id.toStdString()) == nullptr) {
        return disc->saved_ms > 0 && ResumeStateNamed(disc->id) ? disc->saved_ms : 0;
    }
    const qint64 saved = resume_notes.value(game.id + QLatin1Char('\n') + file, 0);
    // A note whose state is gone (deleted on the Saves page, or by hand) marks nothing.
    return saved > 0 && ResumeStateKept(game) ? saved : 0;
}

QString HomeWindow::ReadSaid(const Game& game) const {
    if (IsMissing(game)) {
        return QStringLiteral("NOT IN LIBRARY");
    }
    if (missing_files.contains(game.path)) {
        return QStringLiteral("FILE NOT FOUND");
    }
    switch (HowRead(game)) {
    case ReadBy::Script:
        return QStringLiteral("FUROSHIKI SCRIPT");
    case ReadBy::Hook:
        return Lines::ReadByOf(game.path);
    case ReadBy::Ocr:
        return QStringLiteral("OCR");
    case ReadBy::None:
        break;
    }
    return QStringLiteral("NO SCRIPT");
}

QString HomeWindow::CoreShown(const Game& game) const {
    static const QString own = QStringLiteral("reader-home-");
    if (game.app.startsWith(own) && IsPcEngine(game.app.mid(own.size()))) {
        // core.json's name with what it is for in brackets, "name (games)", said as "NAME · GAMES".
        QString name = core_name ? core_name(game.app, game.path) : QString();
        if (name.isEmpty()) {
            return {};
        }
        name = name.trimmed();
        if (name.endsWith(QLatin1Char(')')) && name.contains(QStringLiteral(" ("))) {
            const qsizetype open = name.lastIndexOf(QStringLiteral(" ("));
            name = name.left(open) + QStringLiteral(" · ") + name.mid(open + 2).chopped(1);
        }
        return name.toUpper();
    }
    if (!Lines::WayOf(game.path).isEmpty() && SystemLabel(library, game.system) == QStringLiteral("PC")) {
        return QStringLiteral("STANDALONE");
    }
    return {};
}

QString HomeWindow::SystemShown(const Game& game, const QString& system) const {
    const QString shown = SystemLabel(library, system);
    const QString core = CoreShown(game);
    // A core with its engine's own name adds nothing to it.
    return core.isEmpty() || core.compare(shown, Qt::CaseInsensitive) == 0 ? shown : shown + QStringLiteral(" · ") + core;
}

QString HomeWindow::LayerConsole() const {
    return console_layer > 0 && console_layer <= consoles.size() ? consoles[console_layer - 1].key : QString();
}

QList<PlaySetting> HomeWindow::ConsoleSettings() const {
    QList<PlaySetting> out;
    for (const PlaySetting& setting : consoles[console_layer - 1].settings) {
        if (!setting.Hidden()) {
            out.append(setting);
        }
    }
    if (anki_decks.ask && ReadingMode()) {
        for (const PlaySetting& setting : AnkiSettings()) {
            if (setting.key != QStringLiteral("anki.scenes") || (anki_decks.scenes && anki_decks.scenes(LayerConsole()))) {
                out.append(setting);
            }
        }
    }
    return out;
}

void HomeWindow::AskAnkiSetting(const PlaySetting& setting) {
    if (play == nullptr || !anki_decks.ask) {
        return;
    }
    const QString console = LayerConsole();
    const QString game = LayerGame();
    const auto keep = [this, key = setting.key, console, game](const QString& value) {
        play->Set(key, value, console, game);
        play->Save();
        sounds.Play(Sound::Select);
        Changed();
    };
    if (setting.key != QStringLiteral("anki.deck")) {
        AskCard::Question ask;
        ask.title = QStringLiteral("Extra tags");
        ask.field = AskCard::Field::Line;
        ask.text = play->Value(setting, console, game).value;
        ask.hint = QStringLiteral("Separate tags with spaces");
        sounds.Play(Sound::Select);
        AskCard::Open(this, ask, [keep](const QString& typed) { keep(typed.simplified()); });
        return;
    }
    const QString usual = anki_decks.usual();
    QString own;
    if (!game.isEmpty()) {
        own = ReaderApp::CardBuilder::GameDeck(usual, console_games.value(console)[console_game - 1].title);
    }
    Say(QStringLiteral("Connecting to Anki…"));
    anki_decks.ask([this, keep, usual, own, setting, console, game](const QStringList& decks, const QString& problem) {
        if (LayerConsole() != console || LayerGame() != game) {
            return; // the page went on meanwhile
        }
        if (!problem.isEmpty()) {
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("Couldn't connect to Anki: %1").arg(problem));
            return;
        }
        Say({});
        // Unset, a game's deck is its console's where that has one, else Anki setup's.
        const QString inherited = game.isEmpty() ? QString() : play->Value(setting, console).value;
        QStringList said{usual.isEmpty() ? QStringLiteral("Same as Anki setup")
                                         : QStringLiteral("Same as Anki setup (%1)").arg(usual)};
        if (!inherited.isEmpty()) {
            said[0] = QStringLiteral("Same as %1 (%2)").arg(consoles[console_layer - 1].name, inherited);
        }
        const bool fresh = !own.isEmpty() && !decks.contains(own);
        if (fresh) {
            said.append(QStringLiteral("New deck: %1").arg(own));
        }
        const int first = static_cast<int>(said.size());
        said.append(decks);
        const QString now = play->Raw(setting.key, console, game);
        const qsizetype at = now.isEmpty() ? -1 : decks.indexOf(now);
        OpenChoices(QStringLiteral("Deck"), said, at >= 0 ? static_cast<int>(at) + first : 0, [this, keep, decks, own, fresh, first](int chosen) {
            if (chosen >= first) {
                keep(decks[chosen - first]);
            } else if (fresh && chosen == 1) {
                anki_decks.make(own, [this, keep, own](const QString& failed) {
                    if (failed.isEmpty()) {
                        keep(own);
                    } else {
                        sounds.Play(Sound::Refuse);
                        Say(QStringLiteral("Couldn't make the deck: %1").arg(failed));
                    }
                });
            } else {
                keep({});
            }
        }, {}, RowPlace());
    });
}

QList<PlaySetting> HomeWindow::LayerSettings() const {
    QList<PlaySetting> out;
    if (console_layer > 0 && console_layer <= consoles.size()) {
        const QList<PlaySetting> shown = ConsoleSettings();
        // The settings in no group, then a row for each group, its settings under it while open.
        const GroupedSettings grouped = Grouped(shown);
        out = grouped.loose;
        for (const auto& [name, inside] : grouped.groups) {
            PlaySetting head;
            head.key = QStringLiteral("group:") + name;
            head.label = name;
            head.group = name;
            head.kind = PlaySetting::Group;
            head.high = static_cast<double>(inside.size());
            out.append(head);
            if (name == console_group) {
                out.append(inside);
            }
        }
        return out;
    }
    // All consoles: every common setting some core understands, once (the first core's
    // description of it); a number goes only as far as every core takes it (internal resolution:
    // 8 on most, 4 on the PSP), so that a value set for all is one each console can use.
    QStringList keys;
    for (const PlayConsole& console : consoles) {
        for (const PlaySetting& setting : console.settings) {
            if (!setting.Common() || setting.Hidden()) {
                continue;
            }
            if (const qsizetype at = keys.indexOf(setting.key); at >= 0) {
                if (setting.kind == PlaySetting::Number && setting.high > setting.low) {
                    out[at].high = std::min(out[at].high, setting.high);
                }
                continue;
            }
            keys.append(setting.key);
            out.append(setting);
        }
    }
    return out;
}

void HomeWindow::ChangeConsoleSetting(int row, int steps, bool clear) {
    if (play == nullptr) {
        return;
    }
    if (row == 0) {
        if (steps == 0) {
            return;
        }
        const int n = static_cast<int>(consoles.size()) + 1;
        console_layer = ((console_layer + steps) % n + n) % n;
        console_game = 0;
        console_group.clear();
        sounds.Play(Sound::Move);
        Changed();
        return;
    }
    if (row == 1 && console_layer > 0) {
        const int n = static_cast<int>(console_games.value(LayerConsole()).size()) + 1;
        if (steps == 0 || n == 1) {
            return;
        }
        console_game = ((console_game + steps) % n + n) % n;
        sounds.Play(Sound::Move);
        Changed();
        return;
    }
    if (row < ConsoleHeadRows()) {
        return; // the folders and the system files take Enter and Backspace
    }
    const QList<PlaySetting> settings = LayerSettings();
    const int index = row - ConsoleHeadRows();
    if (index >= settings.size()) {
        return;
    }
    const PlaySetting& setting = settings[index];
    if (setting.kind == PlaySetting::Group) {
        // Right opens a group, left closes it; it has no value to reset.
        if (clear || steps == 0 || (steps > 0) == (console_group == setting.group)) {
            sounds.Play(Sound::Refuse);
            return;
        }
        ToggleConsoleGroup(setting.group, steps > 0);
        return;
    }
    const QString console = LayerConsole();
    const QString game = LayerGame();
    if (clear) {
        if (!play->IsSet(setting.key, console, game)) {
            sounds.Play(Sound::Refuse);
            return;
        }
        play->Clear(setting.key, console, game);
        sounds.Play(Sound::Select);
    } else {
        if (setting.kind == PlaySetting::Text) {
            sounds.Play(Sound::Refuse); // chosen with Enter
            return;
        }
        const QString now = play->Value(setting, console, game).value;
        const QString next = setting.Moved(now, steps);
        if (next == now && play->IsSet(setting.key, console, game)) {
            return;
        }
        play->Set(setting.key, next, console, game);
        sounds.Play(Sound::Move);
    }
    play->Save();
    Changed();
}

void HomeWindow::ToggleConsoleGroup(const QString& group, bool open) {
    console_group = open ? group : QString();
    // The rows above it change when another group closes: the row stays on this group's.
    const QList<PlaySetting> settings = LayerSettings();
    for (int i = 0; i < settings.size(); ++i) {
        if (settings[i].kind == PlaySetting::Group && settings[i].group == group) {
            row_choice.insert(Items()[axis_choice].label, ConsoleHeadRows() - ConsoleRowsHidden() + i);
            break;
        }
    }
    sounds.Play(Sound::Select);
    Changed();
}

QString HomeWindow::LayerGame() const {
    const QList<ConsoleGame> games = console_games.value(LayerConsole());
    return console_game > 0 && console_game <= games.size() ? games[console_game - 1].id : QString();
}

void HomeWindow::AskSystemFiles(const QString& console, const QString& title, const QString& note) {
    if (!console_setup) {
        return;
    }
    // Prompt for BIOS, firmware, or key files and copy them into the core's system directory.
    QString name = console.toUpper();
    for (const PlayConsole& one : std::as_const(consoles)) {
        name = one.key == console ? one.name : name;
    }
    const QString full = ConsoleFull(console, name);
    const ConsoleSetup setup = console_setup(console);
    const bool page = title == QStringLiteral("System files");
    const bool vita = console == QStringLiteral("psvita");
    const QString chooser_title = page ? QStringLiteral("Choose %1 system files").arg(full)
                                  : vita ? QStringLiteral("Choose the %1 firmware file").arg(full)
                                         : QStringLiteral("Choose the %1 BIOS file").arg(full);
    const auto add_files = [this, setup, chooser_title] {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
            Say(QStringLiteral("Couldn't open the file chooser: there is no display."));
            return;
        }
        const QStringList files = QFileDialog::getOpenFileNames(this, chooser_title, QDir::homePath());
        int copied = 0;
        QString failed;
        QDir().mkpath(setup.system_folder);
        for (const QString& file : files) {
            const QString base = QFileInfo(file).fileName();
            const QString target = setup.system_folder + QLatin1Char('/') + base;
            if (QFileInfo::exists(target)) {
                Say(QStringLiteral("%1 is already there.").arg(base));
                continue;
            }
            if (QFile::copy(file, target)) {
                ++copied;
            } else {
                failed = base;
            }
        }
        if (copied > 0) {
            sounds.Play(Sound::Select);
            Say((copied == 1 ? QStringLiteral("1 file added to %1.") : QStringLiteral("%1 files added to %2.").arg(copied)).arg(QDir::toNativeSeparators(setup.system_folder)));
        } else if (!failed.isEmpty()) {
            Say(QStringLiteral("Couldn't copy %1 to %2. Check folder permissions and try again.").arg(failed, QDir::toNativeSeparators(setup.system_folder)));
        }
        Changed();
    };
    // Asked for by a game that needs it: said as what it is.
    const QString add_label = page ? QStringLiteral("Add files…") : vita ? QStringLiteral("Add firmware file…") : QStringLiteral("Add BIOS file…");
    // On the console's page the folder itself can be chosen (a folder of BIOS files kept
    // elsewhere), and put back to the program's own; the core is handed it at its next start.
    QStringList choices{add_label, QStringLiteral("Open folder")};
    const bool chosen = play != nullptr && !play->Raw(QStringLiteral("system.folder"), console).isEmpty();
    if (page && play != nullptr) {
        choices.append(QStringLiteral("Choose folder…"));
        if (chosen) {
            choices.append(QStringLiteral("Use Furoshiki's folder"));
        }
    }
    const auto choose_folder = [this, console, full] {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
            Say(QStringLiteral("Couldn't open the folder chooser: there is no display."));
            return;
        }
        const QString folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Choose the %1 system files folder").arg(full),
                                                                 QDir::homePath());
        if (folder.isEmpty()) {
            return;
        }
        play->Set(QStringLiteral("system.folder"), QDir::fromNativeSeparators(folder), console);
        if (!play->Save()) {
            Say(QStringLiteral("Couldn't save the settings."));
            return;
        }
        sounds.Play(Sound::Select);
        Say(QStringLiteral("%1 system files: %2. If a %1 game has run since Furoshiki started, restart Furoshiki.").arg(full, QDir::toNativeSeparators(folder)));
        Changed();
    };
    OpenChoices(title, choices, 0,
                [this, setup, add_files, choose_folder, console, full](int index) {
                    if (index == 0) {
                        QTimer::singleShot(0, this, add_files);
                    } else if (index == 1) {
                        QDir().mkpath(setup.system_folder);
                        QDesktopServices::openUrl(QUrl::fromLocalFile(setup.system_folder));
                    } else if (index == 2) {
                        QTimer::singleShot(0, this, choose_folder);
                    } else {
                        play->Clear(QStringLiteral("system.folder"), console);
                        if (play->Save()) {
                            sounds.Play(Sound::Select);
                            Say(QStringLiteral("%1 system files: default folder. If a %1 game has run since Furoshiki started, restart Furoshiki.").arg(full));
                        }
                        Changed();
                    }
                },
                {}, note.isEmpty() ? RowPlace() : QRectF(), note);
}

void HomeWindow::GameFolders(const QString& console, const QString& full, bool remove) {
    if (play == nullptr) {
        return;
    }
    const auto save_folders = [this, console](const QStringList& folders) {
        play->SetFolders(console, folders);
        play->Save();
        sounds.Play(Sound::Select);
        if (console_folders_changed) {
            console_folders_changed(console);
        }
        Changed();
    };
    const auto add_folder = [this, console, full, save_folders] {
        QStringList folders = play->Folders(console);
        const QString chosen = QFileDialog::getExistingDirectory(this, full.isEmpty() ? QStringLiteral("Choose a folder of games")
                                                                                      : QStringLiteral("Choose a folder of %1 games").arg(full),
                                                                 folders.isEmpty() ? QDir::homePath() : folders.last());
        if (chosen.isEmpty()) {
            return;
        }
        folders.removeAll(chosen);
        folders.append(chosen);
        Home::PutBack(SharedFolder(), chosen); // games removed from the library, added again
        save_folders(folders);
    };
    {
        // Game folders: one more, or one forgotten (Backspace: the last one).
        QStringList folders = play->Folders(console);
        if (remove) {
            if (folders.isEmpty()) {
                sounds.Play(Sound::Refuse);
                return;
            }
            folders.removeLast();
            save_folders(folders);
            return;
        }
        if (folders.isEmpty()) {
            add_folder();
            return;
        }
        QStringList said{QStringLiteral("Add folder…")};
        for (const QString& folder : folders) {
            said.append(QStringLiteral("Remove  ") + QDir::toNativeSeparators(folder));
        }
        OpenChoices(full.isEmpty() ? QStringLiteral("Game folders") : QStringLiteral("%1 game folders").arg(full), said, 0, [this, console, add_folder, save_folders](int index) {
            if (index == 0) {
                QTimer::singleShot(0, this, add_folder);
                return;
            }
            QStringList now = play->Folders(console);
            if (index - 1 < now.size()) {
                now.removeAt(index - 1);
                save_folders(now);
            }
        }, {}, RowPlace());
    }
}

void HomeWindow::ConsoleHeadAction(int row, bool remove) {
    if (play == nullptr) {
        return;
    }
    // With all consoles chosen, the folders are every console's ("all" in settings.json).
    const bool every = LayerConsole().isEmpty();
    const QString console = every ? QStringLiteral("all") : LayerConsole();
    const QString full = every || console_layer <= 0 || console_layer > consoles.size()
                             ? QString()
                             : ConsoleFull(console, consoles[console_layer - 1].name);
    if (row == (every ? 1 : 2)) {
        GameFolders(console, full, remove);
    } else if (every) {
        return;
    } else if (row == 3 && !remove && console_setup) {
        AskSystemFiles(console, QStringLiteral("System files"));
    } else if (row == 4 && !remove) {
        if (scripts != nullptr) {
            sounds.Play(Sound::Select);
            ShowScripts(console); // the Game scripts page, this console's games
        } else {
            sounds.Play(Sound::Refuse);
        }
    }
}

QString HomeWindow::LabelsFile() const {
    return SharedFolder() + QStringLiteral("/program/labels.json");
}

void HomeWindow::LabelsLoad() {
    if (labels_read) {
        return;
    }
    labels_read = true;
    const QJsonObject all = JsonFile::Read(LabelsFile());
    for (auto each = all.constBegin(); each != all.constEnd(); ++each) {
        if (!each.value().toString().trimmed().isEmpty()) {
            labels.insert(each.key(), each.value().toString());
        }
    }
}

void HomeWindow::LabelsSave() const {
    QJsonObject all;
    for (auto each = labels.cbegin(); each != labels.cend(); ++each) {
        all.insert(each.key(), each.value());
    }
    JsonFile::Write(LabelsFile(), all);
}

QString HomeWindow::Labelled(const QString& page, const QString& name) {
    LabelsLoad();
    const auto own = labels.constFind(page + QLatin1Char('/') + name);
    return own != labels.constEnd() ? own.value() : OwnLabel(page, name);
}

void HomeWindow::Rename(const QString& page, const QString& name) {
    LabelsLoad();
    const QString by_itself = OwnLabel(page, name);
    AskCard::Question ask;
    ask.title = QStringLiteral("Rename %1").arg(QuotedName(by_itself));
    ask.field = AskCard::Field::Line;
    ask.text = Labelled(page, name);
    ask.placeholder = by_itself;
    ask.accept = QStringLiteral("Rename");
    AskCard::Open(this, ask, [this, by_itself, key = page + QLatin1Char('/') + name](const QString& text) {
        const QString typed = text.trimmed();
        if (typed.isEmpty() || typed == by_itself) {
            labels.remove(key);
        } else {
            labels.insert(key, typed);
        }
        LabelsSave();
        update();
    });
}

void HomeWindow::Say(const QString& text) {
    notice = text;
    notice_until = clock.elapsed() + 5000;
    Changed();
}

bool HomeWindow::PadIsOurs() const {
    if (pc_game_in_front) {
        return true;
    }
    if (!running.isEmpty()) {
        return false;
    }
    // Retain controller ownership whenever any Furoshiki window is active. Clicking inside the
    // popup (e.g. its audio button) focuses the popup window, so releasing the controller on
    // HomeWindow blur alone would drop pointer control before focus returns to the game.
    bool ours = isActiveWindow() || QApplication::activeWindow() != nullptr;
#ifdef _WIN32
    if (!ours) {
        // WebView2 hosts the popup content in a separate process, so check the foreground window's
        // root owner to see if it belongs to this process.
        if (HWND front = GetForegroundWindow(); front != nullptr) {
            HWND root = GetAncestor(front, GA_ROOTOWNER);
            DWORD process = 0;
            GetWindowThreadProcessId(root != nullptr ? root : front, &process);
            ours = process == GetCurrentProcessId();
        }
    }
#endif
    static int said = -1;
    if (pad.Connected() && said != (ours ? 1 : 0)) {
        said = ours ? 1 : 0;
        qInfo("Steam Controller: %s", ours ? "Furoshiki's" : "let go, another program is in front");
    }
    return ours;
}

void HomeWindow::Step() {
    if (notice_until != 0 && clock.elapsed() > notice_until) {
        notice_until = 0;
        notice.clear();
        Changed();
    }
    pad.SetActive(PadIsOurs());
    ShelfStep();
}

HomeWindow::Pick HomeWindow::PickAt(int row) {
    Pick pick;
    const QList<Item> items = Items();
    const Item& item = items[axis_choice];
    const QList<Row> rows = Rows(item);
    if (row < 0 || row >= rows.size()) {
        return pick;
    }
    if (rows[row].sign != Sign::List) {
        return pick; // only a list opens as one
    }
    pick.title = Labelled(item.kind == Item::Settings ? item.system : QStringLiteral("Consoles"), rows[row].title);
    const auto step_to = [this](std::function<void(int)> step) {
        return [this, step = std::move(step)](int index) {
            step(index);
            sounds.Play(Sound::Select);
            Changed();
        };
    };
    if (item.kind == Item::Consoles) {
        if (play == nullptr) {
            return pick;
        }
        row += ConsoleRowsHidden(); // the rows as counted, from the rows as shown
        if (row == 0) {
            pick.said.append(QStringLiteral("All consoles"));
            for (const PlayConsole& console : consoles) {
                pick.said.append(console.name);
            }
            pick.now = console_layer;
            pick.take = step_to([this](int index) { ChangeConsoleSetting(0, index - console_layer); });
        } else if (row == 1 && console_layer > 0) {
            pick.said.append(QStringLiteral("All games"));
            for (const ConsoleGame& game : console_games.value(LayerConsole())) {
                pick.said.append(game.title);
            }
            pick.now = console_game;
            pick.take = step_to([this](int index) { ChangeConsoleSetting(1, index - console_game); });
        } else if (row >= ConsoleHeadRows()) {
            const QList<PlaySetting> settings = LayerSettings();
            const int index = row - ConsoleHeadRows();
            if (index >= settings.size() || settings[index].kind != PlaySetting::Choice) {
                return pick;
            }
            const PlaySetting setting = settings[index];
            for (const QString& choice : setting.choices) {
                pick.said.append(setting.Shown(choice));
            }
            pick.now = static_cast<int>(setting.choices.indexOf(play->Value(setting, LayerConsole(), LayerGame()).value));
            pick.take = step_to([this, setting](int chosen) {
                play->Set(setting.key, setting.choices[chosen], LayerConsole(), LayerGame());
                play->Save();
            });
        }
    } else if (item.kind == Item::Settings) {
        const int srow = SettingOf(item, row);
        if (srow < 0 || qstrcmp(SettingRows[srow].section, "Keys") == 0) {
            return pick;
        }
        const QString name = QString::fromLatin1(SettingRows[srow].name);
        if (name == QStringLiteral("Look")) {
            // The themes (shelf/*.json), by the names they give themselves.
            for (const QString& key : shelf_themes) {
                const QString called = JsonFile::Read(QStringLiteral(":/shelf/%1.json").arg(key)).value(QStringLiteral("name")).toString();
                pick.said.append(called.isEmpty() ? key : called);
            }
            pick.now = static_cast<int>(shelf_themes.indexOf(QSettings().value(QStringLiteral("shelf/theme"), QStringLiteral("kon")).toString()));
            const QStringList keys = shelf_themes;
            pick.take = [this, keys](int index) {
                SetShelfTheme(keys[index], true);
                sounds.Play(Sound::Select);
            };
            // Tried on the page itself; leaving the list puts the one before back.
            pick.focus = [this, keys, kept = ShelfThemeKey()](int index) {
                SetShelfTheme(index >= 0 ? keys.value(index) : kept, false);
            };
        } else if (name == QStringLiteral("Menu text size")) {
            pick.said = MenuTextNames();
            pick.now = MenuText::chosen;
            pick.take = step_to([this](int index) { SetMenuText(index, true); });
            pick.focus = [this, kept = MenuText::chosen](int index) { SetMenuText(index >= 0 ? index : kept, false); };
        } else if (name == QStringLiteral("Background")) {
            const auto choices = Backgrounds();
            for (int i = 0; i < choices.size(); ++i) {
                pick.said.append(choices[i].second);
                if (choices[i].first == BackgroundShown()) {
                    pick.now = i;
                }
            }
            pick.take = step_to([this, choices](int index) { SetBackground(choices[index].first, true); });
            pick.focus = [this, choices, kept = background](int index) { SetBackground(index >= 0 ? choices[index].first : kept, false); };
        } else if (name == QStringLiteral("Library layout")) {
            pick.said = LayoutNames();
            pick.now = shelf_layout;
            pick.take = step_to([this](int index) { SetLayout(index); });
        } else if (name == QStringLiteral("Game titles")) {
            pick.said = {QStringLiteral("English first"), QStringLiteral("Japanese first")};
            pick.now = JapaneseTitles() ? 1 : 0;
            pick.take = step_to([this](int index) { ShowJapaneseTitles(index == 1); });
        } else if (name == QStringLiteral("Show games")) {
            pick.said = {QStringLiteral("All games"), QStringLiteral("Scripted only")};
            pick.now = all_games ? 0 : 1;
            pick.take = step_to([this](int index) { ShowAllGames(index == 0); });
        } else if (name == QStringLiteral("Window size")) {
            pick.said = {QStringLiteral("Automatic"), QStringLiteral("Remember last size")};
            pick.now = sizing.Remember() ? 1 : 0;
            pick.take = step_to([this](int index) { sizing.SetRemember(index == 1); });
        } else if (name == QStringLiteral("Icon")) {
            const QList<IconColours>& choices = IconChoices();
            for (int i = 0; i < choices.size(); ++i) {
                pick.said.append(IconLabel(choices[i].key));
                if (choices[i].key == ChosenIcon()) {
                    pick.now = i;
                }
            }
            pick.take = step_to([](int index) { ChooseIcon(IconChoices()[index].key); });
            pick.sample.width = 34;
            pick.sample.paint = [](QPainter& p, const QRectF& area, int index, const ChoicePicker::Colours&) {
                const double side = std::min(area.width(), area.height());
                const QRectF at(area.right() - side, area.center().y() - side / 2, side, side);
                const qreal ratio = p.device() != nullptr ? p.device()->devicePixelRatioF() : 1.0;
                p.setRenderHint(QPainter::SmoothPixmapTransform);
                p.drawImage(at, IconImage(IconChoices()[index].key, static_cast<int>(std::lround(side * ratio))));
            };
        } else if (name == QStringLiteral("Sort by")) {
            for (const QString& said : SortNames()) {
                pick.said.append(said.left(1) + said.mid(1).toLower());
            }
            pick.now = SortFirst();
            const int now = pick.now;
            pick.take = step_to([this, now](int index) { SortFirstStep(index - now); });
        } else if (SettingRows[srow].host == 1 && setting_choices && setting_step) {
            auto [said, now] = setting_choices(name);
            pick.said = said;
            pick.now = now;
            pick.take = step_to([this, name, now](int index) {
                if (index != now) { // a step of 0 is Enter's, which goes on to the next
                    setting_step(name, index - std::max(0, now));
                }
            });
            if (setting_sample) {
                pick.sample = setting_sample(name);
            }
            if (name == QStringLiteral("Popup theme") && popup_theme_preview) {
                pick.focus = popup_theme_preview;
            } else if (name == QStringLiteral("Corner radius") || name == QStringLiteral("Mark the word looked up") || name == QStringLiteral("Mark colour")) {
                // Tried on the preview and the game under the pages; leaving the list puts the one
                // before back, or nothing where nothing was set.
                const auto shown = std::make_shared<int>(now);
                const bool was_set = setting_is_set && setting_is_set(name);
                const auto show = [this, name, shown](int index) {
                    if (index != *shown) {
                        setting_step(name, index - std::max(0, *shown));
                        *shown = index;
                        Changed();
                    }
                };
                pick.focus = [this, name, now, was_set, show](int index) {
                    if (index >= 0) {
                        show(index);
                    } else if (was_set) {
                        show(now);
                    } else if (setting_reset) {
                        setting_reset(name);
                        Changed();
                    }
                };
                pick.take = step_to(show);
            }
        }
    }
    if (pick.said.size() < 2) {
        pick.said.clear(); // a switch, or nothing to choose from
    }
    return pick;
}

void HomeWindow::Key(int key) {
    if (!running.isEmpty() || playing_game) {
        return;
    }
    if (AskCard* card = AskCard::Current()) {
        card->Key(key); // something is asked: the keys are the card's
        return;
    }
    if (box_art && box_art->IsOpen() && box_art->Key(key)) {
        return; // choosing a cover: the keys are its own
    }
    if (over_key && over_key(key)) {
        return; // the Anki setup over the pages: the keys are its own
    }
    if (picker != nullptr) {
        picker->Key(key); // every choice of a setting is up: the keys are its own
        return;
    }
    if (!shelf_passing && ShelfKey(key)) {
        return;
    }
    const QList<Item> items = Items();
    const Item& item = items[axis_choice];
    int& row = RowChoice(item);
    const int rows = Rows(item).size();
    // On a settings page: which row of the settings' table the one in hand is.
    const int srow = SettingOf(item, row);
    int along = 0;
    switch (key) {
    case Qt::Key_Left:
    case Qt::Key_Right:
        // On a slider or a switch of the settings the two change it; elsewhere they go along
        // the line (which Q and E, a controller's bumpers, always do).
        if (item.kind == Item::Consoles) {
            ChangeConsoleSetting(row + ConsoleRowsHidden(), key == Qt::Key_Left ? -1 : 1);
            return;
        }
        if (srow >= 0 && SettingRows[srow].host == 4) {
            // Right shows the rows under a group, left puts them away.
            OpenGroup(item, srow, key == Qt::Key_Right);
            return;
        }
        if (item.kind == Item::Settings && (srow < 0 || !Rows(item).value(row).steps)) {
            return; // a row that opens something, or only says something
        }
        if (srow >= 0 && (SettingRows[srow].host == 1 || SettingRows[srow].host == 3)) {
            if (setting_step) {
                setting_step(QString::fromLatin1(SettingRows[srow].name), key == Qt::Key_Left ? -1 : 1);
                sounds.Play(Sound::Move);
                Changed();
            }
            return;
        }
        if (IsSetting(srow, "Box art from VNDB") || IsSetting(srow, "Box art from ScreenScraper") || IsSetting(srow, "Box art from public collections") ||
            IsSetting(srow, "Import several dictionaries at once")) {
            Accept(); // a switch: either arrow flips it
            return;
        }
        if (IsSetting(srow, "Sort by")) {
            SortFirstStep(key == Qt::Key_Left ? -1 : 1);
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (IsSetting(srow, "Game titles")) {
            ShowJapaneseTitles(!JapaneseTitles());
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (IsSetting(srow, "Window size") || IsSetting(srow, "Fit window to game")) {
            if (IsSetting(srow, "Window size")) {
                sizing.SetRemember(!sizing.Remember());
            } else {
                sizing.SetAutomaticFit(!sizing.AutomaticFit());
            }
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (IsSetting(srow, "Find game folders")) {
            // The usual places for games looked through by themselves, or only the folders added.
            find_folders = !find_folders;
            QSettings().setValue(QStringLiteral("library/find_folders"), find_folders);
            if (!find_folders) {
                found_folders.clear();
            }
            if (console_folders_changed) {
                console_folders_changed(QStringLiteral("all"));
            }
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (IsSetting(srow, "Reading mode")) {
            SetReadingMode(!ReadingMode());
            shelf_stale = true;
            ForgetMissing();
            tracker_asked = 0;
            // The sections about reading come or go: this page is still the one in hand.
            const QList<Item> items_now = Items();
            for (int i = 0; i < items_now.size(); ++i) {
                if (items_now[i].kind == Item::Settings && items_now[i].system == QStringLiteral("Library")) {
                    axis_choice = i;
                }
            }
            if (reading_changed) {
                reading_changed();
            }
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (IsSetting(srow, "Show games")) {
            ShowAllGames(!all_games);
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (IsSetting(srow, "Show supported games not in the library")) {
            ShowMissingGames(!missing_on);
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (IsSetting(srow, "Daily goal")) {
            SetDailyGoal(static_cast<int>(Stepped(DailyGoal(), key == Qt::Key_Left ? -1 : 1, GoalStep, 0, GoalMost)));
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (IsSetting(srow, "Library layout")) {
            const int layout_count = static_cast<int>(LayoutNames().size());
            SetLayout((shelf_layout + (key == Qt::Key_Left ? layout_count - 1 : 1)) % layout_count);
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (IsSetting(srow, "Menu text size")) {
            const int count = static_cast<int>(MenuText::Sizes.size());
            SetMenuText((MenuText::chosen + (key == Qt::Key_Left ? count - 1 : 1)) % count, true);
            sounds.Play(Sound::Move);
            return;
        }
        if (IsSetting(srow, "Background")) {
            const auto choices = Backgrounds();
            int index = 0;
            while (index < choices.size() - 1 && choices[index].first != BackgroundShown()) {
                ++index;
            }
            SetBackground(choices[(index + (key == Qt::Key_Left ? -1 : 1) + choices.size()) % choices.size()].first, true);
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (IsSetting(srow, "Icon")) {
            const QList<IconColours>& choices = IconChoices();
            int index = 0;
            while (index < choices.size() && choices[index].key != ChosenIcon()) {
                ++index;
            }
            ChooseIcon(choices[(index + (key == Qt::Key_Left ? -1 : 1) + choices.size()) % choices.size()].key);
            sounds.Play(Sound::Move);
            Changed();
            return;
        }
        if (srow >= 0 && SettingRows[srow].key != nullptr) {
            const double before = Slide(srow, 0);
            if (Slide(srow, key == Qt::Key_Left ? -1 : 1) != before) {
                sounds.Play(Sound::Move);
                Changed();
            }
            return;
        }
        along = key == Qt::Key_Left ? -1 : 1;
        break;
    case Qt::Key_Q:
    case Qt::Key_PageUp:
        along = -1;
        break;
    case Qt::Key_E:
    case Qt::Key_PageDown:
    case Qt::Key_Tab:
        along = 1;
        break;
    case Qt::Key_Up:
    case Qt::Key_Down: {
        const int next = std::clamp(row + (key == Qt::Key_Up ? -1 : 1), 0, std::max(0, rows - 1));
        if (next != row) {
            row = next;
            sounds.Play(Sound::Move);
            Changed();
        }
        return;
    }
    case Qt::Key_Escape:
        // Back: to the first row of the page.
        if (row != 0) {
            row = 0;
            sounds.Play(Sound::Back);
            Changed();
        }
        return;
    case Qt::Key_Backspace:
    case Qt::Key_Delete:
        // Puts a changed setting back to what it was at first.
        if (srow >= 0 && ResetRow(srow)) {
            sounds.Play(Sound::Back);
            Changed();
            return;
        }
        if (const SettingLine one = SubOf(item, row); one.setting >= 0) {
            if (const SubRows& under = sub_rows[QString::fromLatin1(SettingRows[one.setting].name)]; under.reset) {
                under.reset(one.sub);
            }
            return;
        }
        if (srow >= 0 && IsSetting(srow, "Game folders")) {
            GameFolders(QStringLiteral("all"), QString(), true);
            return;
        }
        // On CONSOLES, reset a setting back to the inherited layer (all consoles or core default).
        if (const int at = row + ConsoleRowsHidden(); item.kind == Item::Consoles && at >= ConsoleHeadRows()) {
            ChangeConsoleSetting(at, 0, true);
        } else if (item.kind == Item::Consoles && at > 0) {
            ConsoleHeadAction(at, true);
        }
        return;
    case Qt::Key_F2:
        if (open_settings) {
            open_settings(QString());
        }
        return;
    case Qt::Key_F5:
        ReloadKeepingChoice();
        sounds.Play(Sound::Tab);
        Say(QStringLiteral("Library refreshed"));
        return;
    case Qt::Key_F11:
        full_screen = !window()->isFullScreen();
        QSettings().setValue(QStringLiteral("full_screen"), full_screen);
        window_forced = false; // asked for here: --window no longer holds
        ShowAsSet();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        Accept();
        return;
    default:
        return;
    }
    const int next = std::clamp(axis_choice + along, 0, static_cast<int>(items.size()) - 1);
    if (next != axis_choice) {
        axis_choice = next;
        sounds.Play(Sound::Tab);
        Changed();
    }
}

void HomeWindow::Accept() {
    const QList<Item> items = Items();
    const Item& item = items[axis_choice];
    const int row = RowChoice(item);
    if (OpenPick(row)) {
        return; // a choice: all of them at once
    }
    if (item.kind == Item::System) {
        const QList<Game> games = GamesOf(item.system);
        if (row >= games.size()) {
            sounds.Play(Sound::Refuse);
            return;
        }
        const Game& game = games[row];
        // Played here, in this window, where a core of this program plays that app's games.
        if (core_player && core_player(game.app, game.path)) {
            sounds.Play(Sound::Launch);
            return;
        }
        const App* app = AppOf(game.app);
        if (app == nullptr || !app->program_found) {
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("Couldn't start %1: no emulator for %2 is installed").arg(ShelfTitleOf(game.id, game.title), SystemFull(game.system)));
            return;
        }
        if (NeedsFile(*app) && !QFileInfo::exists(game.path)) {
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("Couldn't find the game's file: %1").arg(QDir::toNativeSeparators(game.path)));
            return;
        }
        Launch(*app, GameArguments(*app, game, games_windowed), game.title);
    } else if (item.kind == Item::Consoles) {
        // Enter flips a switch and goes on to a choice's next; a number has its arrows.
        const QList<PlaySetting> settings = LayerSettings();
        const int at = row + ConsoleRowsHidden(); // the rows as counted, from the rows as shown
        const int index = at - ConsoleHeadRows();
        if (at == 0 || (at == 1 && console_layer > 0)) {
            ChangeConsoleSetting(at, 1);
        } else if (at < ConsoleHeadRows()) {
            ConsoleHeadAction(at, false);
        } else if (index < settings.size() && settings[index].kind == PlaySetting::Group) {
            ToggleConsoleGroup(settings[index].group, console_group != settings[index].group);
        } else if (index < settings.size() && settings[index].kind == PlaySetting::Text) {
            AskAnkiSetting(settings[index]);
        } else if (index < settings.size() && settings[index].kind == PlaySetting::Number) {
            const PlaySetting setting = settings[index];
            const QString console = LayerConsole(), game = LayerGame();
            sounds.Play(Sound::Select);
            AskCard::Number(this, setting.label.isEmpty() ? CommonLabel(setting.key) : setting.label,
                            static_cast<int>(std::lround(play->Value(setting, console, game).value.toDouble())), static_cast<int>(setting.low),
                            static_cast<int>(setting.high), static_cast<int>(setting.step), [this, setting, console, game](int typed) {
                                play->Set(setting.key, QString::number(setting.Nearest(typed)), console, game);
                                play->Save();
                                Changed();
                            });
        } else if (index < settings.size()) {
            ChangeConsoleSetting(at, 1);
        }
    } else if (const SettingLine sub = SubOf(item, row); sub.setting >= 0) {
        if (const SubRows& under = sub_rows[QString::fromLatin1(SettingRows[sub.setting].name)]; under.open) {
            sounds.Play(Sound::Select);
            under.open(sub.sub);
        }
    } else if (const int srow = SettingOf(item, row); srow >= 0 && SettingRows[srow].host == 4) {
        OpenGroup(item, srow, !OpenGroups().contains(QString::fromLatin1(SettingRows[srow].name)));
        return;
    } else if (srow >= 0) {
        QSettings settings;
        const QString name = QString::fromLatin1(SettingRows[srow].name);
        if (qstrcmp(SettingRows[srow].section, "Keys") == 0) {
            return; // said, not set
        }
        if (name == QStringLiteral("More")) {
            // The rest of the page's settings come, or go again; the row stays in hand.
            if (!more_open.remove(item.system)) {
                more_open.insert(item.system);
            }
            sounds.Play(Sound::Select);
        } else if (SettingRows[srow].host == 2) {
            // The program's own windows (Anki, the dictionaries, the popup...).
            if (setting_step) {
                sounds.Play(Sound::Select);
                setting_step(name, 0);
            } else {
                sounds.Play(Sound::Refuse);
                Say(QStringLiteral("This setting needs an emulator, and this build has none"));
            }
        } else if (OpenNumber(srow)) {
            return; // a number is typed
        } else if (SettingRows[srow].key != nullptr) {
            if (SettingRows[srow].step == 0) {
                Slide(srow, 1);
                sounds.Play(Sound::Select);
            }
        } else if (name == QStringLiteral("Game titles") || name == QStringLiteral("Show games") || name == QStringLiteral("Reading mode") ||
                   name == QStringLiteral("Show supported games not in the library") ||
                   name == QStringLiteral("Window size") || name == QStringLiteral("Fit window to game") ||
                   name == QStringLiteral("Find game folders")) {
            Key(Qt::Key_Right);
            return;
        } else if (name == QStringLiteral("Sort by")) {
            Key(Qt::Key_Right);
            return;
        } else if (name == QStringLiteral("Open-source licences")) {
            sounds.Play(Sound::Select);
            OpenLicences();
        } else if (name == QStringLiteral("Share log")) {
            sounds.Play(Sound::Select);
            ShareLog();
        } else if (name == QStringLiteral("Look") || name == QStringLiteral("Background") || name == QStringLiteral("Menu text size") || name == QStringLiteral("Icon")
                   || name == QStringLiteral("Daily goal") || SettingRows[srow].host == 1) {
            Key(Qt::Key_Right);
            return;
        } else if (name == QStringLiteral("Reduce motion")) {
            SetReducedMotion(!ReaderUi::ReducedMotion(), true);
            sounds.Play(Sound::Select);
        } else if (name == QStringLiteral("Library layout")) {
            Key(Qt::Key_Right);
            return;
        } else if (name == QStringLiteral("Show statistics tab")) {
            show_stats_tab = !show_stats_tab;
            settings.setValue(QStringLiteral("shelf/show_stats"), show_stats_tab);
            if (!show_stats_tab && shelf_stats) {
                SetStats(false);
            }
            sounds.Play(Sound::Select);
            update();
        } else if (name == QStringLiteral("Translucent overlays")) {
            overlay_blur = !overlay_blur;
            settings.setValue(QStringLiteral("shelf/overlay_blur"), overlay_blur);
            sounds.Play(Sound::Select);
            update();
        } else if (name == QStringLiteral("Menu sounds")) {
            sound_on = !sound_on;
            settings.setValue(QStringLiteral("sounds"), sound_on);
            sounds.SetEnabled(sound_on);
            sounds.Play(Sound::Select);
        } else if (name == QStringLiteral("Full screen")) {
            Key(Qt::Key_F11);
        } else if (name == QStringLiteral("Import several dictionaries at once")) {
            // Up to three dictionaries at a time when enough memory is free; off, one at a time.
            QSettings().setValue(QStringLiteral("dictionaries/faster_imports"), !QSettings().value(QStringLiteral("dictionaries/faster_imports"), true).toBool());
            sounds.Play(Sound::Select);
        } else if (name == QStringLiteral("Box art from VNDB") || name == QStringLiteral("Box art from ScreenScraper") ||
                   name == QStringLiteral("Box art from public collections")) {
            Art::Sources sources = Art::LoadSources();
            bool& on = name == QStringLiteral("Box art from VNDB")          ? sources.vndb
                       : name == QStringLiteral("Box art from ScreenScraper") ? sources.screenscraper
                                                                              : sources.collections;
            on = !on;
            Art::SaveSources(sources);
            sounds.Play(Sound::Select);
            if (name == QStringLiteral("Box art from ScreenScraper") && on && !sources.ScreenScraperReady()) {
                Say(QStringLiteral("Enter your ScreenScraper credentials in ScreenScraper account first"));
            }
        } else if (name == QStringLiteral("ScreenScraper account")) {
            sounds.Play(Sound::Select);
            ScreenScraperAccount();
        } else if (name == QStringLiteral("Set box art")) {
            SetBoxArt(ArtGames::Library);
        } else if (name == QStringLiteral("Set box art for supported games not in library")) {
            SetBoxArt(ArtGames::NotInLibrary);
        } else if (name == QStringLiteral("Game folders")) {
            if (play != nullptr) {
                GameFolders(QStringLiteral("all"), QString(), false);
            } else {
                sounds.Play(Sound::Refuse);
            }
        } else if (name == QStringLiteral("Save sync")) {
            if (save_sync_open) {
                sounds.Play(Sound::Select);
                save_sync_open();
            } else {
                sounds.Play(Sound::Refuse);
                Say(QStringLiteral("Save sync needs an emulator, and this build has none"));
            }
        } else if (name == QStringLiteral("Lines address")) {
            AskCard::Question ask;
            ask.title = QStringLiteral("Texthooker address");
            ask.field = AskCard::Field::Line;
            ask.text = Lines::Load(SharedFolder()).address;
            ask.placeholder = Lines::DefaultAddress;
            ask.hint = QStringLiteral("A WebSocket address, such as %1").arg(Lines::DefaultAddress);
            ask.check = [](const QString& typed) -> AskCard::Checked {
                const QUrl url(typed.trimmed());
                const bool good = url.isValid() && url.scheme() == QStringLiteral("ws") && !url.host().isEmpty();
                return good ? AskCard::Checked{} : AskCard::Checked{QStringLiteral("Must start with ws:// followed by a hostname or IP address"), true, true};
            };
            sounds.Play(Sound::Select);
            AskCard::Open(this, ask, [this](const QString& typed) { SetLinesAddress(typed); });
        } else if (name == QStringLiteral("Add a title") || name == QStringLiteral("Add a texthooker title") || name == QStringLiteral("Hook a console game")) {
            OpenWizard(name == QStringLiteral("Add a title") ? 0 : name == QStringLiteral("Add a texthooker title") ? 3 : 4);
        } else if (name == QStringLiteral("Exit")) {
            AskQuit("Settings");
        } else if (name == QStringLiteral("Setup")) {
            OpenWelcome(); // the first steps again (welcome_page.inc)
        } else if (name == QStringLiteral("Version")) {
            // Said, not set.
        } else {
            Key(Qt::Key_F5);
        }
        Changed();
    }
}

void HomeWindow::ShareLog() {
    // Saved where a browser's downloads go, copied as a file (pasted into Discord or a GitHub
    // issue as it is), and shown in its folder.
    LogReport::WriteAside(window()->windowHandle(), this, [this](const QString& path) {
        if (path.isEmpty()) {
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("Couldn't write the log"));
            return;
        }
        auto* data = new QMimeData;
        data->setUrls({QUrl::fromLocalFile(path)});
        data->setText(QDir::toNativeSeparators(path));
        QGuiApplication::clipboard()->setMimeData(data);
#if defined(Q_OS_WIN)
        QProcess::startDetached(QStringLiteral("explorer.exe"), {QStringLiteral("/select,") + QDir::toNativeSeparators(path)});
#else
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
        Say(QStringLiteral("Log saved to %1 and copied. It includes game titles and folder paths").arg(QDir::toNativeSeparators(path)));
    });
}

void HomeWindow::OpenLicences() {
    // Cores installed in the program's folder carry their own licences (core_store.h): the
    // program's and each core's are offered side by side.
    const QString cores_folder = SharedFolder() + QStringLiteral("/program/cores");
    QStringList names{QStringLiteral("Furoshiki")};
    QStringList folders{QString()};
    for (const QString& id : QDir(cores_folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString folder = cores_folder + QLatin1Char('/') + id;
        if (id.contains(QLatin1Char('.')) || (!QFileInfo::exists(folder + QStringLiteral("/COPYING.txt")) &&
                                              !QFileInfo(folder + QStringLiteral("/licenses")).isDir())) {
            continue; // <id>.prev and the like, or a core without licences of its own
        }
        const QString name = JsonFile::Read(folder + QStringLiteral("/core.json")).value(QStringLiteral("name")).toString();
        names.append(name.isEmpty() ? id : name);
        folders.append(folder);
    }
    if (names.size() > 1 && !licences_program_only) {
        OpenChoices(QStringLiteral("Open-source licences"), names, 0, [this, folders](int chosen) {
            if (chosen <= 0) {
                licences_program_only = true;
                OpenLicences();
                licences_program_only = false;
                return;
            }
            const QString folder = folders.value(chosen);
            const QString path = QFileInfo(folder + QStringLiteral("/licenses")).isDir() ? folder + QStringLiteral("/licenses")
                                                                                         : folder + QStringLiteral("/COPYING.txt");
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo::exists(path) ? path : folder))) {
                Say(QStringLiteral("Couldn't open %1").arg(QDir::toNativeSeparators(path)));
            }
        });
        return;
    }
    // A published package has them beside the program (package-windows.sh, package-linux.sh);
    // the Linux one starts it from its bin folder.
    const QString here = QCoreApplication::applicationDirPath();
    for (const QString& folder : {here, here + QStringLiteral("/..")}) {
        for (const QString& name : {QStringLiteral("NOTICES.txt"), QStringLiteral("licenses")}) {
            const QFileInfo found(folder + QLatin1Char('/') + name);
            if (found.exists()) {
                if (!QDesktopServices::openUrl(QUrl::fromLocalFile(found.canonicalFilePath()))) {
                    Say(QStringLiteral("Couldn't open %1").arg(QDir::toNativeSeparators(found.canonicalFilePath())));
                }
                return;
            }
        }
    }
    Say(QStringLiteral("No licence files in this build"));
}

void HomeWindow::Launch(const App& app, const QStringList& given, const QString& what) {
    sounds.Play(Sound::Launch);
    // In a window: the apps' own word for full screen is left out of their arguments.
    QStringList arguments = given;
    if (games_windowed) {
        arguments = WithoutFullScreen(app, arguments);
    }
    if (dry_run) {
        std::printf("start %s", qPrintable(app.program));
        for (const QString& argument : arguments) {
            std::printf(" [%s]", qPrintable(argument));
        }
        std::printf("\n");
        std::fflush(stdout);
        Say(QStringLiteral("Would start %1").arg(what));
        Changed();
        return;
    }
    running = what;
    TellPlaying(what);
    pad.SetActive(false); // the app plays the controller itself
    Changed();
    child.setProgram(app.program);
    child.setArguments(arguments);
    child.setWorkingDirectory(QFileInfo(app.program).absolutePath());
    // The window goes once the sound has had its moment, and comes back when the app ends.
    QTimer::singleShot(650, this, [this] {
        if (running.isEmpty()) {
            return;
        }
        // Hidden first: a program that cannot be started is reported from within start(), and
        // the window shown again there must stay shown.
        window()->hide();
        child.start();
        if (running.isEmpty()) {
            return;
        }
        if (games_windowed) {
            place_tries = 80; // some twenty seconds for its window to come up
            QTimer::singleShot(250, this, &HomeWindow::PlaceChild);
        }
    });
}

#ifdef _WIN32
namespace {
struct Found {
    DWORD process;
    HWND window;
    long area;
};
BOOL CALLBACK EachWindow(HWND window, LPARAM parameter) {
    auto* found = reinterpret_cast<Found*>(parameter);
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process != found->process || !IsWindowVisible(window) || GetWindow(window, GW_OWNER) != nullptr) {
        return TRUE;
    }
    RECT box{};
    GetWindowRect(window, &box);
    const long area = (box.right - box.left) * (box.bottom - box.top);
    if (area > found->area) {
        found->area = area;
        found->window = window;
    }
    return TRUE;
}
} // namespace
#endif

void HomeWindow::PlaceChild() {
#ifdef _WIN32
    if (running.isEmpty() || child.state() == QProcess::NotRunning || place_tries <= 0) {
        return;
    }
    --place_tries;
    Found found{static_cast<DWORD>(child.processId()), nullptr, 200 * 150};
    EnumWindows(&EachWindow, reinterpret_cast<LPARAM>(&found));
    if (found.window == nullptr) {
        QTimer::singleShot(250, this, &HomeWindow::PlaceChild);
        return;
    }
    // The screen it came up on, without the task bar.
    MONITORINFO screen{};
    screen.cbSize = sizeof(screen);
    GetMonitorInfoW(MonitorFromWindow(found.window, MONITOR_DEFAULTTONEAREST), &screen);
    const long room_w = screen.rcWork.right - screen.rcWork.left, room_h = screen.rcWork.bottom - screen.rcWork.top;
    const long h = room_h * 96 / 100;
    const long w = std::min(room_w * 96 / 100, h * 19 / 10);
    if (IsZoomed(found.window) || IsIconic(found.window)) {
        ShowWindow(found.window, SW_RESTORE);
    }
    SetWindowPos(found.window, nullptr, screen.rcWork.left + (room_w - w) / 2, screen.rcWork.top + (room_h - h) / 2, w, h,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SetForegroundWindow(found.window);
    // Once more a moment later: an app puts its window where it was last time after showing it.
    if (place_tries > 2) {
        place_tries = 2;
        QTimer::singleShot(900, this, &HomeWindow::PlaceChild);
    }
#endif
}

bool HomeWindow::StopOther() {
    if (running.isEmpty() || child.state() == QProcess::NotRunning) {
        return false;
    }
    qInfo("asked to end %s", qPrintable(running));
    child.terminate();
    return true;
}

void HomeWindow::Finished() {
    if (running.isEmpty()) {
        return;
    }
    running.clear();
    TellPlaying({});
    ReloadKeepingChoice();
    ShowAsSet();
    window()->raise();
    window()->activateWindow();
    sounds.Play(Sound::Return);
    Changed();
}

bool HomeWindow::focusNextPrevChild(bool next) {
    // Tab goes along the sections (Key). Qt would give the keyboard to the search line of the page
    // shown instead, and Tab would never leave Dictionaries, Game scripts, Cores, Saves or OCR.
    return !hasFocus() && QWidget::focusNextPrevChild(next);
}

void HomeWindow::keyPressEvent(QKeyEvent* event) {
    // A key of the keyboard itself (a controller's come posted by the program): the feet show keys again.
    if (event->spontaneous() && keyboard_used && PadStyle() >= 0) {
        keyboard_used();
        update();
    }
    if (event->key() == Qt::Key_Backtab) {
        Key(Qt::Key_PageUp); // Shift+Tab: Tab's way back
        return;
    }
    if (event->key() == Qt::Key_Q && (event->modifiers() & Qt::ControlModifier) != 0) {
        window()->close(); // Ctrl+Q: out of the program, as the Furoshiki page's Quit Furoshiki
        return;
    }
    if (TraceKeys()) {
        qInfo("key from the keyboard: %s (virtual key %u, scan code %u%s)", qPrintable(QKeySequence(event->key()).toString()),
              event->nativeVirtualKey(), event->nativeScanCode(), event->isAutoRepeat() ? ", repeated" : "");
    }
    const QString typed = event->matches(QKeySequence::Paste) ? QGuiApplication::clipboard()->text() : event->text();
    if (TraceFrames()) {
        Trace().Key();
        QElapsedTimer took;
        took.start();
        if (!WizardText(event->key(), typed) && !SearchText(event->key(), typed)) {
            Key(event->key());
        }
        qInfo("key %s%s %.1f ms", qPrintable(QKeySequence(event->key()).toString()), event->isAutoRepeat() ? " (repeated)" : "",
              took.nsecsElapsed() / 1e6);
        return;
    }
    // A line of the wizard being typed on takes what types, as does the search for a setting;
    // every other key is the page's.
    if (!WizardText(event->key(), typed) && !SearchText(event->key(), typed)) {
        Key(event->key());
    }
}

void HomeWindow::mousePressEvent(QMouseEvent* event) {
    if (!running.isEmpty() || playing_game) {
        return;
    }
    if (event->spontaneous() && keyboard_used && PadStyle() >= 0) {
        keyboard_used();
        update();
    }
    if (event->button() == Qt::BackButton || (event->button() == Qt::RightButton && (shelf_pages || shelf_stage || wizard_on))) {
        Key(Qt::Key_Escape);
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    ShelfClick(ToSheet(event->position()), true);
}

void HomeWindow::mouseMoveEvent(QMouseEvent* event) {
    const QPointF at = ToSheet(event->position());
    if (wizard_on) {
        if (event->buttons() & Qt::LeftButton) {
            WizardDrag(at, false);
        }
        ShelfHover(at, event->source() == Qt::MouseEventNotSynthesized);
        return;
    }
    if (pages_drag != 0 && (event->buttons() & Qt::LeftButton)) {
        PagesDrag(at);
        return;
    }
    ShelfHover(at, event->source() == Qt::MouseEventNotSynthesized);
}

void HomeWindow::leaveEvent(QEvent* event) {
    if (shelf_hover_kind >= 0) {
        shelf_hover_kind = shelf_hover_index = -1;
        update();
    }
    QWidget::leaveEvent(event);
}

void HomeWindow::mouseReleaseEvent(QMouseEvent* event) {
    if (wizard_on && event->button() == Qt::LeftButton) {
        WizardDrag(ToSheet(event->position()), true);
    }
    if (event->button() == Qt::LeftButton) {
        LetArrowGo();
        if (pages_drag != 0) {
            pages_drag = 0;
            update();
        }
    }
}

void HomeWindow::wheelEvent(QWheelEvent* event) {
    const QPoint turn = event->angleDelta();
    // The shelf: a title for each notch, either way the wheel or the pad is turned; with Shift
    // held, a shelf (the lift) for each.
    const int by = std::abs(turn.y()) >= std::abs(turn.x()) ? turn.y() : turn.x();
    if (event->modifiers() & Qt::ShiftModifier) {
        wheel_side += by;
        const int shelves = static_cast<int>(wheel_side / 120);
        if (shelves != 0 && running.isEmpty() && !playing_game && !shelf_stage && !shelf_pages && shelf_ext_tab < 0 && !wizard_on) {
            wheel_side -= shelves * 120;
            ShelfKey(shelves > 0 ? Qt::Key_Up : Qt::Key_Down);
        }
        return;
    }
    wheel_side += by;
    if (history.open) {
        const int notches = static_cast<int>(wheel_side / 120);
        if (notches != 0) {
            wheel_side -= notches * 120;
            HistoryWheel(notches);
        }
        return;
    }
    if (shelf_stats && ShelfHovered(21, 0)) {
        const int notches = static_cast<int>(wheel_side / 120);
        if (notches != 0) {
            wheel_side -= notches * 120;
            stats_range = (stats_range + (notches > 0 ? 3 : 1)) % 4;
            sounds.Play(Sound::Move);
            update();
        }
        return;
    }
    if (shelf_stats && goal_open != 0) {
        // The open goal soroban: a bead of the rod in hand for each notch.
        const int notches = static_cast<int>(wheel_side / 120);
        if (notches != 0) {
            wheel_side -= notches * 120;
            for (int i = 0; i < std::abs(notches); ++i) {
                GoalKey(notches > 0 ? Qt::Key_Right : Qt::Key_Left);
            }
        }
        return;
    }
    if (shelf_stage && neo_about_full && IsNeoLayout()) {
        // The Neo game page's summary shown whole: a line for each notch.
        const int notches = static_cast<int>(wheel_side / 120);
        if (notches != 0) {
            wheel_side -= notches * 120;
            neo_about_first = std::clamp(neo_about_first - notches, 0, neo_about_most);
            update();
        }
        return;
    }
    if (shelf_pages && !wizard_on) {
        // The pages: the list of rows goes, by a touchpad's small turns too.
        const int rows = static_cast<int>(wheel_side / 40);
        wheel_side -= rows * 40;
        if (rows != 0) {
            (find_text.isNull() ? pages_first : find_first) -= rows; // held to the list's ends where it is drawn
            update();
        }
        return;
    }
    const int steps = static_cast<int>(wheel_side / 120);
    if (steps != 0 && running.isEmpty() && !playing_game) {
        wheel_side -= steps * 120;
        if (wizard_on) {
            ShelfKey(steps > 0 ? Qt::Key_Up : Qt::Key_Down); // the wizard's rows
        } else {
            ShelfMove(-steps);
        }
    }
}

namespace {

/// Words broken into lines of a width (at spaces, or anywhere in text without them).
QStringList Wrap(const QString& text, const QFont& font, double width, int most) {
    const QFontMetricsF metrics(font);
    QStringList lines;
    QString line;
    const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString& word : words) {
        const QString tried = line.isEmpty() ? word : line + QLatin1Char(' ') + word;
        if (metrics.horizontalAdvance(tried) <= width || line.isEmpty()) {
            line = tried;
        } else {
            lines.append(line);
            line = word;
        }
    }
    if (!line.isEmpty()) {
        lines.append(line);
    }
    if (lines.size() > most) {
        lines = lines.mid(0, most);
        lines.last() = metrics.elidedText(lines.last() + QStringLiteral(" …"), Qt::ElideRight, width);
    }
    for (QString& each : lines) {
        each = metrics.elidedText(each, Qt::ElideRight, width);
    }
    return lines;
}

} // namespace

void HomeWindow::paintEvent(QPaintEvent* event) {
    QElapsedTimer took;
    took.start();
    popup_preview_area = QRectF();
    PaintShelf(event->rect());
    PlaceDictionaries();
    // The popup's preview on the Popup page: told where it stands once the page is at rest.
    if (popup_preview) {
        const double scale = std::min(width() / SheetW, height() / SheetH);
        const bool there = !popup_preview_area.isEmpty() && shelf_pages && pages_at > 0.98 && !wizard_on &&
                           (picker == nullptr || !popup_preview_said.isEmpty()) && AskCard::Current() == nullptr;
        const QRect place = there ? QRectF((width() - SheetW * scale) / 2 + popup_preview_area.x() * scale,
                                           (height() - SheetH * scale) / 2 + popup_preview_area.y() * scale,
                                           popup_preview_area.width() * scale, popup_preview_area.height() * scale).toRect()
                                  : QRect();
        if (place != popup_preview_said) {
            popup_preview_said = place;
            QTimer::singleShot(0, this, [this, place] { popup_preview(place); });
        }
    }
    Pace(took.nsecsElapsed() / 1e6);
    if (TraceFrames()) {
        // With how far the Settings and Statistics pages have come: a change of tab's length.
        Trace().Frame(took.nsecsElapsed() / 1e6, qPrintable(QStringLiteral(", shelf, pages %1 stats %2").arg(pages_at, 0, 'f', 3).arg(stats_at, 0, 'f', 3)));
    }
}

void HomeWindow::Pace(double frame_ms) {
    // A frame as often as the screen shows one (sixty a second was all there was, on any screen:
    // on the Z13's, which shows more, a glide moved in uneven steps), or every
    // second or third of the screen's when a frame takes longer to draw than that, with room
    // left for the keys: never more often than frames can be drawn, never less often than before.
    const double filter_ms = over_frame_ms ? over_frame_ms() : 0;
    if (TraceFrames() && filter_ms > 0) {
        qInfo("CRT filter over the page %.1f ms", filter_ms);
    }
    frame_cost += (std::min(frame_ms + filter_ms, 60.0) - frame_cost) * 0.12;
    // READER_HOME_HZ says the screen's rate instead (60 for the old pace; a test's stand-in screen).
    static const double said = qEnvironmentVariable("READER_HOME_HZ").toDouble();
    const QScreen* on = screen();
    double hertz = said > 0 ? said : on != nullptr ? on->refreshRate() : 60;
    if (hertz < 50 || hertz > 480) {
        hertz = 60;
    }
    const double period = 1000 / hertz;
    // Slower as soon as a frame needs it, faster only once there is room to spare (no flutter).
    const int slower = std::max(1, static_cast<int>(std::ceil(frame_cost * 1.4 / period)));
    const int faster = std::max(1, static_cast<int>(std::ceil(frame_cost * 1.9 / period)));
    if (slower > frame_skip) {
        frame_skip = slower;
    } else if (faster < frame_skip) {
        frame_skip = faster;
    }
    while (frame_skip > 1 && period * frame_skip > 17) {
        --frame_skip;
    }
    const int every = std::max(4, static_cast<int>(std::lround(period * frame_skip)));
    if (every != ticker.interval()) {
        ticker.setInterval(every);
    }
}

void HomeWindow::RunScript(const QStringList& lines) {
    script = lines;
    dry_welcome_off = true; // a script's pictures begin on the library; its "welcome" opens the first steps
    QTimer::singleShot(300, this, &HomeWindow::NextScriptLine);
}

void HomeWindow::NextScriptLine() {
    if (script.isEmpty()) {
        return;
    }
    const QString line = script.takeFirst().trimmed();
    const QString word = line.section(QLatin1Char(' '), 0, 0);
    const QString rest = line.section(QLatin1Char(' '), 1);
    int wait = 120;
    if (word == QStringLiteral("key")) {
        static const QHash<QString, int> keys{{QStringLiteral("Left"), Qt::Key_Left},   {QStringLiteral("Right"), Qt::Key_Right},
                                              {QStringLiteral("Up"), Qt::Key_Up},       {QStringLiteral("Down"), Qt::Key_Down},
                                              {QStringLiteral("Enter"), Qt::Key_Return}, {QStringLiteral("Escape"), Qt::Key_Escape},
                                              {QStringLiteral("Q"), Qt::Key_Q},         {QStringLiteral("E"), Qt::Key_E},
                                              {QStringLiteral("F5"), Qt::Key_F5}, {QStringLiteral("F2"), Qt::Key_F2},
                                              {QStringLiteral("Backspace"), Qt::Key_Backspace},
                                              {QStringLiteral("Space"), Qt::Key_Space}, {QStringLiteral("F4"), Qt::Key_F4},
                                              {QStringLiteral("End"), Qt::Key_End}, {QStringLiteral("Home"), Qt::Key_Home},
                                              {QStringLiteral("S"), Qt::Key_S}, {QStringLiteral("F"), Qt::Key_F},
                                              {QStringLiteral("Delete"), Qt::Key_Delete}};
        // A name of the list, else "/" or one letter or digit (a setting looked for by name).
        int key = keys.value(rest, 0);
        if (key == 0 && rest == QStringLiteral("/")) {
            key = Qt::Key_Slash;
        } else if (key == 0 && rest.size() == 1 && rest[0].isLetterOrNumber()) {
            key = rest[0].toUpper().unicode();
        }
        Key(key);
    } else if (word == QStringLiteral("press")) {
        // A key held down: "press Down 40 33" sends Down 40 times, 33 ms apart, through the
        // event queue as the system's auto-repeat does (then the frames' times, if traced).
        const QString name = rest.section(QLatin1Char(' '), 0, 0);
        const int count = rest.section(QLatin1Char(' '), 1, 1).toInt();
        const int every = std::max(1, rest.section(QLatin1Char(' '), 2, 2).toInt());
        const int key = name == QStringLiteral("Up") ? Qt::Key_Up : name == QStringLiteral("Down") ? Qt::Key_Down
                        : name == QStringLiteral("Left") ? Qt::Key_Left : Qt::Key_Right;
        Trace().Summary();
        for (int i = 0; i < count; ++i) {
            QTimer::singleShot(i * every, this, [this, key, i] {
                QCoreApplication::postEvent(this, new QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier, QString(), i > 0));
            });
        }
        wait = count * every + 600;
        QTimer::singleShot(wait - 10, this, [] { Trace().Summary(); });
    } else if (word == QStringLiteral("click")) {
        const double scale = std::min(width() / SheetW, height() / SheetH);
        const QPointF at((width() - SheetW * scale) / 2 + rest.section(QLatin1Char(' '), 0, 0).toDouble() * scale,
                         (height() - SheetH * scale) / 2 + rest.section(QLatin1Char(' '), 1, 1).toDouble() * scale);
        QMouseEvent press(QEvent::MouseButtonPress, at, mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        mousePressEvent(&press);
        // Let go at once, or an arrow of a number would be held.
        QMouseEvent release(QEvent::MouseButtonRelease, at, mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        mouseReleaseEvent(&release);
    } else if (word == QStringLiteral("shelf-theme")) {
        SetShelfTheme(rest, false);
    } else if (word == QStringLiteral("background")) {
        // "background tea 90": the tea check as it is after 90 seconds.
        SetBackground(rest.section(QLatin1Char(' '), 0, 0), false);
        tea_time = rest.section(QLatin1Char(' '), 1, 1).toDouble();
    } else if (word == QStringLiteral("hover")) {
        // The pointer over a place on the sheet, for pictures of what it lights.
        const QPointF at(rest.section(QLatin1Char(' '), 0, 0).toDouble(), rest.section(QLatin1Char(' '), 1, 1).toDouble());
        ShelfHover(at, true);
    } else if (word == QStringLiteral("wait")) {
        wait = rest.toInt();
    } else if (word == QStringLiteral("type")) {
        // type TEXT: into the card that asks for something ("type 1024"), which "key" then takes;
        // with none, on the wizard's line in hand or into the search for a setting.
        if (AskCard* card = AskCard::Current()) {
            card->Type(rest);
        } else if (!WizardText(0, rest)) {
            SearchText(0, rest);
        }
    } else if (word == QStringLiteral("shot")) {
        grab().save(rest); // as it is this moment, moving or not
    } else if (word == QStringLiteral("shot-screen")) {
        // What the window shows now, with nothing drawn again: what a repaint of a part left behind.
        window()->screen()->grabWindow(window()->winId()).save(rest);
    } else if (word == QStringLiteral("core-options")) {
        // A core's settings page by its console ("core-options ps1"), as the Cores page opens it.
        ShowCoreOptions(rest);
    } else if (word == QStringLiteral("section")) {
        // A section of the settings pages by its name ("section Popup"), its rows in hand.
        ShowSettingsSection(rest);
    } else if (word == QStringLiteral("pick")) {
        // pick NAME: that row of the settings section in hand taken, as Enter does: its list
        // ("pick Backlog font"), the card it is typed in, or what it opens.
        const QList<Item> items = Items();
        bool opened = false;
        if (axis_choice >= 0 && axis_choice < items.size()) {
            const QList<Row> rows = Rows(items[axis_choice]);
            for (int i = 0; i < rows.size() && !opened; ++i) {
                if (rows[i].setting >= 0 && QLatin1String(SettingRows[rows[i].setting].name) == rest) {
                    RowChoice(items[axis_choice]) = i; // a row in a closed group is not here: "group NAME" first
                    pages_rows = true;
                    Accept();
                    opened = true;
                }
            }
        }
        if (!opened) {
            qWarning("pick: no row \"%s\" here", qUtf8Printable(rest));
        }
    } else if (word == QStringLiteral("search-games")) {
        // search-games TEXT: the search for a game with that typed; "key" goes on from there.
        SearchGames(rest);
    } else if (word == QStringLiteral("group")) {
        // group NAME: a group of the settings section in hand opened or closed ("group Text server").
        const Item item = Items().value(axis_choice);
        for (int i = 0; i < SettingCount; ++i) {
            const QString name = QString::fromLatin1(SettingRows[i].name);
            if (SettingRows[i].host == 4 && item.system == QLatin1String(SettingRows[i].section) &&
                (name == rest || name == QStringLiteral("Group: ") + rest)) {
                OpenGroup(item, i, !OpenGroups().contains(name));
            }
        }
    } else if (word == QStringLiteral("settings")) {
        // The settings window at a tab ("settings Save sync"), for pictures of it.
        if (open_settings) {
            open_settings(rest);
        }
    } else if (word == QStringLiteral("screen")) {
        // Every window shown (the settings window too), each its own picture where it stands:
        // a stand-in screen gives no picture of itself.
        QImage canvas(this->screen() ? this->screen()->geometry().size() : QSize(1280, 720), QImage::Format_RGB32);
        canvas.fill(Qt::black);
        QPainter painter(&canvas);
        // This page's window under the others, then the windows, then the tool windows (the text
        // strip), a lookup's popup last: the list itself comes in no set order.
        QList<QWidget*> tops = QApplication::topLevelWidgets();
        const auto layer = [this](const QWidget* top) {
            if (top == window()) {
                return 0;
            }
            if (top->windowType() != Qt::Tool) {
                return 1;
            }
            return top->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus) ? 3 : 2;
        };
        std::stable_sort(tops.begin(), tops.end(), [&layer](const QWidget* a, const QWidget* b) { return layer(a) < layer(b); });
        for (QWidget* top : tops) {
            if (top->isVisible() && !top->isMinimized()) {
                painter.drawPixmap(top->frameGeometry().topLeft(), top->grab());
            }
        }
        painter.end();
        canvas.save(rest);
    } else if (word == QStringLiteral("welcome")) {
        OpenWelcome();
    } else if (word == QStringLiteral("welcome-first")) {
        dry_welcome_off = false; // what a first start, or the one after it, shows by itself
        WelcomeIfFirst();
    } else if (word == QStringLiteral("pad")) {
        // pad xbox|playstation|nintendo|off|auto: the feet as with that controller in hand, for a picture.
        pad_forced = rest == QStringLiteral("xbox") ? 0 : rest == QStringLiteral("playstation") ? 1 : rest == QStringLiteral("nintendo") ? 2
                     : rest == QStringLiteral("off") ? -1 : -2;
        update();
    } else if (word == QStringLiteral("choose")) {
        // choose PATH: the next folder Add game asks for is PATH, with no chooser shown.
        script_choice = rest.trimmed();
    } else if (word == QStringLiteral("dialog")) {
        // dialog MS FILE: a window that stops the page while it is open (the dictionaries, Anki
        // setup, the game scripts), pictured MS from now and closed. Said before the key that
        // opens it: the script stands still until such a window is closed.
        const int ms = rest.section(QLatin1Char(' '), 0, 0).toInt();
        const QString file = rest.section(QLatin1Char(' '), 1).trimmed();
        QTimer::singleShot(ms, qApp, [file] {
            if (QWidget* modal = QApplication::activeModalWidget()) {
                modal->grab().save(file);
                modal->close();
            }
        });
    } else if (word == QStringLiteral("grab")) {
        // The page at rest: what glides or fades is finished first.
        repaint();
        shelf_at = shelf_choice;
        stage_at = shelf_stage ? 1 : 0;
        pages_at = shelf_pages ? 1 : 0;
        wizard_at = wizard_on ? 1 : 0;
        repaint();
        grab().save(rest);
    } else if (word == QStringLiteral("window-size")) {
        // window-size W H: the program's window at that size, for pictures of small and wide ones.
        window()->resize(rest.section(QLatin1Char(' '), 0, 0).toInt(), rest.section(QLatin1Char(' '), 1, 1).toInt());
    } else if (word == QStringLiteral("menu-text")) {
        SetMenuText(rest.toInt(), false);
    } else if (word == QStringLiteral("reduce-motion")) {
        SetReducedMotion(rest == QStringLiteral("on"), false);
    } else if (word == QStringLiteral("reload")) {
        ReloadKeepingChoice();
        Changed();
    } else if (word == QStringLiteral("start")) {
        // start TITLE|ID: a game of the library started as the shelf starts it (a PC title's
        // program too, pc_launch.h).
        Reload();
        for (const Game& game : library.games) {
            if (game.title == rest || game.id == rest) {
                if (!core_player || !core_player(game.app, game.path)) {
                    Say(QStringLiteral("Couldn't start %1").arg(rest));
                }
                break;
            }
        }
    } else if (word == QStringLiteral("lines-add")) {
        // lines-add websocket|clipboard TITLE: what the Settings page's rows do, without their window.
        AddLinesTitle(rest.section(QLatin1Char(' '), 0, 0), rest.section(QLatin1Char(' '), 1));
    } else if (word == QStringLiteral("dictionaries")) {
        // The settings at Dictionaries, as the Quick menu's Dictionaries… opens them.
        ShowDictionaries();
    } else if (word == QStringLiteral("grab-all")) {
        // The program's whole window, with what stands over the page.
        repaint();
        window()->grab().save(rest);
    } else if (word == QStringLiteral("saves")) {
        // The settings at Saves: its tab by number (0 Save states, 1 Game saves, 2 Sync).
        ShowSaves(rest.toInt());
    } else if (word == QStringLiteral("saves-search") && saves_panel) {
        saves_panel->Search(rest);
    } else if (word == QStringLiteral("saves-click") && saves_panel) {
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            saves_panel->ClickAt(QPointF(parts[0].toDouble(), parts[1].toDouble()), parts.value(2));
        }
    } else if (word == QStringLiteral("saves-key") && saves_panel) {
        saves_panel->Key(QKeySequence::fromString(rest)[0].key());
    } else if (word == QStringLiteral("ocr")) {
        // The settings at OCR: "ocr games", "ocr engines" or "ocr hooks" (the Games tab without a word).
        ShowOcr(rest.trimmed() == QStringLiteral("engines") ? OcrPanel::Engines : rest.trimmed() == QStringLiteral("hooks") ? OcrPanel::TextHooks : OcrPanel::Games);
    } else if (word == QStringLiteral("ocr-search") && ocr_panel) {
        ocr_panel->Search(rest);
    } else if (word == QStringLiteral("ocr-click") && ocr_panel) {
        // ocr-click X Y: in the page's own units, 812 by 552 from its corner.
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            ocr_panel->ClickAt(QPointF(parts[0].toDouble(), parts[1].toDouble()));
        }
    } else if (word == QStringLiteral("ocr-key") && ocr_panel) {
        ocr_panel->Key(QKeySequence::fromString(rest)[0].key());
    } else if (word == QStringLiteral("scripts")) {
        // The settings at Game scripts: every console's games, or one console's (its key).
        ShowScripts(rest);
    } else if (word == QStringLiteral("boxart")) {
        // The box art window for the title in hand on the shelf.
        FindArt();
    } else if (word == QStringLiteral("boxart-run")) {
        // As Enter on the Library page's "Set box art" ("boxart-run every": its second choice), and
        // with "missing" first on the row for the supported games that are not in the library.
        BoxArtRun(rest.startsWith(QStringLiteral("missing")) ? ArtGames::NotInLibrary : ArtGames::Library, rest.endsWith(QStringLiteral("every")));
    } else if (word == QStringLiteral("boxart-click") && box_art) {
        // boxart-click X Y: in the box's own units (1120 by 640), from its corner.
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            box_art->ClickAt(QPointF(parts[0].toDouble(), parts[1].toDouble()));
        }
    } else if (word == QStringLiteral("boxart-web") && box_art) {
        box_art->ShowWeb();
    } else if (word == QStringLiteral("boxart-picture") && box_art) {
        // boxart-picture FILE: a picture taken as if pasted.
        box_art->TakePicture(QImage(rest), QStringLiteral("From the clipboard"), QFileInfo(rest).fileName());
    } else if (word == QStringLiteral("cores")) {
        // The settings at Cores: the list, or one core's page (its id).
        ShowCores(rest);
    } else if (word == QStringLiteral("cores-search") && cores_panel) {
        cores_panel->Search(rest);
    } else if (word == QStringLiteral("cores-file") && cores_panel) {
        // cores-file ZIP: as FROM FILE… with that file chosen.
        cores_panel->AskFile(rest);
    } else if (word == QStringLiteral("cores-click") && cores_panel) {
        // cores-click X Y: on the page, from its corner (at 440, 92 of the page).
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            cores_panel->ClickAt(QPointF(parts[0].toDouble(), parts[1].toDouble()));
        }
    } else if (word == QStringLiteral("scripts-search") && scripts_panel) {
        scripts_panel->Search(rest);
    } else if (word == QStringLiteral("scripts-click") && scripts_panel) {
        // scripts-click X Y [ctrl|shift]: on the list, from its corner (at 440, 92 of the page).
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            scripts_panel->ClickAt(QPointF(parts[0].toDouble(), parts[1].toDouble()), parts.value(2));
        }
    } else if (word == QStringLiteral("dictionaries-search") && dictionary_panel) {
        // What the Dictionaries page's search has typed in it.
        dictionary_panel->Search(rest);
    } else if (word == QStringLiteral("dictionaries-kind") && dictionary_panel) {
        // A kind as the filter (Words, Grammar, Kanji, Frequency, Pitch, Names), or none: all.
        dictionary_panel->ChooseKind(rest);
    } else if (word == QStringLiteral("dictionaries-type") && dictionary_panel) {
        // The type (the popup's tab) of what is marked, else the row in hand: Words, Grammar,
        // Kanji, Names, or Automatic.
        dictionary_panel->SetType(rest);
    } else if (word == QStringLiteral("dictionaries-cards") && dictionary_panel) {
        // What the marked (else the row in hand) are on Anki cards: monolingual, bilingual,
        // exclude, or none.
        dictionary_panel->SetCards(rest);
    } else if (word == QStringLiteral("dictionaries-click") && dictionary_panel) {
        // dictionaries-click X Y [ctrl|shift]: a click on the list, at a place of the sheet
        // measured from the list's corner (at 440, 92 of the page).
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            dictionary_panel->ClickAt(QPointF(parts[0].toDouble(), parts[1].toDouble()), parts.value(2));
        }
    } else if (word == QStringLiteral("dictionaries-hover") && dictionary_panel) {
        // dictionaries-hover X Y: the pointer over the list there, no button held (as above).
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 2) {
            dictionary_panel->HoverAt(QPointF(parts[0].toDouble(), parts[1].toDouble()));
        }
    } else if (word == QStringLiteral("dictionaries-drag") && dictionary_panel) {
        // dictionaries-drag X1 Y1 X2 Y2: rows dragged on the list (its corner's measures, as above).
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 4) {
            dictionary_panel->DragAt(QPointF(parts[0].toDouble(), parts[1].toDouble()), QPointF(parts[2].toDouble(), parts[3].toDouble()));
        }
    } else if (word == QStringLiteral("dictionaries-hold") && dictionary_panel) {
        // dictionaries-hold X1 Y1 X2 Y2: a drag taken from X1 Y1 and held at X2 Y2, not let go
        // (a picture of the drag, a wait while it scrolls); dictionaries-release lets it go there.
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 4) {
            dictionary_panel->HoldAt(QPointF(parts[0].toDouble(), parts[1].toDouble()), QPointF(parts[2].toDouble(), parts[3].toDouble()));
        }
    } else if (word == QStringLiteral("dictionaries-release") && dictionary_panel) {
        dictionary_panel->Release();
    } else if (word == QStringLiteral("dictionaries-setup-export") && dictionary_panel) {
        // dictionaries-setup-export PATH and dictionaries-setup-import PATH: the page's SETUP…
        // without its file chooser.
        dictionary_panel->ExportSetup(rest);
    } else if (word == QStringLiteral("dictionaries-setup-import") && dictionary_panel) {
        dictionary_panel->ImportSetup(rest);
    } else if (word == QStringLiteral("dictionaries-updates")) {
        // dictionaries-updates check|apply: the page's Check for updates, and its Update N.
        if (dictionaries != nullptr) {
            if (rest == QStringLiteral("apply")) {
                dictionaries->ApplyUpdates();
            } else {
                dictionaries->CheckUpdates();
            }
        }
    } else if (word == QStringLiteral("dictionaries-import")) {
        // dictionaries-import PATH|PATH...: files or folders, as the page's Import takes them,
        // without the file chooser ('|' between them, as a path may have spaces).
        if (dictionaries != nullptr) {
            dictionaries->Import(rest.split(QLatin1Char('|'), Qt::SkipEmptyParts));
        }
    } else if (word == QStringLiteral("lines-address")) {
        SetLinesAddress(rest);
    } else if (word == QStringLiteral("wizard")) {
        // The wizard that adds a title ("wizard engine": the OCR engine's choice alone; "wizard
        // texthooker" and "wizard console": the ways that Settings › Library opens).
        OpenWizard(rest == QStringLiteral("engine") ? 1 : rest == QStringLiteral("texthooker") ? 3 : rest == QStringLiteral("console") ? 4 : 0);
    } else if (word == QStringLiteral("wizard-window")) {
        // The game window whose title has these words, chosen among the wizard's (for its pictures).
        WizardChooseWindow(rest);
    } else if (word == QStringLiteral("wizard-hook")) {
        // The window chosen on the wall, as when no text was found and CHOOSE TEXT HOOK is pressed.
        WallByHand();
    } else if (word == QStringLiteral("window-maximize")) {
        window()->showMaximized(); // as the title bar's button does
    } else if (word == QStringLiteral("window-say")) {
        // How the window stands, for a test to read in the log.
        qInfo("window: %s, %s", window()->isVisible() ? "shown" : "hidden",
              window()->isFullScreen() ? "full screen" : window()->isMaximized() ? "maximized" : "normal");
    } else if (word == QStringLiteral("drag")) {
        // drag X1 Y1 X2 Y2 (on the sheet): the pointer pressed, moved and let go.
        const QStringList at = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (at.size() == 4 && !wizard_on) {
            const double fit = std::min(width() / SheetW, height() / SheetH);
            const QPointF from(at[0].toDouble(), at[1].toDouble()), to(at[2].toDouble(), at[3].toDouble());
            const auto send = [&](QEvent::Type type, double part, Qt::MouseButton button, Qt::MouseButtons buttons) {
                const QPointF on = from + (to - from) * part;
                const QPointF local((width() - SheetW * fit) / 2 + on.x() * fit, (height() - SheetH * fit) / 2 + on.y() * fit);
                QMouseEvent event(type, local, mapToGlobal(local), button, buttons, Qt::NoModifier);
                QCoreApplication::sendEvent(this, &event);
            };
            send(QEvent::MouseButtonPress, 0, Qt::LeftButton, Qt::LeftButton);
            for (int i = 1; i <= 8; ++i) {
                send(QEvent::MouseMove, i / 8.0, Qt::NoButton, Qt::LeftButton);
            }
            send(QEvent::MouseButtonRelease, 1, Qt::LeftButton, Qt::NoButton);
        } else if (at.size() == 4) {
            ShelfClick(QPointF(at[0].toDouble(), at[1].toDouble()));
            if (wizard_on) {
                WizardDrag(QPointF(at[2].toDouble(), at[3].toDouble()), true);
            }
        }
    } else if (word == QStringLiteral("hook-add")) {
        // hook-add ENGINE PROGRAM SCRIPT|- [THREAD,THREAD] TITLE: a title read by a hook, without the wizard (a test's).
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 5) {
            Lines::Title hook;
            hook.engine = parts[0];
            hook.process = parts[1];
            hook.script = parts[2] == QStringLiteral("-") ? QString() : parts[2];
            hook.threads = parts[3] == QStringLiteral("-") ? QStringList() : parts[3].split(QLatin1Char(','), Qt::SkipEmptyParts);
            AddHookTitle(rest.section(QLatin1Char(' '), 4), hook);
        }
    } else if (word == QStringLiteral("ocr-service")) {
        // ocr-service ADDRESS SOURCE TOKEN: the OCR service's settings, and OCR runs there.
        SetOcrService(rest.section(QLatin1Char(' '), 0, 0), rest.section(QLatin1Char(' '), 1, 1), rest.section(QLatin1Char(' '), 2, 2));
    } else if (word == QStringLiteral("ocr-where")) {
        // ocr-where builtin|service
        SetOcrWhere(rest.trimmed() == Lines::OcrOnService);
    } else if (word == QStringLiteral("ocr-add")) {
        // ocr-add X Y W H WINDOW|TITLE: a window read by OCR, without the wizard (a test's).
        const QStringList parts = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const QString names = rest.section(QLatin1Char(' '), 4);
        if (parts.size() >= 5) {
            AddWindowTitle(names.section(QLatin1Char('|'), 1), names.section(QLatin1Char('|'), 0, 0),
                           QRectF(parts[0].toDouble(), parts[1].toDouble(), parts[2].toDouble(), parts[3].toDouble()));
        }
    } else if (script_more && script_more(word, rest)) {
        // A word of a box over the pages (anki-open, anki-click X Y, anki-set WHAT VALUE).
    } else if (word == QStringLiteral("quit")) {
        window()->close();
        return;
    } else if (script_commands) {
        script_commands(word, rest);
    }
    QTimer::singleShot(wait, this, &HomeWindow::NextScriptLine);
}

#include "shelf_page.inc"
#include "setting_rows.inc"
#include "history_page.inc"
#include "wizard_page.inc"
#include "wizard_hooks.inc"
#include "wizard_wall.inc"
#include "wizard_core_hooks.inc"
#include "welcome_page.inc"
#include "home_dictionaries.inc"

bool HomeWindow::OpenPick(int row) {
    Pick pick = PickAt(row);
    if (pick.said.isEmpty() || !pick.take) {
        return false;
    }
    OpenChoices(pick.title, pick.said, pick.now, pick.take, pick.focus, RowPlace());
    if (picker != nullptr && pick.sample.paint) {
        picker->SetSample(pick.sample);
    }
    return true;
}

QRectF HomeWindow::RowPlace() {
    if (!shelf_pages) {
        return {};
    }
    const QRectF row = row_places.value(RowChoice(Items()[axis_choice]));
    if (row.isEmpty()) {
        return {};
    }
    const double scale = std::min(width() / SheetW, height() / SheetH);
    return {(width() - SheetW * scale) / 2 + row.x() * scale, (height() - SheetH * scale) / 2 + row.y() * scale, row.width() * scale, row.height() * scale};
}

ChoicePicker::Colours HomeWindow::PickerColours() {
    // The page's own colours and type: the theme's.
    ChoicePicker::Colours colours;
    colours.scale = std::min(width() / SheetW, height() / SheetH);
    if (!shelf_look) {
        ShelfLoad();
    }
    const ShelfLook& l = *shelf_look;
    colours.card = l.raised.isValid() && l.raised.alpha() > 0 ? l.raised : l.ground;
    colours.txt = l.ink;
    colours.sel = l.ink;
    colours.dim = l.muted;
    colours.accent = l.accent;
    colours.rule = l.rule.isValid() && l.rule.alpha() > 0 ? l.rule : l.muted;
    colours.title = ShelfFont(l.mono, 11, 0.14, colours.scale);
    colours.row = ShelfFont(l.text, 16, 0, colours.scale);
    return colours;
}

void HomeWindow::OpenChoices(const QString& title, const QStringList& said, int now, std::function<void(int)> take,
                             std::function<void(int)> focus, const QRectF& beside, const QString& note) {
    if (said.isEmpty()) {
        return;
    }
    if (picker) {
        // Close any fading picker immediately so it isn't captured in the new blur or able to steal focus later.
        picker->hide();
        delete picker;
        picker = nullptr;
    }
    ChoicePicker::Colours colours = PickerColours();
    if (!beside.isEmpty()) {
        colours.beside = beside;
        colours.row = shelf_look ? ShelfFont(shelf_look->text, 14, 0, colours.scale) : colours.row;
    }
    sounds.Play(Sound::Select);
    if (focus && !beside.isEmpty()) {
        // What is tried can be the page's own look: the list follows it.
        focus = [this, focus = std::move(focus)](int index) {
            focus(index);
            if (picker != nullptr && shelf_look) {
                ChoicePicker::Colours now = PickerColours();
                now.row = ShelfFont(shelf_look->text, 14, 0, now.scale);
                picker->SetColours(now);
            }
            update();
        };
    }
    picker = ChoicePicker::Open(this, title, said, now, colours, std::move(take), std::move(focus), note);
}

} // namespace Home
