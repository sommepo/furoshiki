// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Main Furoshiki window showing the game library per console, aggregated reading statistics,
// emulator menus, and shared settings. Custom-painted on a virtual 1280x720 canvas scaled to the
// window using the selected theme (shelf/*.json), with keyboard, mouse, and controller input.

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <QColor>
#include <QFont>
#include <QImage>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QWidget>
#include "ask_card.h"
#include "choice_picker.h"
#include "line_titles.h"
#include "cover_files.h"
#include "library.h"
#include "dictionary_shelf.h"
#include "script_shelf.h"
#include "look.h"
#include "play_settings.h"
#include "sounds.h"
#include "steam_pad.h"
#include "page_theme.h"
#include "window_sizing.h"

#include "dictionary_panel.h"
#include "box_art_box.h"

namespace Home::Hooks::Agent {
struct Script;
}

namespace Home {
class ScriptsPanel;
class CoresPanel;
class SavesPanel;
class OcrPanel;
class CoreShelf;
namespace Windows {
struct Entry;
}
namespace Hooks {
struct Program;
}
namespace Art {
class Finder;
struct Want;
struct PreviewGame;
}

class ChoicePicker;

class HomeWindow : public QWidget {
    Q_OBJECT

public:
    /// How a game's text is read, as each game in the library is marked (PutReadBy).
    enum class ReadBy { Script, Hook, Ocr, None };

    explicit HomeWindow(QWidget* parent = nullptr);
    ~HomeWindow() override;

    /// Commands for a test, one a line: "key Right", "click 640 360", "wait 300",
    /// "grab FILE" (the page at rest), "shot FILE" (as it is, moving or not), "reload",
    /// "shelf-theme KEY", "quit" (all of them: home/docs/guide/testing.md).
    /// They run one after the other once the window is up; what they set is not kept.
    void RunScript(const QStringList& lines);
    /// Starts nothing: what would be started is written to standard output (tests).
    void SetDryRun(bool dry) {
        dry_run = dry;
    }
    /// Keeps the window out of full screen whatever the setting says (--window).
    void SetWindowed(bool windowed) {
        window_forced = windowed;
    }
    /// Shows the window as the setting (and --window) say.
    void ShowAsSet();
    void PlaceFirst();
    WindowSizing& Sizing() { return sizing; }
    /// What the shelf calls a title, and the front of its box (else its own picture's file):
    /// the companion's head (companion_window.h).
    [[nodiscard]] QString ShelfNameOf(const QString& id, const QString& title) const;
    [[nodiscard]] QPixmap TitleCoverOf(const QString& id, const QString& cover);
    /// Who plays a game in this program (the cores: main_window.h): asked with the game's app
    /// and file before that app is started; true when it took the game.
    void SetCorePlayer(std::function<bool(const QString& app, const QString& path)> player) {
        core_player = std::move(player);
    }
    /// The consoles this program plays itself (its cores) and the settings for playing them:
    /// with any, a CONSOLES page shows those settings, for all consoles or one.
    void SetConsoles(QList<PlayConsole> list, PlaySettings* store) {
        const QString prev_layer = console_layer > 0 && console_layer <= consoles.size() ? consoles[console_layer - 1].key : QString();
        const QString prev_core = core_page > 0 && core_page <= consoles.size() ? consoles[core_page - 1].key : QString();
        consoles = std::move(list);
        ForgetMissing();
        play = store;
        auto find_key = [&](const QString& key) {
            if (key.isEmpty()) {
                return 0;
            }
            for (int i = 0; i < consoles.size(); ++i) {
                if (consoles[i].key == key) {
                    return i + 1;
                }
            }
            return 0;
        };
        const int next_layer = find_key(prev_layer);
        if (next_layer != console_layer || next_layer == 0) {
            console_game = 0;
        }
        console_layer = next_layer;
        core_page = find_key(prev_core);
        // Each console's own folders of games under the folders for all of them.
        SetSubRows(QStringLiteral("Group: Game folders"), {[this] {
            QList<SubRow> rows;
            for (const PlayConsole& console : std::as_const(consoles)) {
                const qsizetype n = play != nullptr ? play->Folders(console.key).size() : 0;
                rows.append({console.name, n == 0 ? QStringLiteral("None") : n == 1 ? QStringLiteral("1 folder") : QStringLiteral("%1 folders").arg(n), n > 0});
            }
            return rows;
        }, [this](int row) {
            if (row < consoles.size()) {
                GameFolders(consoles[row].key, consoles[row].name, false);
            }
        }, [this](int row) {
            if (row < consoles.size()) {
                GameFolders(consoles[row].key, consoles[row].name, true);
            }
        }});
        Clamp();
        Changed();
    }
    /// A console's games the program plays, for the CONSOLES page's settings of one game.
    struct ConsoleGame {
        QString id, title;
    };
    void SetConsoleGames(const QString& console, QList<ConsoleGame> games) {
        if (console == LayerConsole() && console_game > games.size()) {
            console_game = 0;
        }
        console_games[console] = std::move(games);
        Changed();
    }
    /// The folders the last games search found by themselves (Settings › Library › Find game folders).
    void SetFoundFolders(const QStringList& folders) {
        found_folders = folders;
        Changed();
    }
    /// Required console system files (BIOS, firmware, keys) and their target directory
    /// (provided by main_window.cpp). `folders_changed` fires when a console's game directories
    /// are updated from the page.
    struct ConsoleSetup {
        QString system_folder; ///< Where the console's BIOS, firmware or keys go
        QString status;        ///< What is there, or what is missing, in a few words
        bool ready{true};      ///< Nothing missing that its games need
        bool zipped{};         ///< Only an archive (.zip/.7z/.rar) is in the folder
    };
    void SetConsoleSetup(std::function<ConsoleSetup(const QString& console)> setup,
                         std::function<void(const QString& console)> folders_changed) {
        console_setup = std::move(setup);
        console_folders_changed = std::move(folders_changed);
    }
    /// A console's or a game's own Anki deck: `ask` gets Anki's decks on a thread of its own and
    /// answers on the main one (the deck of Anki setup, the names, or what went wrong); `make`
    /// makes a deck that is not there yet, and then runs its callback with what went wrong, or nothing.
    struct AnkiDecks {
        std::function<QString()> usual;
        std::function<void(std::function<void(const QStringList& decks, const QString& problem)>)> ask;
        std::function<void(const QString& deck, std::function<void(const QString& problem)>)> make;
        std::function<bool(const QString& console)> scenes; ///< Whether cards of the console can have scene links
    };
    void SetAnkiDecks(AnkiDecks hooks) {
        anki_decks = std::move(hooks);
    }
    [[nodiscard]] static QString TitleRecordKey(const QString& id);
    /// The VNDB entry of the game's title record; empty: none.
    [[nodiscard]] static QString VndbOf(const QString& id);
    /// Active shelf theme palette for in-game overlays (Game menu, Backlog, Explain).
    [[nodiscard]] ChoicePicker::Colours ShelfThemeColours(int win_w, int win_h) const;
    /// The same for a card that asks (ask_card.h) over `over`, at that widget's size.
    [[nodiscard]] AskCard::Colours AskColours(QWidget* over);
    /// Opens the settings window (F2, and the Settings page's first row), at a tab by its name
    /// ("Save sync", "Achievements", "Text server"), or as it was (empty).
    void SetSettingsWindow(std::function<void(const QString& tab)> open) {
        open_settings = std::move(open);
    }
    /// Where the popup's live preview stands on the Popup page, in this widget's own pixels; an
    /// empty rectangle when that page is not shown. Called when it changes (the main window
    /// draws the preview there with the reader's popup page).
    void SetPopupPreview(std::function<void(const QRect& place)> place) {
        popup_preview = std::move(place);
    }
    /// Called while the Popup theme picker highlights a choice (or -1 on cancel), so the live
    /// popup preview at the bottom of the Popup page renders each theme before it is chosen.
    void SetPopupThemePreview(std::function<void(int)> preview) {
        popup_theme_preview = std::move(preview);
    }
    /// What the Settings pages' rows of the program's own show (RetroAchievements, the
    /// popup's...), by the row's name.
    void SetSettingValue(std::function<QString(const QString& row)> value) {
        setting_value = std::move(value);
    }
    /// Rows of the Settings pages that do nothing just now because of another setting, left off
    /// their page meanwhile (Maximum height while Fit height to entry is on).
    /// `idle` answers with the row that decides it, where a search for the hidden one goes; empty
    /// for a row that does something.
    void SetRowIdle(std::function<QString(const QString& row)> idle);
    /// What a settings row is, which its sign at the right says and a click, Enter and the arrows
    /// follow: a switch, a list to choose from, a number with two arrows, something typed, a way
    /// to another page or window, or only said.
    enum class Sign { None, Switch, List, Number, Typed, Opens };
    [[nodiscard]] static Sign SignOf(const PlaySetting& setting);
    /// The same for the program's own rows, by their names.
    void SetSettingKind(std::function<Sign(const QString& row)> kind) {
        setting_kind = std::move(kind);
    }
    /// A number row's value and ends, for the card it is typed in.
    struct NumberRow {
        int now{}, low{}, high{}, step{1};
        int least{};  ///< The smallest above `low` that does anything (PlaySetting::least)
        QString more; ///< After the range under the field: " characters, 0 for off"
    };
    void SetSettingNumber(std::function<std::optional<NumberRow>(const QString& row)> of, std::function<void(const QString& row, int value)> take) {
        setting_number = std::move(of);
        setting_number_take = std::move(take);
    }
    /// A row of the program's under a group of the settings: a console, the game playing.
    struct SubRow {
        QString name;
        QString value;
        bool own{}; ///< Its value is its own, not one it takes from all consoles
    };
    struct SubRows {
        std::function<QList<SubRow>()> rows;
        std::function<void(int row)> open;
        std::function<void(int row)> reset; ///< Backspace, where it does something
    };
    /// The rows under a group, after the table's own, by the group's name.
    void SetSubRows(const QString& group, SubRows rows) {
        sub_rows.insert(group, std::move(rows));
    }
    /// Callbacks to query whether a host-managed setting has an explicit override and to reset it
    /// to its default, plus stepping an external setting row via left/right arrows.
    void SetSettingReset(std::function<bool(const QString& row)> is_set, std::function<void(const QString& row)> reset) {
        setting_is_set = std::move(is_set);
        setting_reset = std::move(reset);
    }
    void SetSettingStep(std::function<void(const QString& row, int step)> step) {
        setting_step = std::move(step);
    }
    /// A box of the program's over the pages (the Anki setup, anki_box.h): its keys first,
    /// whether it is up, the pages' look when that changes, and script words the pages do not know.
    std::function<bool(int key)> over_key;
    /// The backlog of a game over the library, searched for `search` where that is not empty.
    std::function<void(const QString& game, const QString& search)> open_backlog;
    /// What was read of the games is asked for again: lines were counted or removed.
    void ForgetReadings() {
        title_readings.clear();
        update();
    }
    /// Asks for a title's status on Jiten (jiten_list.h), by its deck there.
    std::function<void(qint64 deck, const QString& title)> jiten_status;
    /// Whether something of the game's last session can still be saved, or was.
    enum class SessionSave { None, Unsaved, Saved };
    /// Its clips as one recording, and saving that; where it was saved, opening its folder.
    std::function<SessionSave(const QString& id)> session_audio;
    std::function<void()> save_session_audio;
    /// Its reading log, and saving that; where it was saved, opening the list of them.
    std::function<SessionSave(const QString& id)> session_log;
    std::function<void()> save_session_log;
    /// The deck on Jiten that is this game and no more; 0 where there is none.
    [[nodiscard]] static qint64 JitenDeckOf(const QString& game);
    /// What is drawn over each finished frame costs this many milliseconds more (the CRT filter).
    std::function<double()> over_frame_ms;
    /// The library's games as the CRT filter's preview looks for a screenshot of one (preview_shots.h).
    [[nodiscard]] QList<Art::PreviewGame> PreviewGames() const;
    std::function<bool()> over_open;
    std::function<void(const DictionaryPanel::Style& style)> page_dressed;
    std::function<bool(const QString& word, const QString& rest)> script_more;
    /// The Anki setup was put away: the first steps go on from it, the page says its row again.
    void AnkiClosed();
    /// 0 a move, 1 a choice taken, 2 back, 3 refused: the pages' sounds, for such a box.
    void PlayPageSound(int which);
    /// The choices of a row of the program's that is a choice, as the pages say them, and which
    /// is in use (-1 when the row is no choice); the picker takes one by stepping to it.
    void SetSettingChoices(std::function<std::pair<QStringList, int>(const QString& row)> choices) {
        setting_choices = std::move(choices);
    }
    /// What each choice of a row of the program's looks like in its picker (none: no sample).
    void SetSettingSample(std::function<ChoicePicker::Sample(const QString& row)> sample) {
        setting_sample = std::move(sample);
    }
    /// Shows the settings anew after they were changed elsewhere.
    void SettingsChanged() {
        Changed();
    }
    /// Save sync in the program (built with its cores): what the Settings page's row shows,
    /// and its window.
    void SetSaveSync(std::function<QString()> state, std::function<void()> open) {
        save_sync_state = std::move(state);
        save_sync_open = std::move(open);
        Changed();
    }
    /// Reads the apps' files again (the program has written its own), keeping the choice.
    /// Takes a game whose file is gone off the shelf (its page's question was answered so).
    void RemoveMissing(const QString& id, const QString& path);
    /// The files of the library's games that the last search did not find: said on their pages.
    void SetMissingFiles(QSet<QString> paths) {
        missing_files = std::move(paths);
    }
    /// The library as the page has it.
    [[nodiscard]] const Library& Listed() const {
        return library;
    }
    void Refresh() {
        refresh_soon.stop();
        ReloadKeepingChoice();
        Changed();
    }
    /// The page drawn again with the library as it was read last.
    void Redraw() {
        shelf_stale = true;
        Changed();
    }
    /// The same as Refresh a moment later, once for several files written one after another.
    void RefreshSoon() {
        if (!refresh_soon.isActive()) {
            refresh_soon.start();
        }
    }
    /// A game plays in the program's window over this page: the page takes no keys, and the
    /// Steam Controller is the game's (Steam(), its ButtonChanged and AxisChanged).
    void SetPlaying(bool on) {
        playing_game = on;
        pad.SetGameMode(on || pc_game_in_front);
    }
    /// A PC game Furoshiki reads is the window in front (pc_keys.h): the Steam Controller stays
    /// Furoshiki's beside it, and its buttons are the game's (ButtonChanged, AxisChanged).
    void SetPcGameInFront(bool on) {
        if (on != pc_game_in_front) {
            pc_game_in_front = on;
            pad.SetGameMode(playing_game || on);
            pad.SetActive(PadIsOurs());
        }
    }
    /// Whether the Steam Controller is Furoshiki's: nothing it started runs and one of its own
    /// windows is in front (this one, the lookup popup, a dialog), or a PC game it reads is.
    [[nodiscard]] bool PadIsOurs() const;
    [[nodiscard]] SteamPad& Steam() {
        return pad;
    }
    /// What the reader kept of a title on this device: its lines, oldest first (the newest two
    /// hundred), how many there are in all, and what was read of it on each of its last days.
    struct TitleReading {
        struct Line {
            QString speaker, text;
            qint64 time{};
            bool counted{}; ///< Counted in the statistics (false: read while they were paused)
        };
        QList<Line> lines; ///< Oldest first
        /// The line the shelf shows as the last one read: the newest counted line, else the newest.
        /// Call only when `lines` is not empty.
        [[nodiscard]] const Line& LastRead() const {
            for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
                if (it->counted) {
                    return *it;
                }
            }
            return lines.last();
        }
        qint64 line_count{};
        QList<QPair<QString, qint64>> days; ///< Newest first: the day, its characters
    };
    void SetTitleReading(std::function<TitleReading(const QString& game)> read) {
        title_reading = std::move(read);
    }
    /// The study tracker's address ("http://host:8788"; empty: none), a setting of this device.
    /// Says `text` along the page's foot for a few seconds.
    void Say(const QString& text);
    /// A short list of actions over the page (as Game folders' picker), for the program's rows.
    void Choose(const QString& title, const QStringList& said, std::function<void(int)> take, int now = 0) {
        OpenChoices(title, said, now, std::move(take));
    }
    /// The folder DS games keep their saves in, for resume notes that do not say where their
    /// game's save is; empty where it is not known.
    void SetDsSaves(std::function<QString()> folder) {
        ds_saves = std::move(folder);
    }
    /// Which other device read each game last, and when (services.h): said on a title's stage
    /// where that is later than this device's own last day.
    void SetElsewhere(QHash<QString, QPair<QString, QString>> read) {
        elsewhere = std::move(read);
        update();
    }
    /// The settings pages, shown now; `back` is where leaving them goes (a game they were
    /// opened over), none: the shelf.
    void OpenPages(std::function<void()> back = {});
    /// The pages left for the game they stand over, as Esc on the sections does; nothing where
    /// they stand over no game.
    void LeavePagesForGame() {
        if (shelf_pages && pages_back) {
            SetPages(false);
        }
    }
    /// The Dictionaries page and its work (dictionary_shelf.h); none, and there is no such page.
    void SetDictionaries(DictionaryShelf* shelf);
    /// The settings pages at Dictionaries, its rows in hand (the Quick menu's Dictionaries…).
    void ShowDictionaries();
    /// A console's system files (its BIOS, firmware or keys) asked for under `title`: files chosen
    /// and copied where its emulator looks, or its folder opened. The Consoles page's row, and
    /// what a game that cannot start without them brings up.
    void AskSystemFiles(const QString& console, const QString& title, const QString& note = {});
    /// The settings pages at a named section (e.g. "Popup"), its rows in hand.
    void ShowSettingsSection(const QString& section);
    /// The Consoles page at one console's layer and one of its games (the Game menu's Game settings).
    void ShowGameSettings(const QString& console, const QString& game);
    /// A loaded core's options (Settings › Cores › the core), by its console's key: false when no
    /// core of that console is loaded.
    bool ShowCoreOptions(const QString& console);
    /// The Game scripts page and its work (script_shelf.h); none, and there is no such page.
    void SetScripts(ScriptShelf* shelf);
    /// The Cores page and its work (core_shelf.h); none, and there is no such page.
    void SetCores(CoreShelf* shelf);
    // The engine can be recognised before its core can tell us the title or game ID.
    void SetCoreHints(const QSet<QString>& systems) {
        core_hints = systems;
        update();
    }
    [[nodiscard]] const QSet<QString>& CoreHints() const { return core_hints; }
    /// The name of the core that plays a game of the app `app` from `path`, as core.json names it,
    /// found without loading a core; empty where no core plays it.
    void SetCoreName(std::function<QString(const QString& app, const QString& path)> find) {
        core_name = std::move(find);
    }
    /// The settings at Cores: the list, or the page of the core `id`.
    void ShowCores(const QString& id = {});
    /// Whether Settings › Cores is currently open.
    [[nodiscard]] bool CoresActive() const { return CoresShown(); }
    /// Closes the settings pages and returns to the shelf.
    void ClosePages() { SetPages(false); }
    /// The settings pages at Game scripts, one console's games (its key) or every console's.
    void ShowScripts(const QString& console = {});
    /// Closes settings pages and focuses the Library shelf on the given console/system section.
    void ShowLibraryConsole(const QString& console, const QString& system);
    /// The Saves page (saves_panel.h), made at the first call with the page's own callbacks; the
    /// caller gives it the consoles and save sync. Without it there is no such page.
    SavesPanel* EnableSaves();
    /// The settings pages at Saves, at one of its tabs (SavesPanel::Tab).
    void ShowSaves(int tab = 0);
    /// The settings pages at OCR, at one of its tabs (OcrPanel::Tab).
    void ShowOcr(int tab = 0);
    /// Characters to read in a day (0: no goal), kept in QSettings (stats/goal).
    [[nodiscard]] int DailyGoal() const;
    void SetDailyGoal(int characters);
    /// Characters to read in a week (0: no goal), kept in QSettings (stats/weekly_goal).
    [[nodiscard]] int WeeklyGoal() const;
    void SetWeeklyGoal(int characters);
    /// Characters to read in a month (0: no goal), kept in QSettings (stats/monthly_goal).
    [[nodiscard]] int MonthlyGoal() const;
    void SetMonthlyGoal(int characters);
    /// Characters to read in a year (0: no goal), kept in QSettings (stats/yearly_goal).
    [[nodiscard]] int YearlyGoal() const;
    void SetYearlyGoal(int characters);
    /// Every goal written to the shared statistics folder (shared_stats.h).
    void ShareGoals() const;
    /// How many other devices' reading the Statistics page adds (the shared statistics folder).
    [[nodiscard]] int SharedDevices() const { return shared_devices; }
    [[nodiscard]] QString TrackerUrl() const;
    void SetTrackerUrl(const QString& url);
    /// The shelf's theme as the text strip over the desktop is drawn with it (text_strip.h).
    [[nodiscard]] StripTheme LookOfStrip();
    /// The shelf's colours and faces, for a screen over the window (controller_screen.h).
    [[nodiscard]] PageTheme LookOfScreen();
    /// Adds a title read from lines (line_titles.h; `by` "websocket" or "clipboard"), or changes
    /// how one is read; a name that is exactly a title record's is that title. Its game ID, or
    /// nothing with a word said on the page.
    QString AddLinesTitle(const QString& by, const QString& title);
    /// Adds a window of this computer read by OCR (ocr_source.h): its title, the window's own
    /// title, where the text is in its picture (0-1). Its game ID, or nothing with a word said.
    QString AddWindowTitle(const QString& title, const QString& window, const QRectF& area, const QImage& picture = QImage(),
                           const QList<Lines::Box>& more = {});
    /// Whether the wizard that adds a title is open (it may be running a hook of its own).
    [[nodiscard]] bool Adding() const {
        return wizard_on;
    }
    /// The OCR service's settings (Lines::OcrSettings's service_*), and OCR runs there from now on.
    void SetOcrService(const QString& address, const QString& source, const QString& token);
    /// Where OCR runs: the OCR service, or this computer.
    void SetOcrWhere(bool service);
    /// A game a core plays here that no script reads (found in the consoles' folders): what
    /// the wizard offers to read by OCR.
    struct UnreadGame {
        QString console; ///< The core's key
        QString console_name;
        QString id, title, path;
    };
    void SetUnreadGames(const QList<UnreadGame>& games) {
        unread_games = games;
        update();
    }
    /// The IDs of the core games read by OCR (line_titles.h, CoreGame): the shelf says so.
    void SetOcrGames(const QSet<QString>& ids) {
        ocr_games = ids;
        update();
    }
    /// The wizard's "one game, read by OCR": the program puts the game of that file (of
    /// `console`; empty: whichever core takes the file) on the shelf and plays it. False, with a
    /// word said, when it could not.
    void SetCoreOcrAdder(std::function<bool(const QString& console, const QString& path)> adder) {
        core_ocr_adder = std::move(adder);
    }
    /// The wizard's "one game file": the program plays it, which puts it on the shelf. False,
    /// with a word said, when it could not.
    void SetGamePlayer(std::function<bool(const QString& path)> player) {
        game_player = std::move(player);
    }
    /// Asks where a core game's text is: the wizard's area step over `picture` (the game's own,
    /// as it stands now), starting from `boxes` (none: the usual first box). `done` hears the
    /// boxes taken (the first the text's own), or `taken` false when it was left.
    /// `scripted`: a game script reads the game too, so any area may be read only on request, the
    /// first included, and a new first area is.
    /// The step that draws a text area is shown: the controller is all its own (AreaPad), by its
    /// buttons and sticks rather than as a keyboard's keys.
    [[nodiscard]] bool AreaPadOn() const;
    /// The controller as it is: the buttons down by SDL's numbers, the sticks -1 to 1.
    void AreaPad(uint32_t buttons, float left_x, float left_y, float right_x, float right_y);
    void AskCoreArea(const QString& title, const QImage& picture, const QList<Lines::Box>& boxes, bool scripted,
                     std::function<void(bool taken, const QList<Lines::Box>& boxes)> done);
    /// The same for a game read in a window of its own: the picture is the window's, as it goes on.
    void AskWindowArea(const Windows::Entry& window, const QImage& picture, const QList<Lines::Box>& boxes,
                       std::function<void(bool taken, const QList<Lines::Box>& boxes)> done);
    /// The step that chooses a text hook by hand, for a title of the library: its window, program
    /// and picture. `done` has the hook as a title's fields (engine, script, program, threads), or
    /// null when the step was left.
    void AskHook(const Lines::Title& title, const Windows::Entry& window, const Hooks::Program& program, const QImage& picture,
                 std::function<void(const Lines::Title* hook)> done);
    /// The OCR engine step for `engine` (an OcrEngines id), its download begun; `done` once the
    /// step is left, whether it can read by then or not.
    void AskEngine(const QString& engine, std::function<void()> done);
    /// What choosing an engine brings, where it is not ready: "Download · 59 MB"; empty where it is.
    [[nodiscard]] static QString EngineNeeds(const QString& engine);
    /// Leaves the step that is open, as Back does.
    void LeaveStep();
    /// Shows what is taken out of a title's hook lines, with a new replacement being written
    /// where it has none. `done` gets the choice, or null when it was left.
    void AskClean(const Lines::Title& title, const QStringList& raws, std::function<void(const Lines::Cleaning* clean)> done);
    /// Where a WebSocket's lines come from (ws://host:port); said on the page when it is no such address.
    void SetLinesAddress(const QString& address);
    /// Called when the titles read from lines changed: the program writes their file with what
    /// was read of them. Without it the page writes the file itself.
    /// A console's games found in its folders that no script reads, for reading one by hook
    /// (wizard_core_hooks.inc).
    struct UnscriptedGame {
        QString id, title, path;
    };
    void SetUnscriptedGames(std::function<QList<UnscriptedGame>(const QString& console)> games) {
        unscripted_games = std::move(games);
    }
    void SetReadingChanged(std::function<void()> changed) {
        reading_changed = std::move(changed);
    }
    /// Ends the program the library started (RunMusic), where one runs; false where none does.
    bool StopOther();
    /// Settings › Statistics › Manage statistics.
    void OpenHistoryPage();
    /// Everything deleted in the last thirty days put back, once that is confirmed.
    void RestoreDeletedReading();
    /// What to do once statistics were deleted or put back.
    void SetReadingDeleted(std::function<void()> deleted) {
        reading_deleted = std::move(deleted);
    }
    void SetLinesChanged(std::function<void()> changed) {
        lines_changed = std::move(changed);
    }
    /// Stops reading a title by a hook in `process`, before the wizard hooks that program itself.
    /// Two copies of a script in one game see each other's hooks and the second refuses to run.
    void SetHookStop(std::function<void(const QString& process)> stop) {
        hook_stop = std::move(stop);
    }
    /// A title of this computer was taken off the library: stops reading it, however it is read.
    void SetTitleRemoved(std::function<void(const QString& id)> removed) {
        title_removed = std::move(removed);
    }
    /// A script's words the page does not know go here (the program's: lines-say, strip-lookup).
    /// The first steps (welcome_page.inc): game folders, cores, dictionaries, Anki. Opened by itself
    /// on a first start with nothing set up (WelcomeIfFirst, once the program's parts are in place),
    /// and from Settings, About, Setup. Returns true when setup (or the unfinished prompt) opened.
    void OpenWelcome();
    bool WelcomeIfFirst();
    /// The first steps from `step` on.
    void OpenWelcomeAt(int step, bool add = false);
    /// No welcome by itself in this run (a test's, a picture's).
    void SetWelcomeOff(bool off) {
        dry_welcome_off = off;
    }
    /// A soft tick for something that happened in the popup over a game (a card landed, the
    /// d-pad went to another entry): the menu's own sounds, under its Menu sounds switch.
    void Tick(bool landed) {
        sounds.Play(landed ? Sound::Select : Sound::Move);
    }
    /// What reads the text areas that are read on request, as the area step says it.
    void SetReadKeys(std::function<QString()> said) {
        read_keys = std::move(said);
    }
    /// Which controller is the input, if one is (PadStyle), and what to do when the keyboard or
    /// the mouse is used on the page instead: the program's own knowledge (main_window.cpp).
    void SetPadInput(std::function<int()> style, std::function<void()> keyboard_used_) {
        pad_style = std::move(style);
        keyboard_used = std::move(keyboard_used_);
    }
    /// Reading with a controller over a game (main_window.cpp's PollPads): the state mark at the
    /// picture's top and the hints along its foot, in the feet's own caps. `picture` is where the
    /// game is drawn in the painter's window; a hint is its buttons, then what they do.
    /// What the controller is doing, for the input drawn under the mark: SDL's buttons as bits
    /// (1 << SDL_CONTROLLER_BUTTON_*), the sticks from -1 to 1 (down and right positive) and the
    /// triggers from 0 to 1.
    struct PadInput {
        uint32_t buttons{};
        float left_x{}, left_y{}, right_x{}, right_y{};
        float left_trigger{}, right_trigger{};
    };
    void PaintReadingHud(QPainter& p, const QRectF& picture, const QString& mark, const QList<QPair<QStringList, QString>>& hints,
                         const std::optional<PadInput>& input = std::nullopt);
    /// A page script's word run from elsewhere (the control channel's `page WORD ...`).
    bool ScriptCommand(const QString& word, const QString& rest) {
        return script_commands && script_commands(word, rest);
    }
    void SetScriptCommands(std::function<bool(const QString& word, const QString& rest)> commands) {
        script_commands = std::move(commands);
    }
    /// Says something at the foot of the page for a few seconds.
    void Notify(const QString& text) {
        Say(text);
    }
    /// A question on the page, in its own look: `take` hears the index of the choice taken.
    void Ask(const QString& title, const QStringList& choices, std::function<void(int)> take, const QString& note = {}) {
        OpenChoices(title, choices, 0, std::move(take), {}, {}, note);
    }

protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool focusNextPrevChild(bool next) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    /// A console that has games, or one of the settings pages.
    struct Item {
        enum Kind { System, Consoles, Settings, Dictionaries, Scripts, Cores, Saves, Ocr } kind;
        QString label;
        QString system;
    };
    /// A row of one: a game, or a setting.
    struct Row {
        QString title;
        QString meta;  ///< Subtitle shown beneath the title when this row is selected
        QString value; ///< Right-aligned value text (unused for console game rows)
        int setting;   ///< Index into SettingRows, or -1
        bool dim{};    ///< Value is inherited rather than set on this layer (CONSOLES: "same as all")
        bool yours{};  ///< Modified from default: highlighted and resettable with Backspace
        bool steps{};  ///< Left and right change it
        /// A group of settings and what is in it: 1 a group, closed; 2 a group, open; 3 a setting
        /// in the open group; 4 its last setting.
        int nest{};
        Sign sign{Sign::None};
        bool on{}; ///< A switch's state
    };
    struct Hit {
        QRectF area; ///< On the sheet
        int kind;    ///< What it is (ShelfClick)
        int index;
    };
    void Reload();
    /// Reads the apps' files again and keeps the choice on what it was on (the same console,
    /// page and game), wherever the new order has put them.
    void ReloadKeepingChoice();
    void Clamp();
    void Step();
    void Key(int key);
    void Accept();
    void Launch(const App& app, const QStringList& arguments, const QString& what);
    void Finished();
    /// The started app's window, once it is up, is given its place: most of the screen's
    /// height, a little wider than a television picture, in the middle (Windows).
    void PlaceChild();
    void NextScriptLine();
    [[nodiscard]] QList<Item> Items() const;
    [[nodiscard]] QList<Row> Rows(const Item& item);
    [[nodiscard]] int& RowChoice(const Item& item);
    [[nodiscard]] QList<Game> GamesOf(const QString& system) const;
    [[nodiscard]] QStringList Systems() const;
    [[nodiscard]] const App* AppOf(const QString& app) const;
    [[nodiscard]] QPixmap Cover(const QString& path);
    /// A slider of the settings moved by so many steps (0: only read), and its value.
    double Slide(int row, int steps);
    void SetSlide(int row, double value);
    [[nodiscard]] QPointF ToSheet(const QPointF& point) const;

    /// How large the menus' small text is (menu_text.h), and whether nothing glides or turns.
    void SetMenuText(int size, bool keep);
    [[nodiscard]] QFont FloorFont(const QString& file) const;
    void SetReducedMotion(bool on, bool keep);
    /// Something shown changed: the page is drawn again.
    void Changed();
    /// How often a frame is asked for: as often as the screen shows one, if a frame is drawn in time.
    void Pace(double frame_ms);

    // The library, the shelf (shelf_page.inc): every title a spine, the one in hand open.
    struct ShelfLook;
    struct ShelfTitle {
        Game game;
        QString system;
    };
    void ShelfLoad();
    void SetShelfTheme(const QString& key, bool keep);
    [[nodiscard]] const QList<ShelfTitle>& ShelfTitles();
    [[nodiscard]] QStringList ShelfSections() const;
    /// Whether the shelf shows a game: every game, or with Show games set to scripts only, one
    /// that something reads (HowRead).
    [[nodiscard]] bool ShelfShows(const Game& game) const;
    bool all_games{true}; ///< Settings › Library › Show games (`library/all_games`)
    /// The games with a published script that are not in the library (Library::MissingGames), for
    /// the consoles there is a core for; none while the setting is off. Each has a path of its own
    /// that is no file (IsMissing), so nothing can start it or keep a save for it.
    [[nodiscard]] const QList<Game>& MissingGames() const;
    [[nodiscard]] static bool IsMissing(const Game& game);
    /// How solid a game's box is drawn: a missing game's lets the page through, less of it the
    /// nearer it is to being in hand (`lift`, 0 to 1).
    [[nodiscard]] static double BoxAlpha(const Game& game, double lift);
    /// A console's games as the shelf shows them, the missing ones last.
    [[nodiscard]] QList<Game> ShelfGames(const QString& system) const;
    /// The games on the shelf that are in the library.
    [[nodiscard]] int ShelfOwned();
    /// What a game's main key says: PlayWord, or for a missing game where games are added.
    [[nodiscard]] static QString KeyWord(const Game& game, qint64 read);
    void ShowMissingGames(bool on);
    /// The lists or the library changed: the missing games are worked out again.
    void ForgetMissing();
    bool missing_on{}; ///< Settings › Library (`library/missing_games`)
    mutable std::optional<QList<Game>> missing_games;
    bool find_folders{true};  ///< Settings › Library › Find game folders (`library/find_folders`)
    QStringList found_folders; ///< The places for games found by themselves at the last search
    /// `part`: what of the window is drawn again.
    void PaintShelf(const QRect& part);
    void PaintShelfBody(QPainter& p);
    /// The stage: the title in hand as a page of its own (down from the shelf, up to go back).
    void PaintStage(QPainter& p);
    void SetStage(bool on);
    void ToggleNeoAbout(); ///< The Neo game page's summary whole, or as it fits
    /// How a game's text is read: a Furoshiki script, another program's text hook (or lines sent),
    /// OCR, or nothing.
    [[nodiscard]] ReadBy HowRead(const Game& game) const;
    /// What that mark says: "FUROSHIKI SCRIPT", the hook's name ("TEXT HOOK · AGENT"), "OCR" or
    /// "NO SCRIPT".
    [[nodiscard]] QString ReadSaid(const Game& game) const;
    /// The colour of that mark: the accent where nothing reads it, the ink for a Furoshiki script,
    /// else muted.
    [[nodiscard]] QColor ReadColour(ReadBy way) const;
    /// When the game was quit with its place kept to go on from (the program's resume state,
    /// `program/consoles/<key>/states/resume/<ID>.json`), in ms since 1970; 0 when there is none.
    [[nodiscard]] qint64 ResumeSaved(const Game& game) const;
    /// What plays a PC game, as its line and spine say it: its core ("XSYSTEM4",
    /// "XSYSTEM4 · RANCE X"), or "STANDALONE" for a standalone PC game read by a text hook or OCR.
    /// Empty for a console game.
    [[nodiscard]] QString CoreShown(const Game& game) const;
    /// A game's system as its page says it, with the core of a PC game ("PC · XSYSTEM4").
    [[nodiscard]] QString SystemShown(const Game& game, const QString& system) const;
    /// The settings pages: the program's, and the consoles' settings.
    void PaintPages(QPainter& p);
    void SetPages(bool on);
    /// The settings a search for `text` finds: rows of the table, by their names and pages.
    struct FoundSetting {
        int setting{-1};           ///< A row of the table,
        int page{-1};              ///< or a page,
        QString console, core_key; ///< or a core's option (no console: the default settings)
        QString name, place;
    };
    [[nodiscard]] QList<FoundSetting> FoundSettings(const QString& text);
    void GoToFound(const FoundSetting& found);
    void OpenSearch();
    /// Takes what is typed for the search, which it opens where its field is in hand; false for a key of the page's.
    bool SearchText(int key, const QString& text);
    void CloseSearch();
    void PaintSearchField(QPainter& p);
    void PaintFound(QPainter& p, double left, double right);
    /// The consoles whose save folder can be chosen: key, and name with the folder as a choice says it.
    [[nodiscard]] QList<QPair<QString, QString>> SaveFolderConsoles() const;
    /// The Saves page's Game saves with its choice of a console's save folder open.
    void ChooseSaveFolders();
    void GoToSetting(int index);
    /// The library's games by their names (F or / on the shelf): the one chosen is in hand on its shelf.
    void SearchGames(const QString& typed = {});
    void GoToGame(const QString& path);
    /// The backlog of the title in hand (open_backlog).
    void OpenBacklog();
    [[nodiscard]] const TitleReading& ReadingOf(const QString& game);
    /// What the study tracker says of a title (its GET /api/media): read and whole length in
    /// characters, Jiten's figures, time, pace. Asked when the shelf loads, on F5 and every five
    /// minutes while the shelf shows.
    struct TrackerTitle {
        qint64 read{}, total{};
        int words{}, unique{}, speed{}, sessions{}, rating{};
        double difficulty{}, coverage{}, hours{};
        QString last; ///< ISO date of last reading session ("YYYY-MM-DD"), or empty
    };
    void TrackerAsk();
    [[nodiscard]] const TrackerTitle* TrackerOf(const QString& game_id) const;
    /// True when the key was the shelf's.
    bool ShelfKey(int key);
    void ShelfMove(int by);
    void ShelfPlay();
    /// `held`: the mouse's button is still down, so that an arrow beside a number goes on.
    bool ShelfClick(const QPointF& at, bool held = false);
    /// The pointer over the shelf's pages: a hand over what a click takes, and that thing lit.
    void ShelfHover(const QPointF& at, bool lights);
    [[nodiscard]] bool ShelfHovered(int kind, int index) const { return shelf_hover_kind == kind && shelf_hover_index == index; }
    /// Keys along a page's foot, right-aligned at `right`: each a word the pointer can take
    /// (a key of -1 is only said). Returns where the first begins.
    /// With a keyboard nothing is drawn (no line of keys at the foot) unless `button`: a way out
    /// the mouse needs, said without its key.
    double PutKeys(QPainter& p, const QFont& font, double right, double baseline, const QList<QPair<QString, int>>& keys, bool button = false);
    /// The work on the scripts of games just found (their lists, then the scripts), for the bars at
    /// the shelf's foot and in setup; none while every game has its script.
    [[nodiscard]] ScriptWork FoundScriptWork() const;
    /// A wizard step's foot: its keys as one line ("↑ ↓ CHOOSE   ENTER NEXT   ESC BACK"), or, while
    /// a controller is the input, the same with the controller's buttons.
    void PutFoot(QPainter& p, const QFont& font, const QString& keys);
    /// The controller whose buttons the feet show: -1 none (the keyboard and mouse are the
    /// input), 0 one lettered A B X Y, 1 a PlayStation's, 2 a Nintendo's.
    [[nodiscard]] int PadStyle() const {
        return pad_forced >= -1 ? pad_forced : pad_style ? pad_style() : -1;
    }
    /// A title's front cover: its app's picture, else the one built in for its title record.
    QPixmap TitleCover(const Game& game);
    /// The spine a game stands with: its box's own (built in, or found here), else one made in its
    /// console's look; none for a game of a console with no look here.
    QPixmap ShelfSpine(const Game& game);
    /// Returns whether the selected title has no front cover (spines excluded), cached by game ID
    /// until art is fetched or the library is reloaded.
    [[nodiscard]] bool ArtMissing(const Game& game);
    QHash<QString, bool> art_missing;
    QSet<QString> missing_files; ///< SetMissingFiles
    /// How wide a game's spine and cover are to their height, read from the pictures' heads: the
    /// shelf needs every game's, and loads only the pictures it shows.
    struct CaseShape {
        double spine{0}, cover{0}; ///< 0: there is no picture
    };
    QHash<QString, CaseShape> case_shapes;
    mutable PictureFolders picture_folders; ///< Which pictures are there, as long as case_shapes
    void ForgetShapes() {
        case_shapes.clear();
        picture_folders = {};
    }
    const CaseShape& CaseShapeOf(const Game& game);
    [[nodiscard]] QSize PictureSize(const QString& path) const;
    /// A spine as it stands on the Neo shelf, with its light, round corners and reflection, at the
    /// screen's pixels: made once, so a frame only copies it.
    QHash<QString, QPixmap> neo_resting;
    QPixmap NeoResting(const Game& game, const QSizeF& size, const QColor& plastic, bool light_ground, double device);
    /// Fetches box art for the selected title (art_fetch.h) and displays it once found.
    void FindArt();
    /// Fetches box art for the given title ID, name, console, and file path.
    void FindArtOf(const QString& id, const QString& title, const QString& system, const QString& path);
    /// The box art window over the window, for one game (box_art_box.h).
    /// `shelved`: the game as the library has it, for the cover shown now.
    void OpenBoxArt(const QString& id, const QString& title, const QString& system, const QString& path, const Game& shelved);
    /// The button on the game page's box that opens its box art window.
    void PaintBoxArtKey(QPainter& p, const QRectF& box, const Game& game);
    /// The keys under a game's play key, each with its place from the first one's corner, in rows
    /// at most `width` wide.
    struct GameKey {
        QString said;
        int kind;
        QRectF box{};
    };
    [[nodiscard]] QList<GameKey> GameKeys(double width, const Game& game, bool opened);
    /// BACKLOG, GAME SETTINGS and REMOVE FROM LIBRARY under a game page's play key, from (x, y),
    /// in the rows of GameKeys; hits only when `live`. Returns the bottom.
    /// `opened`: on a game's own page, which also has RESUME FROM LAST STATE; false on the panel
    /// beside a shelf, where the game is only in hand.
    double PaintGameKeys(QPainter& p, double x, double y, double right, int index, const Game& game, bool live, bool opened = true);
    /// The box art window over the library, for one game or a run through several.
    void ShowBoxArt(const BoxArtBox::Game& game);
    [[nodiscard]] BoxArtBox::Game BoxArtGameOf(const QString& id, const QString& title, const QString& system, const QString& path, const Game& shelved);
    [[nodiscard]] BoxArtBox::Game BoxArtGameOf(const ShelfTitle& title);
    /// Which games a run of the box art window goes through: the library's, or the supported games
    /// shown beside them (MissingGames).
    enum class ArtGames { Library, NotInLibrary };
    /// Those games, console by console.
    [[nodiscard]] QList<ShelfTitle> GamesForArt(ArtGames which) const;
    /// Those of them that show no cover.
    [[nodiscard]] QList<ShelfTitle> GamesWithoutArt(ArtGames which);
    /// The box art window for each game without a cover in turn (`every`: then every other
    /// game too): kept or skipped, the next comes.
    void BoxArtRun(ArtGames which, bool every);
    /// The Library page's "Set box art" and "Set box art for supported games not in library": the
    /// games without a cover, or every game. For games not in the library, first the choice to have
    /// their box art found without choosing it.
    void SetBoxArt(ArtGames which);
    /// What the box art sources are told of a game.
    [[nodiscard]] Art::Want WantOf(const QString& id, const QString& title, const QString& system, const QString& path) const;
    /// The settings pages' look, for the lists and boxes drawn over them.
    [[nodiscard]] DictionaryPanel::Style PageStyle() const;
    /// Prompts to confirm removing the selected hook, OCR, or line-source title from the library.
    void AskRemoveTitle();
    [[nodiscard]] QString ConsoleOfGame(const Game& game) const;
    void SetShelfSection(int section);
    /// A shelf's games as they are listed (0: every console's), unsorted; none past the last.
    [[nodiscard]] QList<Game> SectionGames(int section) const;
    /// The sections and their games while one frame is painted (PaintShelf): a page asks for each
    /// console's count several times, and each answer goes through the whole library.
    struct FrameLists {
        bool on{false};
        std::optional<QStringList> sections;
        QHash<int, QList<Game>> games;
    };
    mutable FrameLists frame_lists;
    /// The shelf as it stands, drawn into a picture: what leaves as the lift goes to another.
    QImage ShelfSnapshot();
    // The shelf's order (S): keys in priority, each up or down; kept as shelf/sort.
    struct ShelfSortKey {
        int key;
        bool down;
    };
    void SortLoad();
    void SortSave() const;
    void SortPress(int key, bool remove);
    /// The Library page's Sort by row: the first key of the shelf's order, its name, and the
    /// first key moved on by `steps` (the other keys kept after it).
    [[nodiscard]] QStringList SortNames() const;
    /// The licences of what the program is made of: NOTICES.txt beside it (a published build),
    /// else its licenses folder, opened by the system.
    void OpenLicences();
    /// Share log (Settings › Sync & About): the report written (log_report.h), copied and shown.
    void ShareLog();
    [[nodiscard]] int SortFirst() const;
    void SortFirstStep(int steps);
    void PaintSortLine(QPainter& p, double baseline);
    // Adding a title (wizard_page.inc): the wall of windows, and the steps opened from it.
    struct Wizard;
    /// `only` 1: the step that chooses the OCR engine alone; 2: the OCR service's; 3: a texthooker
    /// or the clipboard; 4: a console game's text hook.
    void OpenWizard(int only = 0);
    void CloseWizard();
    void WizardGo(int step);
    void WizardStep();
    void WizardAccept();
    void WizardBack();
    void WizardArea(const QRectF& area);
    /// The chosen window is read by OCR: the engine is chosen first where none can read.
    void WizardOcr();
    void WizardOcrReady();
    // The wall, the automatic check and its answer (wizard_wall.inc).
    struct WallSteps;
    [[nodiscard]] bool WallOn() const;
    void WallOpen();
    void WallClose();
    void WallGrow(const QRectF& from);
    [[nodiscard]] bool WallHas(const Windows::Entry& window, const Hooks::Program& program) const;
    /// The ID of the game with a Furoshiki script that the program is or plays; empty for none.
    [[nodiscard]] QString WallScript(const Hooks::Program& program) const;
    void WallList();
    void WallChoose(int row);
    /// Looks for a hook script made for the game: found, it is the answer; else the choice.
    void WallLook();
    void WallKnown();
    /// Loads the script in the game and takes it if it finds its text there; else the choice.
    void WallProve(const Hooks::Agent::Script& script);
    void WallChoice();
    /// Downloads what is missing of `keys` (hook kits, "ocr"), then goes on with `then`.
    void WallGet(const QStringList& keys, std::function<void()> then, bool testing = false);
    void WallFetch();
    void WallTest();
    void WallCheck();
    void WallStartOcr();
    [[nodiscard]] bool WallHooking() const;
    void WallRead(bool ok, const QString& text, const QList<QRectF>& boxes);
    void WallHooked(const QString& thread);
    void WallAnswer(int kind);
    void WallFront();
    void WallAdd();
    void WallByHand();
    void WallDo(int what);
    void WallAccept();
    void WallBack();
    void WallKey(int key);
    /// A row of the clean-up list, or a field of the replacement being written, is pressed.
    void WallRow(int row);
    /// Writes the replacement at `at` of the title's own; -1: a new one.
    void WallEdit(int at);
    void WallStep();
    /// The pointer over a window chooses it; true when it was over one.
    bool WallHover(int kind, int index);
    [[nodiscard]] QString WallHeading() const;
    void PaintWall(QPainter& p);
    void PaintChoice(QPainter& p, double y);
    void PaintClean(QPainter& p, double y, double low);
    /// The OCR engines the wizard's engine step offers on this computer (OcrEngines ids).
    [[nodiscard]] QStringList WizardEngines() const;
    /// What an engine needs, as the engine step says it: "DOWNLOADED", "DOWNLOAD · 59 MB"...
    [[nodiscard]] QString WizardEngineState(const QString& id) const;
    /// The engine in hand chosen, downloaded or copied where it must be, then the wizard goes on.
    void WizardUseEngine();
    void WizardNextDownload(std::function<void()> then);
    /// The PC games a Furoshiki script reads: a PC core's games.
    struct PcGame {
        QString name;
        QString side; ///< Its core ("XSYSTEM4 · RANCE X"), else "PC"
        QString console;
        bool in_library{};
    };
    [[nodiscard]] QList<PcGame> PcGames();
    /// A folder of `console`'s games ("all": every console's) chosen and added, then
    /// what it holds shown (Found) before it is kept.
    void WizardFolder(const QString& console, const QString& title);
    /// Leaves the Found step: the folder kept, or taken back out of the console's folders.
    void WizardFoundDone(bool keep);
    /// A script's: the game window whose title has `words` is the one in hand.
    void WizardChooseWindow(const QString& words);
    /// The chosen window's program: how it is read, an Agent script for it first (wizard_hooks.inc).
    void HookMatch();
    void HookStart();
    bool WizardKey(int key);
    /// A key that types (or Backspace) while a line of the wizard is typed on; true when taken.
    bool WizardText(int key, const QString& text);
    bool WizardPress(const QPointF& at);
    void WizardDrag(const QPointF& at, bool done);
    void PaintWizard(QPainter& p);
    // A text hook (wizard_hooks.inc): how it is hooked, an Agent script,
    // the program, its threads.
public:
    struct HookSteps;
    struct CoreHookSteps;
    [[nodiscard]] bool CoreHookStepOn() const;
    void CoreHookOpen();
    void CoreHookAccept();
    bool CoreHookKey(int key);
    [[nodiscard]] int WelcomeRows() const;
    void WelcomeNext();
    void WelcomeAccept();
    bool WelcomeKey(int key);
    void WelcomeGoTo(int step);
    void PaintWelcome(QPainter& p);
    void PaintCoreHook(QPainter& p);
    std::function<QList<UnscriptedGame>(const QString&)> unscripted_games;
    /// Adds a title read by a hook Furoshiki starts (line_titles.h; `hook` has its engine,
    /// script, program and threads). Its ID, or nothing when it could not be added.
    /// `record`: its title record's key, where it is known (else the record named `title`, if one is).
    QString AddHookTitle(const QString& title, const Lines::Title& hook, const QString& record = {});
private:
    [[nodiscard]] bool HookStepOn() const;
    /// The hook in hand as a title's fields.
    [[nodiscard]] Lines::Title HookFields() const;
    void HookOpen();
    void HookClose();
    void HookGo(int step);
    void HookStep();
    void HookAccept();
    void HookBack();
    bool HookKey(int key);
    bool HookText(int key, const QString& text);
    void HookFetch(const QString& kit);
    QString HookTitle(const QString& name);
    [[nodiscard]] QString HookReadBy() const;
    /// Target executable name for a Furoshiki-managed hook, or empty for an external texthooker.
    [[nodiscard]] QString HookProgram() const;
    void PaintHook(QPainter& p);
    void ShelfStep();

    std::shared_ptr<ShelfLook> shelf_look;
    QStringList shelf_themes; ///< Their keys, in order
    QList<ShelfTitle> shelf_titles;
    bool shelf_stale{true};
    int shelf_section{};   ///< 0: every title; then a console each
    int shelf_choice{};
    double shelf_at{};     ///< Where the open spine is on its way to the chosen one
    bool shelf_stage{};    ///< The stage is shown, not the shelf
    bool shelf_pages{};    ///< The pages are shown
    bool shelf_stats{};    ///< The top-level Statistics dashboard is shown
    double stats_at{};     ///< 0 hidden, 1 shown
    int shelf_ext_tab{-1};   ///< Edition launcher tab currently open (-1 when none)
    int shelf_ext_shown{-1}; ///< Last edition launcher tab shown (for slide-out animation)
    double ext_at{};         ///< 0 hidden, 1 shown
    int tab_dir{1};        ///< Horizontal tab slide direction: +1 right, -1 left
    double tab_body_dx{};  ///< Current horizontal slide offset for tab content body (header/footer stay pinned)
    /// A page drawn once when a change of tab starts, then faded and slid as a picture until the
    /// change ends (`PaintShelf`): 0 the library, 1 the settings pages, 2 Statistics, 3 edition tab.
    struct TabPicture {
        QImage image;
        QList<Hit> hits; ///< Its hits as drawn, before the slide
    };
    TabPicture tab_pictures[4];
    int stats_range{2};    ///< Period selector: 0 week, 1 month, 2 year, 3 all time (drives Characters + Arc graph)
    double stats_range_at{2.0}; ///< Smooth vertical slide position for the period word drum
    bool stats_period_open{false}; ///< True when the period word is selected for vertical sliding
    int stats_focus{0};    ///< Controller focus on Statistics: 0 period word, 1 chars figure, 2 period goal, 3 daily goal, 4 daily dots
    /// Recorded reading, listed to be deleted (history_page.inc): a sheet over Statistics, or with
    /// `wide` Settings › Statistics › Manage statistics.
    struct History {
        enum View { Games, Game, Day };
        /// What one session read on one day, or what other devices read of a game that day.
        struct Record {
            QString day, game;
            qint64 session{}, started{}, last{}, chars{}, ms{};
            bool other{};
        };
        struct Row {
            int kind{}; ///< ReadingHistory::Row's, or a game or a day of the list
            QString key;
            bool under{};
            QList<int> records;
            qint64 chars{}, ms{};
        };
        bool open{}, wide{}, loading{}, busy{};
        bool from_list{}; ///< The sheet's game or day was opened from its list, and goes back to it
        bool first_load{true};
        View view{Games};
        int range{3};
        QString from;           ///< The period's first day; empty for all time
        QString game, day;      ///< The one listed
        int at{}, first{}, rows_shown{};                 ///< The row in hand (-1 the heading's button), and the first drawn
        int game_at{}, games_first{}, games_shown{};     ///< The same of the wide page's list
        bool in_games{};        ///< The wide page's list has the keys, not the rows beside it
        /// A month of the wide page's graph, or with `month` one of its days.
        struct Column {
            QString key;
            qint64 chars{}, ms{};
            int days{};
            QList<std::pair<QString, qint64>> games; ///< Read in it, the most read first
        };
        bool graph{};           ///< The wide page shows its graph, not a list
        bool from_graph{};      ///< The day listed was opened from the graph, and goes back to it
        QString month;          ///< The month whose days the graph shows; empty for the months
        QList<Column> columns;
        int column{-1}, columns_first{}; ///< The column in hand, and the first drawn
        qint64 grown_ms{};      ///< When the columns began to rise
        QList<Record> records, others;
        QSet<QString> counted;  ///< The days and games the page's figures have
        QList<Row> games, rows; ///< The list, of games or of days, and what is shown of the one chosen
        QHash<QString, std::pair<QString, QString>> names; ///< By game: its title and its console
        std::optional<Row> ask; ///< What is about to be deleted
        bool ask_others{}, yes{};
        bool said{};            ///< The last deletion is said at the foot
        QList<std::pair<qint64, qint64>> undo; ///< Deletions made here, with their characters
    };
    History history;
    bool history_by_day{};  ///< The list is of days, the last one first, not of games
    qint64 deleted_chars{}; ///< Deleted reading that can still be put back
    std::function<void()> reading_deleted;
    int stats_dot_week{51};
    int stats_dot_day{0};
    /// The goal soroban (goal_abacus.h): the goal it is open on, what its beads say so far (kept
    /// only on confirm), the rod in hand, and where each bead is drawn on its way.
    int goal_open{0};      ///< 0 closed, 1 the daily goal, 2 the yearly goal
    int goal_draft{0};
    int goal_rod{1};
    qint64 goal_opened_ms{0};
    qint64 goal_kept_ms{-10000};
    int goal_kept{0};      ///< The goal last confirmed, for its mark
    qint64 goal_painted_ms{0};
    QHash<int, double> goal_beads;
    /// What moves behind the pages (Display › Background): "off", "dots", "tea" (cycle through all
    /// six colours) or one flavour key from tea_check.h. `dots_on` is whether it is anything but off.
    QString background{QStringLiteral("dots")};
    bool dots_on{true};
    double tea_time{0};    ///< Seconds the tea check has run, by the clock
    /// The choices of Display › Background, as {kept, shown}.
    [[nodiscard]] QList<QPair<QString, QString>> Backgrounds() const;
    /// The background drawn with the theme in use: the tea check is Paper's, off on any other.
    [[nodiscard]] QString BackgroundShown() const;
    void SetBackground(const QString& key, bool keep);
    void PaintTeaCheck(QPainter& p);
    bool show_stats_tab{true}; ///< Statistics tab in top bar (Display › Show statistics tab)
    bool overlay_blur{true};   ///< Translucent 80% + blurred in-game overlays (Display › Translucent overlays)
    int shelf_layout{0};   ///< Library layout: 0 Spine shelf, 1 Case stage, 2 Cover flow
    int dots_mode{0};      ///< Randomly chosen on startup: 0 drift, 1 vortex, 2 pulse
    double dots_time{0};   ///< Elapsed animation phase in seconds
    /// The dot matrix as last drawn, at the screen's pixels, and what it was drawn for: it is
    /// drawn again at most thirty times a second, from a dot of each size drawn once (dot_sprites).
    struct Dot {
        float x, y, alpha; // the sheet's units
        int size;          // of dot_sprites
    };
    QList<Dot> dots;
    double dots_layer_time{-1};
    QString dots_layer_key;
    QList<QImage> dot_sprites;
    QString dot_sprites_key;
    qint64 dots_last_ms{0};
    qint64 tracker_looked{-1000}; ///< When ShelfStep last looked whether to ask the tracker
    void SetStats(bool on);
    void PaintStats(QPainter& p);
    void SetExtTab(int index);
    void PaintExtTab(QPainter& p);
    [[nodiscard]] int ActiveTopTab() const;
    [[nodiscard]] QList<int> TopTabOrder() const;
    void SetTopTab(int id);
    void StepTopTab(int by);
    void OpenHistory(History::View view, const QString& day = {});
    void OpenHistoryDot();
    void OpenHistoryRow(int at);     ///< A game's or a day's own rows, from the list
    void ListHistoryBy(bool by_day);
    void PaintHistoryBy(QPainter& p, double left, double base);
    void LoadHistory();     ///< The records read again, on the reader's worker
    void HistoryLoaded(QList<History::Record> records, const QHash<QString, QString>& titles); ///< What it read, by game the title
    void HistoryChanged();  ///< The games and rows made again from the records
    void HistoryRows();
    [[nodiscard]] History::Row HistoryWhole() const; ///< Everything of this device that is listed
    void AskHistory(const History::Row& row);
    void DeleteHistory();
    void UndoHistory();
    void HistoryBack();
    bool HistoryKey(int key);
    bool HistoryClick(const QPointF& at);
    void HistoryWheel(int notches);
    void HistoryHover(int kind, int index);
    void HistoryColumns(const QString& in_hand);
    void ShowHistoryGraph(QString month, QString in_hand); // copies: a caller may give history.month
    void OpenHistoryColumn(int at);
    void PaintHistoryGraph(QPainter& p);
    void ReadingDeleted();
    void CountDeletedReading();
    void PaintHistory(QPainter& p);
    void PaintHistoryRows(QPainter& p, const QRectF& area, const QList<History::Row>& rows, bool games, bool in_hand);
    void PaintHistoryFoot(QPainter& p, double left, double right, double base);
    /// A goal's row on the Statistics page: its words, or its soroban while it is open.
    void PaintGoal(QPainter& p, int which, double x, double baseline);
    void OpenGoal(int which);
    void CloseGoal(bool keep);
    /// A key for the open soroban; false when it is closed.
    bool GoalKey(int key);
    void PaintLibraryCaseStage(QPainter& p);
    void PaintLibraryCoverFlow(QPainter& p);
    // Neo library layouts (3 Shelf Neo, 4 Stage Neo, 5 Flow Neo) in neo_shelf.inc.
    bool IsNeoLayout() const { return shelf_layout >= 3 && shelf_layout <= 5; }
    void PaintLibraryShelfNeo(QPainter& p);
    void PaintShelfNeoPanel(QPainter& p, const QRectF& area);
    [[nodiscard]] QString ConsoleKeyOfGame(const QString& id) const;
    void PaintLibraryStageNeo(QPainter& p);
    /// What the page has to say (Say), in the place of the keys at the foot; false with nothing.
    bool PaintNotice(QPainter& p) const;
    void PaintLibraryFlowNeo(QPainter& p);
    void PaintNeoStage(QPainter& p);
    void NeoResetShelf();
    void NeoSelectShelf(int idx, bool play_sound);
    void NeoPrepareStageBlur();
    bool NeoStep(double dt);
    /// Something travels: the whole page is drawn again on every frame.
    bool NeoMoving();
    /// The page rests and only the case in front (or the info card) sways, in neo_sway_area.
    bool NeoSwaying();
    QPixmap NeoSpineRefl(const Game& game, QSizeF device_size);
    struct NeoPullState {
        double pull{};
        double from{};
        double to{};
        double elapsed{1.0};
        double duration{0.50};
    };
    int neo_layout_seen{-1};
    int neo_section_seen{-1};
    int neo_active{-1}; ///< Shelf Neo: currently peeked spine (-1 when none peeked)
    QHash<int, NeoPullState> neo_spines;
    QHash<int, NeoPullState> neo_stage_rows;
    double neo_cam_x{};
    double neo_cam_to{};
    int neo_dwell_idx{-1};
    double neo_dwell_s{};
    double neo_pop_alpha{};
    bool neo_side{false};  // Shelf Neo with few games: the shelf in the left half, the game beside it
    double neo_breathe{};
    QRectF neo_sway_area;       ///< On the sheet; set as the page is drawn
    qint64 neo_sway_last_ms{};
    double neo_list_pos{};
    double neo_list_from{};
    double neo_list_to{};
    double neo_list_elapsed{1.0};
    double neo_flow_step{};
    double neo_flow_pos{};
    double neo_flow_from{};
    double neo_flow_elapsed{1.0};
    QImage neo_flow_bg;
    QString neo_flow_bg_key;
    QList<Hit> neo_flow_bg_hits;
    double neo_stage_p{};
    double neo_stage_from{};
    double neo_stage_to{};
    double neo_stage_elapsed{1.0};
    bool neo_stage_opening{true};
    QImage neo_stage_bg;
    QPixmap neo_stage_back; ///< The same at the screen's pixels, with the wash over it
    QString neo_stage_back_key;
    // The Neo game page's summary shown whole (MORE): the game it is for, its first line in sight,
    // and the last first line that still fills the column (set as it is drawn).
    bool neo_about_full{};
    QString neo_about_for;
    int neo_about_first{};
    int neo_about_most{};
    bool neo_about_more{}; ///< the summary drawn did not fit: MORE was offered
    QPointF neo_mouse_sheet{-1000.0, -1000.0};
    double neo_tilt_x{}, neo_tilt_y{}, neo_tilt_tx{}, neo_tilt_ty{};
    QPointF neo_origin_center{960.0, 320.0};
    double neo_origin_h{360.0};
    double neo_origin_yaw{-20.0};
    QPointF neo_fly_center{960.0, 320.0};
    double neo_fly_scale{0.78};
    double neo_fly_yaw{-20.0};
    bool neo_hide_flying{false};
    /// One number on a spring (a mass of 1, the popup's and the rail's springs): the case stage's
    /// and the cover flow's motion.
    struct Spring {
        double at{}, speed{}, to{};
        /// A step of dt seconds on spring {damping, stiffness}; false once it is at rest.
        bool Step(double dt, const double (&spring)[2]);
        void Snap(double value) { at = to = value, speed = 0; }
        bool Moving() const { return at != to || speed != 0; }
    };
    Spring flow_pos;   ///< The title in hand as a place along the stack or the flow
    Spring flow_list;  ///< The case stage's first row shown
    Spring flow_open;  ///< The stage opening over either (0 to 1)
    Spring flow_enter; ///< A console's games coming in after a change of console (0 to 1)
    Spring flow_floor; ///< The cover flow's mark beside the console in hand
    int flow_layout{-1}, flow_section{-1}, flow_dir{1};
    /// The springs above to the shelf as it stands; true while one moves.
    bool StepFlow(double dt);
    bool FlowMoving() const;
    /// A game's spine laid on its side for the case stage, at the screen's pixels, and its colour.
    QPixmap CaseSpine(const Game& game, double device_height, QColor* tint);
    QHash<QString, QPair<QPixmap, QColor>> case_spines;
    /// A game's cover at the flow's size on the screen, and its reflection.
    QPair<QPixmap, QPixmap> FlowCover(const Game& game, QSizeF device_size);
    QPixmap FlowSpine(const Game& game, QSizeF device_size);
    QHash<QString, QPair<QPixmap, QPixmap>> flow_covers;
    /// The cover flow's covers at rest, as one picture at the screen's pixels, what it was made
    /// for and where its covers are for the pointer.
    QImage flow_layer;
    QString flow_layer_key;
    QList<Hit> flow_layer_hits;
    void PaintDotMatrix(QPainter& p, bool clear_stats_band);
    void PaintTopTabs(QPainter& p, int active_tab, const QString& right_note);
    /// The ink under the place shown along the top (Library, Statistics, Settings) to [left, right]
    /// on the sheet; it slides and stretches there as Furochibi's rail does.
    void AimRail(double left, double right);
    /// One step of the rail mark's springs; true while it still moves.
    bool StepRail();
    struct RailMark {
        double lead{-1}, tail{-1}, lead_speed{}, tail_speed{}, to_lead{}, to_tail{};
        double lead_k{}, tail_k{}, lead_z{}, tail_z{};
        qint64 last_ms{};
    } rail;
    bool pages_rows{};     ///< On the pages, the rows have the keys (else the sections at the left)
    bool pages_visited{};  ///< They were shown before in this run: they open where they were left
    QHash<QString, QPair<QString, QString>> elsewhere; ///< A game's ID: the device, the day
    QSet<QString> more_open; ///< The settings pages whose More is opened
    QHash<QString, SubRows> sub_rows;
    /// A line of a settings page: a row of the table, or with `sub` one of the program's rows
    /// under that group.
    struct SettingLine {
        int setting{-1};
        int sub{-1};
    };
    [[nodiscard]] QList<SettingLine> SettingLines(const Item& item) const;
    /// A row that has nothing to act on now, so neither its page nor the search has it.
    [[nodiscard]] bool RowAbsent(int index) const;
    [[nodiscard]] QString SettingSaid(int index);  ///< A row's value
    [[nodiscard]] QString GroupSaid(int index);    ///< What a group's row says, open or closed
    void OpenGroup(const Item& item, int group, bool open);
    /// Which row of the settings' table a page's `row` is, or -1 (also for a row under another).
    [[nodiscard]] int SettingOf(const Item& item, int row) const;
    /// The program's row a page's `row` is, or one with no setting.
    [[nodiscard]] SettingLine SubOf(const Item& item, int row) const;
    QString find_text;       ///< What is typed to find a setting; null while nothing is looked for
    int pages_room{12};      ///< How many whole rows the page's list had room for
    int find_choice{};       ///< Which of the found is in hand
    int find_first{};        ///< The first of them shown
    int find_seen{-1};       ///< Which was in hand when they were drawn last
    bool find_in_hand{};     ///< The search field over the sections is where the keys are
    // A settings row by what it is (setting_rows.inc).
    [[nodiscard]] Sign SignOf(int index) const;
    [[nodiscard]] std::optional<NumberRow> NumberOf(int index) const;
    /// Asks for a number row's value; false for a row that is none.
    bool OpenNumber(int index);
    /// Whether a row has another value than it starts with, and putting that back.
    [[nodiscard]] bool RowChanged(int index) const;
    bool ResetRow(int index);
    [[nodiscard]] QString ShelfThemeKey() const;
    [[nodiscard]] QString ShelfThemeName() const; ///< As the theme calls itself
    void SetLayout(int layout);
    void ShowJapaneseTitles(bool japanese);
    void ShowAllGames(bool all);
    /// An arrow beside a number held down: it goes on by itself, faster after a moment.
    void HoldArrow(int key);
    void LetArrowGo();
    std::unique_ptr<QTimer> hold_timer;
    int hold_key{}, hold_times{};
    /// How many whole rows a list has room for, and how tall it stands.
    struct RowsRoom {
        int whole{};
        double tall{};
    };
    [[nodiscard]] static RowsRoom RoomFor(int count, double top, double row_height);
    /// How strongly a row starting at `top` is drawn in a list that ends at `end`: faint where the
    /// end cuts it.
    [[nodiscard]] static double RowShare(double top, double row_height, double end);
    void PaintSign(QPainter& p, const Row& row, int index, double middle, double right, const QColor& ink, bool in_hand);
    // The pages under the mouse (shelf_page.inc): the list scrolls by the wheel apart from the
    // row in hand, what the pointer is over comes up and goes softly, the mark glides.
    struct Eased {
        double at{};
        bool to{};
        int seen{};
    };
    QHash<quint32, Eased> eased; ///< What comes and goes softly, by what it is (EaseKey)
    int ease_frame{};
    bool shelf_busy{};           ///< Something of the pages or the wizard is still moving
    bool shelf_gliding{};        ///< A glide of PaintShelf's own was not at its end after the last frame
    int pages_first{};           ///< The first row shown
    int pages_show_to{-1};   ///< The last row of a group just opened, to be seen
    double pages_first_at{};     ///< Where the list stands on its way there
    double pages_bar_at{};       ///< Animated highlight position of the selected row, in rows
    double page_t{1};            ///< Page transition progress: 0 to 1
    QString pages_seen;          ///< Last painted page name
    int pages_seen_row{-1};      ///< Selected row index during the last paint
    int pages_drag{};            ///< Active mouse drag target: 1 slider, 2 list scrollbar
    QRectF pages_drag_area;
    int wizard_seen_step{-1};
    double wizard_t{1};          ///< Wizard step transition progress: 0 to 1
    double wizard_mark_at{};     ///< Animated highlight position in the wizard, in rows
    /// Custom row label overrides loaded from program/labels.json ("Page/Name" -> display label).
    QHash<QString, QString> labels;
    bool labels_read{};
    bool renaming{};             ///< Enter or a click on a row gives it another label
    /// 0 to 1: `on` come to softly. `kind` and `index` say what it is.
    double Ease(int kind, int index, bool on);
    /// `at` a frame nearer `to` (most of the way in `time` seconds); the page is drawn again while it moves.
    void GlideTo(double& at, double to, double time);
    double shelf_dt{};
    bool shelf_still{};
    [[nodiscard]] QString LabelsFile() const;
    void LabelsLoad();
    void LabelsSave() const;
    /// Returns the display label for a page row (or a page title when `page` is "Page"),
    /// preferring any override from program/labels.json over the built-in default.
    [[nodiscard]] QString Labelled(const QString& page, const QString& name);
    /// Asks for another label for it.
    void Rename(const QString& page, const QString& name);
    /// The wide picture of the consoles that have one (ps2.wide, switch.wide), as one row.
    void PagesDrag(const QPointF& at);
    std::function<void()> pages_back; ///< Where leaving the pages goes, when they stand over a game
    std::function<TitleReading(const QString& game)> title_reading;
    QHash<QString, TitleReading> title_readings;
    bool shelf_passing{};  ///< A key of the pages is being handed to the rows' own handling
    double pages_at{};     ///< 0 the shelf, 1 the pages
    std::shared_ptr<Wizard> wizard; ///< Adding a title: what was chosen so far
    bool wizard_on{};
    bool dry_welcome_off{};
    QSet<QString> core_hints;
    QImage own_picture;    ///< This window as it was when the wizard opened (the stand-in window list)
    double wizard_at{};    ///< 0 what is under it, 1 the wizard
    QString shelf_want;    ///< A title just added: chosen on the shelf once it is listed
    QObject* tracker_net{}; ///< The network's way out (a QNetworkAccessManager), made when first asked
    QHash<qint64, TrackerTitle> tracker_by_jiten;
    QHash<QString, TrackerTitle> tracker_by_title;
    qint64 tracker_asked{}; ///< When (the page's clock, ms); 0: never
    int shared_devices{}; ///< Other devices found in the shared statistics folder at the last reload
    /// The daily, weekly, monthly and yearly goals as QSettings has them, read once and again only
    /// after one is set (the Statistics page asks for them several times a frame).
    [[nodiscard]] const std::array<int, 4>& Goals() const;
    mutable std::optional<std::array<int, 4>> goal_cache;
    bool tracker_waiting{};
    double stage_at{};     ///< 0 the shelf, 1 the stage, between them on the way
    QElapsedTimer shelf_clock;
    QList<Hit> shelf_hits;
    int shelf_hover_kind{-1}, shelf_hover_index{-1}; ///< What the pointer is over (a hit's kind and index)
    QHash<int, double> spine_lift; ///< How far each spine is drawn out of the shelf under the pointer (0 to 1)
    QList<ShelfSortKey> shelf_sort;
    Art::Finder* art_finder{}; ///< Made when first asked
    QString art_said;          ///< What it said last, of the game it looked for (art_said_of)
    QString art_said_of;
    bool shelf_sorting{};  ///< The sort line is open at the foot
    int sort_choice{};     ///< The key in hand on it
    double shelf_shift{};  ///< The lift: how far the spines stand from their place (sheet px)
    double shelf_fade{1};  ///< and how much of them shows
    double lift_t{1};      ///< 0 the lift just left a shelf, 1 arrived
    int lift_dir{};        ///< 1 going down, -1 going up
    QImage lift_old;       ///< The shelf it left, as it stood
    double floor_at{};     ///< Where the floor mark is on its way
    QHash<int, QString> shelf_kept; ///< The title in hand on each shelf (its file), kept while away
    QHash<QString, QColor> shelf_tints; ///< A cover's own colour, for its spine's band
    QString shelf_minute;
    double frame_cost{6};  ///< What a frame takes to draw, ms, evened out
    int frame_skip{1};     ///< A frame every so many of the screen's own
    double wheel_side{};   ///< A wheel's turn not yet a whole step (1/8 degree)

    Library library;
    mutable QHash<QString, QList<Game>> games_of; ///< GamesOf's answers, until the library is read again
    QJsonObject shared;   ///< The settings the reader apps take from here
    Sounds sounds;
    SteamPad pad;         ///< The Steam Controller, played here as the reader apps play it
    int axis_choice{};
    QHash<QString, int> row_choice; ///< By an item's label
    /// A picture file as it was when it was read; no file has the empty one.
    using PictureStamp = std::pair<qint64, qint64>;
    [[nodiscard]] static PictureStamp StampOf(const QString& path);
    struct LoadedPicture {
        QPixmap picture;
        PictureStamp stamp;
    };
    QHash<QString, LoadedPicture> covers;
    QHash<QString, QPixmap> spine_cache;
    QHash<QString, QPixmap> made_spines;
    std::function<QString(const QString&, const QString&)> core_name; ///< SetCoreName
    std::function<QString()> read_keys;                               ///< SetReadKeys
    std::function<QString()> ds_saves;                                ///< SetDsSaves
    QPixmap SpineOf(const QString& key, const QString& game_id);
    QTimer ticker;
    QTimer refresh_soon; ///< RefreshSoon
    QElapsedTimer clock;
    QProcess child;
    QString running;      ///< What was started and has not ended
    QString notice;
    qint64 notice_until{};
    bool sound_on{true};
    WindowSizing sizing;
    bool full_screen{};
    bool games_windowed{}; ///< Games start in a window of a size of ours, not full screen
    int place_tries{};     ///< Looks still to be taken for the started app's window
    bool dry_run{};
    bool playing_game{}; ///< A game plays over this page (SetPlaying)
    bool pc_game_in_front{}; ///< SetPcGameInFront
    bool window_forced{};  ///< --window: never full screen
    bool was_maximized{};  ///< The window was maximized before it went full screen
    /// The CONSOLES page: the settings shown for the layer chosen (all consoles, or one).
    [[nodiscard]] QList<PlaySetting> LayerSettings() const;
    /// The settings of the console chosen, those of its cards among them.
    [[nodiscard]] QList<PlaySetting> ConsoleSettings() const;
    /// The deck or the tags of the cards of the console or game chosen, asked for.
    void AskAnkiSetting(const PlaySetting& setting);
    [[nodiscard]] QString LayerConsole() const;
    /// A CONSOLES row's setting moved by so many steps; 0 with `clear` takes it back.
    void ChangeConsoleSetting(int row, int steps, bool clear = false);
    /// The CONSOLES page's rows before its settings: "Settings for", then for all consoles
    /// the game folders of every console, and with one console chosen its game, its folders,
    /// its system files and its scripts.
    [[nodiscard]] int ConsoleHeadRows() const {
        return console_layer > 0 ? 5 : 2;
    }
    /// A core's options leave the first head row out (the core, or Default settings, is the
    /// layer): the rows shown start one further on than the rows counted above.
    [[nodiscard]] int ConsoleRowsHidden() const {
        return CoreOptionsMode() ? 1 : 0;
    }
    /// The game whose own settings the page shows (empty: the console's).
    [[nodiscard]] QString LayerGame() const;
    /// Enter (or Backspace, `remove`) on one of the head rows.
    void ConsoleHeadAction(int row, bool remove);
    /// The game folders of a console, or of every console ("all"): Add folder… and each one to
    /// forget (Backspace, `remove`: the last one). `full` is the console's name for the chooser.
    void GameFolders(const QString& console, const QString& full, bool remove);

    QStringList script;
    std::function<bool(const QString&, const QString&)> core_player;
    std::function<bool(const QString&, const QString&)> core_ocr_adder;
    std::function<bool(const QString&)> game_player;
    QString script_choice; ///< A test script's answer to the next folder chooser
    QList<UnreadGame> unread_games;
    QSet<QString> ocr_games;
    /// PC games read by OCR for which text hooks can be tried (again).
    QSet<QString> hooks_to_try;
    void TryHooksOf(const QString& id);
    /// The resume notes found at the last Reload: a game's ID and file (cleaned) to when it was quit.
    QHash<QString, qint64> resume_notes;
    /// The disc each game on several discs starts with next (ResumeNote::KeptDiscKey to its file,
    /// cleaned), and that disc's resume note, if it has one: the shelf lists the first disc.
    struct DiscNote {
        QString file;
        QString id;
        qint64 saved_ms{};
    };
    QHash<QString, DiscNote> resume_discs;
    /// The game files and IDs with a resume state on the disk (SavesPanel::ResumeStates), read at the
    /// first asking after each reload of the library.
    mutable std::optional<QSet<QString>> resume_states;
    [[nodiscard]] bool ResumeStateKept(const Game& game) const;
    /// The same for what ResumeStates names: a file, or an ID.
    [[nodiscard]] bool ResumeStateNamed(const QString& name) const;
    std::function<void()> lines_changed;
    /// Reading mode was switched (Settings › Library).
    std::function<void()> reading_changed;
    std::function<void(const QString&)> hook_stop, title_removed;
    std::function<bool(const QString&, const QString&)> script_commands;
    std::function<int()> pad_style;
    std::function<void()> keyboard_used;
    int pad_forced{-2}; ///< A script's "pad": -2 as the program says, else the style shown
    QList<PlayConsole> consoles;
    PlaySettings* play{};
    int console_layer{}; ///< 0 all consoles, else the console's place in `consoles` plus one
    int core_page{};     ///< On the shelf, the core whose options are shown: its place in `consoles` plus one; 0 Default settings
    /// On the shelf the options are each core's (Settings › Cores › a core), not a page of their
    /// own: the Consoles page is left off the sections. The Cores list's Default settings shows
    /// the layer of every core.
    [[nodiscard]] bool CoreOptionsMode() const {
        return cores != nullptr;
    }
    /// Whether the Statistics tab is in the top bar: as set, and only with Reading mode on.
    [[nodiscard]] bool StatsTab() const;
    /// How many spines add a game at the shelf's end: one, or none with Reading mode off and
    /// games on the shelf.
    [[nodiscard]] int AddSpine() const;
    /// Settings › Library at Game folders.
    void OpenGameFolders();
    /// Starts the edition's music program (edition.h) as another program, and comes back as it ends.
    void RunMusic();
    /// Starts an edition launcher tab's program (edition.h) and comes back when it ends.
    void RunEditionTab(int index);
    /// Asks before leaving the program; the edition's own ways out (turning the machine off) with it.
    void AskQuit(const char* from);
    [[nodiscard]] bool HiddenItem(const Item& item) const {
        return item.kind == Item::Consoles && CoreOptionsMode();
    }
    /// From a core's options back to the Cores list.
    void BackToCores();
    /// What a loaded core plays, as the Cores list says it: "PlayStation 2", "System 4".
    [[nodiscard]] QString CoreSystem(int place) const {
        const PlayConsole& one = consoles[place - 1];
        return IsPcEngine(one.key) ? PcEngineSystem(one.key) : ConsoleFull(one.key, one.name);
    }
    int console_game{};  ///< 0 every game of that console, else the game's place plus one
    QString console_group; ///< The group open on a console's page (cores/setting_groups.json), or none
    /// Opens a group of a console's page (closing the one open), or closes it; the row stays on it.
    void ToggleConsoleGroup(const QString& group, bool open);
    QHash<QString, QList<ConsoleGame>> console_games;
    std::function<ConsoleSetup(const QString&)> console_setup;
    AnkiDecks anki_decks;
    std::function<void(const QString&)> console_folders_changed;
    std::function<QString()> save_sync_state;
    std::function<void()> save_sync_open;
    std::function<void(const QString&)> open_settings;
    std::function<void(const QRect&)> popup_preview;
    std::function<void(int)> popup_theme_preview;
    QRectF popup_preview_area; ///< On the sheet, as PaintPages last left it
    QRect popup_preview_said;
    std::function<QString(const QString&)> setting_value;
    std::function<void(const QString&, int)> setting_step;
    std::function<std::pair<QStringList, int>(const QString&)> setting_choices;
    std::function<Sign(const QString&)> setting_kind;
    std::function<std::optional<NumberRow>(const QString&)> setting_number;
    std::function<void(const QString&, int)> setting_number_take;
    std::function<ChoicePicker::Sample(const QString&)> setting_sample;
    /// A choice row's every choice at once (choice_picker.h): Enter or a click on the row.
    struct Pick {
        QString title;
        QStringList said;
        int now{-1};
        std::function<void(int)> take;
        std::function<void(int)> focus;
        ChoicePicker::Sample sample; ///< What each choice looks like, where it can be shown
    };
    [[nodiscard]] Pick PickAt(int row);
    bool OpenPick(int row);
    /// A picker of these choices over the window, in the page's colours (OpenPick's).
    /// With `beside`, the row's place in the window, the list stands at that row and the page
    /// stays as it is round it.
    void OpenChoices(const QString& title, const QStringList& said, int now, std::function<void(int)> take,
                     std::function<void(int)> focus = {}, const QRectF& beside = {}, const QString& note = {});
    [[nodiscard]] ChoicePicker::Colours PickerColours();
    /// Where the row in hand of the settings pages stands in the window; empty elsewhere.
    [[nodiscard]] QRectF RowPlace();
    QHash<int, QRectF> row_places; ///< Where the page's rows were drawn last, on the sheet
    /// The Dictionaries page (home_dictionaries.inc): a list of its own over the page's place for
    /// rows (dictionary_panel.h), placed and dressed as the page is drawn.
    void DictionaryImportAsk();
    /// Opens a dialog to configure ScreenScraper account and developer credentials (Settings › Library).
    void ScreenScraperAccount();
    void DictionaryImportFrom(int index); ///< 0 files, 1 a folder
    [[nodiscard]] bool DictionariesShown() const;
    void PlaceDictionaries();
    DictionaryShelf* dictionaries{};
    QPointer<DictionaryPanel> dictionary_panel;
    /// The Game scripts page (home_dictionaries.inc), placed and dressed as the Dictionaries one.
    [[nodiscard]] bool ScriptsShown() const;
    void ScriptArtNext();
    /// Queues every library game with no cover for a search (script_art), each at most once a
    /// week; run a few seconds after the library is read (missing_art_timer). Nothing is looked for
    /// here for the supported games that are not in the library: only SetBoxArt does that.
    void FetchMissingArt();
    /// Fetches what tells which games are missing: the published script lists, and the catalogue of
    /// cores where none is kept.
    void FetchMissingLists();
    ScriptShelf* scripts{};
    QPointer<ScriptsPanel> scripts_panel;
    CoreShelf* cores{};
    QPointer<CoresPanel> cores_panel;
    /// The Saves page (home_dictionaries.inc), placed and dressed as the Game scripts one.
    [[nodiscard]] bool SavesShown() const;
    QPointer<SavesPanel> saves_panel;
    /// The OCR page (ocr_panel.h, home_dictionaries.inc), made as the window is.
    OcrPanel* EnableOcr();
    [[nodiscard]] bool OcrShown() const;
    QPointer<OcrPanel> ocr_panel;
    bool licences_program_only{}; ///< OpenLicences: the program's own, without asking which
    [[nodiscard]] bool CoresShown() const;
    /// Box art looked for by itself for each of `games`, one after another (ScriptArtNext).
    void FindArtOfAll(const QList<ScriptGame>& games);
    void StopFindingArt();
    [[nodiscard]] bool FindingArt() const;
    Art::Finder* script_art{}; ///< Box art the Game scripts page asked for, one game after another
    QList<ScriptGame> script_art_queue;
    int script_art_done{}, script_art_total{}, script_art_found{};
    bool script_art_quiet{}; ///< The queue was filled by FetchMissingArt: no message when it ends
    QTimer* missing_art_timer{};
    QString dictionary_style; ///< What the panel was dressed for last (theme and scale)
    bool anki_from_welcome{};  ///< The Anki setup was opened by the first steps, which wait for it
    bool cores_from_welcome{}; ///< Settings › Cores was opened by the first steps, which resume when it closes
    bool cores_from_welcome_add{}; ///< "Add game another way" was chosen before that
    QPointer<ChoicePicker> picker;
    QPointer<BoxArtBox> box_art; ///< Choosing a game's cover, made when first asked
    QList<ShelfTitle> art_run;    ///< The games of a run through those without a cover
    int art_run_at{};
    int art_run_kept{};
    std::function<bool(const QString&)> setting_is_set;
    std::function<void(const QString&)> setting_reset;
};

} // namespace Home
