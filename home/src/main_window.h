// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QLockFile>
#include <QPointer>
#include "saves_index.h"
#include "state_picture.h"
#include "controller_map.h"
#include "pc_keys.h"
#include "pc_face_click.h"
#include "pointer_hiding.h"
#include "anki_box.h"
#include "crt_menus.h"
#include "crt_page.h"
#include "popup_editor.h"
#include "dictionary_shelf.h"
#include "companion_window.h"
#include "game_overlays.h"
#include "reading_log.h"
#include "jiten_list.h"
#include "script_shelf.h"

// The one program's one window: Furoshiki's own page, and the game,
// which a core draws into a widget of this window (the screen) while the reader's windows lie
// over it.

#include <atomic>
#include <QHash>
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include <mutex>
#include <QMainWindow>
#include <QPointer>
#include <QSet>
#include <QThread>
#include <QTimer>
#ifndef HOME_PUBLIC // the updater is the dev line's
#include "updater.h"
#endif
#include "core_library.h"
#include "ocr_engines.h"
#include "scene_store.h"
#include "core_manifest.h"
#include "core_shelf.h"
#include "core_session.h"
#include "addons.h"
#include "hook_processes.h"
#include "window_list.h"
#include "line_titles.h"
#include "edition.h"
#include "play_settings.h"
#include "popup_style.h"
#include "pad_names.h"
#include "pad_bluetooth.h"
#include "choice_picker.h"
#include "section_menu.h"

class QAction;
class QAudioSink;
class QMenu;
class QStackedWidget;
namespace ReaderApp {
struct PresentedLine;
}

namespace ReaderUi {
class LookupFlow;
class PopupWeb;
}

namespace Home {

namespace Art {
class PreviewShots;
}
class VnGuides;
class GuideList;

class HomeWindow;
class OftenWords;
class SavesPanel;

/// The widget a core draws the game into: a native window of its own, painted by nobody but
/// the core. Its keys are the console's buttons; its pointer goes to the reader first.
class GameScreen : public QWidget {
    Q_OBJECT

public:
    explicit GameScreen(QWidget* parent);
    QPaintEngine* paintEngine() const override {
        return nullptr;
    }
    /// The console's buttons the keyboard holds now (by the core's bits).
    [[nodiscard]] uint64_t KeyButtons() const {
        return key_buttons.load();
    }
    /// Which key is which of the console's buttons (by the core's description).
    void SetButtons(const reader_core_info& info);
    /// Where the pointer goes when the reader does not keep it: the game's (a 3DS's lower
    /// screen, a light gun), with READER_CORE_POINTER_* flags; true when the game took it.
    void SetPointerSink(std::function<bool(const QPointF& at, uint32_t flags)> sink) {
        pointer_sink = std::move(sink);
    }
    /// A click of the game's own left mouse button at a place in this widget.
    void ClickGame(const QPointF& at);
    /// Whether a dictionary popup is open over the game.
    void SetPopupOpen(std::function<bool()> open) {
        popup_open = std::move(open);
    }
    enum class RightButton {
        QuickMenu,
        GameMenu, ///< A PC game's
        Game,     ///< The game's own second button; an open popup is closed instead
    };
    void SetRightButton(RightButton does) {
        right_button = does;
    }
    /// A new window of the system's in place of this one, with the same size and place. Only while
    /// no core draws in it.
    void RenewWindow();

signals:
    void Resized();
    void MenuWanted();
    /// Escape: the popup closes, or the Game menu opens.
    void BackWanted();
    void ReadAskedWanted();
    void ReaderMenuWanted();
    void SettingsWanted();
    void FullScreenWanted();
    /// F5 and F8: the savestate slot chosen last written, or loaded.
    void QuickStateWanted(bool load);

protected:
    void paintEvent(QPaintEvent*) override {}
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    /// A key pressed while a line's voice is played again (LineVoice) ends it, but not one
    /// held with others. True when the key does nothing more.
    [[nodiscard]] bool LineVoiceKey(const QKeyEvent* event) const;
    int line_key{}; ///< The key that ended a line's voice or closed an open line, while it is held

    std::map<int, int> key_bits; ///< Qt's key to the console's button bit
    std::atomic<uint64_t> key_buttons{0};
    std::function<bool(const QPointF&, uint32_t)> pointer_sink;
    bool clicking{}; ///< a click made for the reader is being held (ClickGame)
    std::function<bool()> popup_open;
    RightButton right_button = RightButton::QuickMenu;
    uint32_t game_pointer{}; ///< The flags of a press the game took, until it is let go
};

class SettingsWindow;

class ControllerScreen;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow();
    ~MainWindow() override;

    [[nodiscard]] HomeWindow& Home() const {
        return *home;
    }
    /// Plays a game here: `app` is the reader app whose game it is ("station-reader"), or
    /// empty to choose the core by the file's type. False, with `error`, when no core plays it.
    bool Play(const QString& chosen, const QString& app, QString& error);
#ifndef READER_NO_SAVE_SYNC
    /// A pairing link: save sync set up from it, the settings window's Save
    /// sync tab shown. False, with `error`, when it is not one.
    bool UsePairing(const QString& link, QString& error);
#endif
    /// Reads a title from lines (line_source.h) or from a window by OCR (ocr_source.h): `path`
    /// as the lines' file names it ("lines://websocket/<ID>", "lines://ocr/<ID>",
    /// line_titles.h). Its lines stand in the text strip over the desktop. False, with `error`,
    /// when it cannot be read.
    bool ReadLines(const QString& path, QString& error);
    /// Ends the reading from lines: the strip goes, what was read goes into the page's sums.
    void EndLines();
    /// Whether a core here plays the games of this reader app.
    [[nodiscard]] bool Plays(const QString& app);
    /// Ends the game and shows Furoshiki's page again.
    void EndGame();
    /// Opens a game at the scene that a card links to (scene_store.h). Asks first while a game is open.
    void OpenScene(const QString& link);
    /// Takes the links that are clicked while the program is open. Once; only with scene links on.
    void ListenForScenes();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    struct Loaded {
        Core core;
        std::unique_ptr<CoreSession> session;
    };
    /// The core for this app (or, with none, for this file's type), loaded once.
    Loaded* CoreFor(const QString& app, const QString& path, QString& error);
    /// The console and the ID, as its settings and the library have them, of a game known by the
    /// reader's ID alone (console_rules.h, PlaceOfGame).
    [[nodiscard]] std::pair<QString, QString> PlaceOfGame(const QString& id) const;
    /// The core stored with a game's library entry, by its file; empty when none is.
    [[nodiscard]] QString StoredCoreOf(const QString& path) const;
    /// Empty when the game's script can run on the core chosen for it; else why it is passed over.
    /// Also hands the reader that core's script interface version.
    [[nodiscard]] QString ScriptProblem(const Loaded* entry, const QString& path) const;
    /// The cores installed here, found without loading them (core_manifest.h): their consoles
    /// and settings from each core's core.json. A core with none is loaded once to write it.
    void FindCores();
    /// The core loaded (once), and with `start` started too (StartSession). Null, with `error`,
    /// when it does not load or start.
    Loaded* LoadedCore(const InstalledCore& core, bool start, QString& error);
    /// The cores found again after one was installed, updated or removed on the Cores page:
    /// the consoles, their settings and the games' search, loaded cores left as they are.
    void CoresChanged();
    /// Whether the core of this id is loaded in the program now (its file cannot be replaced).
    [[nodiscard]] bool CoreLoaded(const QString& id) const;
    /// Offers a one-time core download prompt for systems missing from an existing profile.
    void OfferCoreMigrationIfNeeded();
    bool core_migration_waiting{false};
    /// Ends the program and starts it again (Settings › Cores, for an update of a loaded core).
    void RestartProgram();
    /// Says where an export was saved, or (an empty path) that it was not.
    void SayExported(const QString& path);
    void ExportStatistics(bool csv);
    /// Asks for a settings file (or takes `from`) and, once confirmed, starts Furoshiki again with it.
    void ImportSettings(const QString& from = {});
    /// The installed core of a console, or null.
    [[nodiscard]] const InstalledCore* InstalledOf(const QString& key) const;
    /// The description of the installed core of a console, or null.
    [[nodiscard]] const CoreManifest* ManifestOf(const QString& key) const;
    bool StartSession(Loaded* entry, QString& error);
    /// A console's folders, as its core is given them: the program's consoles/<key>/..., or
    /// the saves and system files of the console's own app where it has them (app_folders.h).
    struct ConsoleFolders {
        QString data, saves, states, system;
        QString sync;    ///< Save sync's notes folder of the console's app, or empty
        QString program; ///< The console's app's program, or empty
    };
    [[nodiscard]] ConsoleFolders FoldersOf(const QString& key, const QString& app) const;
    /// Where a console's games keep their own saves inside its saves folder, as save sync looks
    /// at them (the PSP's PSP/SAVEDATA, the 3DS's SD card titles, the Vita's memory card).
    [[nodiscard]] static QString SavedataOf(const QString& key, const QString& saves);
    /// Brings PSP saves that an earlier copy put where the core does not look to where it does.
    void RepairPspSaves();
    QString psp_repaired; ///< the save folder it has looked at in this run
    /// Settings › Saves (saves_panel.h): its consoles, playing from a state and save sync.
    void SetUpSaves();
    /// Settings › Saves: chooses the folder `key`'s games keep their saves in, or Furoshiki's own.
    void ChooseSaveFolder(SavesPanel* saves, const QString& key);
    /// The folder `key`'s saves are in with `folder` chosen for them, or with none (empty).
    [[nodiscard]] QString SaveFolderWith(const QString& key, const QString& app, const QString& folder);
    /// Asks whether the saves are copied to `folder` (empty: Furoshiki's own) before it is used.
    void AskCopySaves(SavesPanel* saves, const QString& key, const QString& name, const QString& app, const QString& folder);
    /// Whether that console's core has its save folder in hand, so that it can't be changed now;
    /// the page then says what to do first.
    [[nodiscard]] bool SaveFolderInUse(const QString& key, const QString& name);
    /// Makes `folder` (empty: Furoshiki's own) `key`'s save folder, copying the saves there first if asked.
    void UseSaveFolder(SavesPanel* saves, const QString& key, const QString& name, const QString& app, const QString& folder,
                       bool copy);
    int slot_pending{-1}; ///< A state to load once the game just started is under way (Saves)
    int slot_wanted{-1};  ///< The state the Saves page asked for, taken by the next Play alone
    qint64 slot_wanted_saved{0}; ///< When that state's file was written, as the Saves page listed it
    qint64 chosen_saved{0};      ///< The same for the state being loaded: checked against the core's slot
    Scenes::Scene scene_saving;  ///< The scene whose state the core is writing (an empty id: none)
    bool scene_dropped{};        ///< Its card was not made: it is not kept
    bool scenes_heard{};         ///< ListenForScenes ran
    /// The choice whose state the core is writing, or whose state is being put away (an empty id:
    /// none), its line in the backlog, and when the core was asked.
    Scenes::Scene choice_saving;
    qint64 choice_line{};
    QElapsedTimer choice_clock;
    /// Going back to a choice: the place being kept first (an empty id: none), and the choice.
    Scenes::Scene place_saving;
    qint64 back_to{};
    QString back_state;
    QString place_loading;       ///< The kept place being loaded: removed once the game is there
    QString place_left;          ///< The place kept as a choice was gone back to, until the game is there
    bool playing_scene{};        ///< The game was opened at a scene: where it stops is not kept
    int chosen_slot{-1};  ///< That state while it is being loaded into the running game
    int chosen_tries{0};  ///< How often its load is still asked again when the core refuses it
    /// The settings that apply to the running core's console (and game), handed to it.
    void ApplyPlaySettings(const QString& game);
    /// Says something where the user is: at the foot of the pages, or over the game.
    void Tell(const QString& text);
    /// Every setting for playing that was saved, or could not be (PlaySettings::SetSaved): handed to
    /// the running game, and said where it takes effect only with the next start.
    void PlaySettingsSaved(bool written);
    /// The running game's values of the settings its core takes at a start, by their keys.
    [[nodiscard]] QMap<QString, QString> StartValues() const;
    /// The add-ons of the game starting (addons.h): their scripts into the reader's profiles,
    /// their settings into the game's layer (once), their companion started. True when a
    /// script changed.
    bool StartAddons(const QString& console_key, const QString& game);
    /// The add-on of the game playing that has a companion's page, or none.
    [[nodiscard]] const Addon* PlayingCompanion() const;
    /// The CRT filter's page and the filter over the program's pages (crt_page.h, crt_menus.h).
    void SetUpCrt();
    void OpenCrtPage(int at = -1); ///< At one of CrtTargets, or where a change goes by itself
    /// Whose settings the CRT filter's page has: all consoles, each console, the game playing.
    [[nodiscard]] QList<Home::CrtPage::Target> CrtTargets() const;
    void ApplyCrtMenus();
    /// What the page's preview shows for a console or a game: the game playing, else the last
    /// picture of one left to go on later.
    [[nodiscard]] Home::CrtPage::Source CrtPreview(const Home::CrtPage::Target& target) const;
    /// The popup's settings (popup_style.h) on every console's list, its CSS files as choices.
    void AddPopupSettings();
    /// The popup's editor (popup_editor.h), over the pages, or over a game's.
    void SetUpPopupEditor();
    void OpenPopupEditor();
    void PopupSettingsChanged(); ///< The popup's settings were kept: what shows them shows them again
    /// Settings › Popup › Style files, and the two settings of some lines' length.
    void ImportPopupStyle();
    void ExportPopupStyle();
    void EditPopupText(const QString& key, const QString& title, const QString& hint, const QString& example);
    /// The popup's opacity in per cent, on the layer that the Popup page edits.
    [[nodiscard]] int PopupOpacity() const;
    void SetPopupOpacity(int per_cent);
    /// Where the Popup page reads and writes the popup's settings (PopupStyle::PageLayer, for the
    /// game playing), and the key of one of its rows (empty: not the popup's).
    [[nodiscard]] PopupStyle::Layer PopupPageLayer() const;
    [[nodiscard]] QString PopupPageKey(const QString& row) const;
    /// The settings window (settings_window.h), made when it is first opened.
    void OpenSettings(const QString& tab = {});
    /// Settings › Popup › Offline word audio: selects a Local Audio Server file (or clears it)
    /// and formats its display label (WordAudio::FromLocal).
    void ChooseLocalAudio();
    [[nodiscard]] static QString LocalAudioSaid(const QString& path);
    /// Opens the settings pages (pausing and overlaying the running game if one is active).
    void ShowSettingsPages();
    /// Queries the paired save sync service for companion service addresses (services.h).
    /// When `say` is true, displays the result on the home page.
    void AskHomeServer(bool say);
    /// Asks for a newer program: a published one asks GitHub (release_notice.h), the dev line's
    /// the Files page (updater.h). `say`: the user asked, and is told either way.
    void CheckUpdate(bool say);
#ifndef HOME_PUBLIC
    Home::Updater::Offer update_offer;
#endif
    QString update_said{QStringLiteral("CHECK NOW")};
    QPointer<SettingsWindow> settings_window;
#ifndef READER_NO_SAVE_SYNC
    QStringList sync_folders; ///< Save sync's notes folder of each console started
#endif
    QString popup_folder;

    /// A game of a console the program plays, as its own file of that console names it.
    struct OwnGame {
        QString id, title, path;
        bool script{true}; ///< A game script reads it; false: listed all the same, with a mark
        QString core;      ///< The core that took it when the games were looked for (core_manager.h)
    };
    /// Looks (in the background) for each console's games: in the folders of the games the
    /// apps' files name, the folders the settings name, and where games were played; each file
    /// of the core's types that it says is a game with a text profile. Then WriteOwnFile.
    void FindGames();
    /// Remembers the game folders found by themselves (library/found_folders).
    void KeepFoundFolders(const QStringList& found);
    /// The games found (FindGames), on the page and in the program's files.
    void ShowFoundGames(const std::map<QString, QList<OwnGame>>& found, std::map<QString, PictureFolders>& pictures);
    bool games_shown{}; ///< ShowFoundGames ran once
    /// Furoshiki's file for a console the program plays (apps/reader-home-<key>.json, the
    /// format every reader app writes): its games, and with `stats` what was read of them.
    void WriteOwnFile(const QString& key, bool stats, bool scanned = false, PictureFolders* read = nullptr);
    /// A game whose file is not where the library has it: the player may show where it went, or
    /// have the game folders looked through again. False when it is not such a game.
    bool OfferLocate(const QString& app, const QString& path);
    /// `file` taken as the missing game's, once it is known to be that game; then it is played.
    void LocateAt(const QString& file);
    void MoveGame(const QString& file);
    /// What was kept of a game under its file's old place (its resume note, the disc it was left
    /// on) goes to the new one.
    void CarryPlace(const QString& key, const QString& id, const QString& from, const QString& to);
    /// A game played here is kept in program/games.json, so that it stays listed.
    void RememberGame(const QString& key, const QString& id, const QString& path);
    void ShowGame(bool shown);
    QStringList picture_settings;
    QMap<QString, QString> started_with; ///< StartValues as the running game was started
    QMap<QString, QString> start_said;   ///< StartValues as they last were when said to wait for a start
    bool apply_waiting{};                ///< PlaySettingsSaved hands the settings to the game in a moment
    void SendWindow();
    void PollPads();
    /// The mouse pointer goes as a controller's button is pressed or Lookup mode starts, and comes
    /// back with the mouse (PollPads looks).
    void HidePointer();
    void LookAtPointer();
    /// Reading with the controller's d-pad: what a test says in place
    /// of a button (start, stop, toggle, left, right, up, down, lb, rb, shorter, longer, x, y,
    /// b, a, say). Returns where the cursor is then.
    QString ReadCommand(const QString& what);
    /// The state mark and the hint bar over the game, as the reading and the settings now are.
    void ShowReadHud();
    /// Updates the popup's controller button labels for the active controller (including trigger
    /// labels on tabs while reading).
    void SetPopupKeys();
    /// The popup's marks by these names; `reading`: as in Lookup mode, where the triggers change tabs;
    /// `say`: SayButton's.
    [[nodiscard]] static QJsonObject PopupKeys(const Home::PadNames::Names& names, bool reading, int say);
    /// The controller button that says the popup's word: the stick click that neither starts
    /// reading (`start_mask`, SDL bits) nor goes into the popup; -1 when both are taken.
    [[nodiscard]] static int SayButton(uint32_t start_mask);
    /// What starts reading, as the settings have it, by these names.
    [[nodiscard]] static QStringList ReadStartCaps(const Home::PadNames::Names& names);
    QString read_hud_shown;
    /// The controller as PollPads last saw it, for the input drawn in Lookup mode: SDL's buttons
    /// as bits, then the sticks and triggers in SteamBridge::Axis order, from -1 to 1.
    uint32_t read_input_buttons{};
    std::array<float, 6> read_input_axes{};
    /// The dictionary popup that is open (over the game, the OCR overlay or the line strip), or none.
    [[nodiscard]] ReaderUi::LookupFlow* OpenPopup() const;
    /// The Game menu over the game (closed again where it is open), at the row labelled `at`
    /// where it has one, else at its first row.
    void OpenMenu(const QString& at = {});
    /// The Game menu row whose page now stands over the paused game (Popup, Anki, Dictionaries,
    /// Game settings, More settings): leaving the pages for the game opens the menu again at it.
    /// Empty when the pages were opened some other way; cleared when the game ends.
    QString menu_return_row;
    /// The next picker over the game reuses the picture the Game menu took (the game stood
    /// paused under the pages and is not let go before the menu opens again).
    bool menu_reopening{};
    /// The Anki setup was opened by the Game menu's Anki row: putting it away goes back to the game.
    bool anki_from_menu{};
    /// The Anki setup over the pages for the Game menu's Anki row, tried again while the pages
    /// have not been dressed in their look yet (`tries` left), else the stock window.
    void OpenAnkiFromMenu(int tries);
    /// The Game menu at its Reading section (F1, the right button); closed again where it stands there.
    void OpenReadingMenu();
    /// The Game menu's sections and rows for the game playing.
    [[nodiscard]] std::vector<Home::MenuSection> GameMenu();
    /// The Game menu on the screen, one that is fading out too; or none.
    [[nodiscard]] Home::SectionMenu* GameMenuUp() const;
    [[nodiscard]] Home::ChoicePicker::Colours MenuColours() const;
    /// Opens the menu, or gives the one that is up its rows again and keeps it up. Empty: where it stands.
    void ShowGameMenu(const QString& section, const QString& row);
    /// A list in the Game menu, in its rows' place; its first row is the way back.
    void OpenMenuList(const QString& title, const QStringList& labels, int now, std::function<void(int)> picked, const QString& note = {});
    /// A question in the Game menu, Cancel in hand. Cancel does `back`, or goes back to the menu's rows.
    void AskInMenu(const QString& title, const QString& yes, const QString& note, std::function<void()> then, std::function<void()> back = {});
    /// The answers to "Quit Furoshiki?" with a game playing, and what each does.
    [[nodiscard]] static QStringList QuitChoices();
    void QuitAs(int choice);
    /// The picker over the game in the screen's new size.
    void FitPicker();
    /// Runs `then` once the picker has gone and the game goes on: what it starts needs the game to run.
    void OnceGameGoesOn(std::function<void()> then);
    /// The save slots, slot `at` in hand.
    void OpenStatePicker(bool load, int at = 0);
    [[nodiscard]] Home::ChoicePicker::Colours OverlayColours() const;
    void OpenBacklogOverlay();
    /// The backlog over the game at line `line` of `game`, whichever game that is.
    void OpenBacklogAt(const QString& game, qint64 line);
    /// The backlog of `game` over the library, searched for `search` where that is not empty.
    void OpenLibraryBacklog(const QString& game, const QString& search);
    /// Whether that is up; and closed at once, for a game that is shown.
    [[nodiscard]] bool LibraryBacklog() const;
    void CloseLibraryBacklog();
#ifndef READER_NO_EXPLAIN
    void OpenExplainOverlay(const ReaderApp::PresentedLine& presented);
#endif
    void OpenPickerOverlay(const QString& title, const QStringList& labels, int now, std::function<void(int)> picked,
                           const QString& note = {});
    void CloseGamePicker();
    /// The game paused and its picture behind the card that `make` opens over the screen.
    void ShowPicker(const std::function<Home::ChoicePicker*()>& make);
    QPointer<Home::ChoicePicker> game_picker;
    QPointer<Home::GameBacklogOverlay> backlog_overlay;
    Home::JitenList jiten{nullptr};
    /// The status a title has on Jiten, and the choice of another.
    /// The kept clips of the game that is ending, for a recording of them: their files stay until
    /// the next game starts.
    void NoteSession();
    void SaveSessionVoices();
    /// The key on the game's page: saves them, or once they were, opens their folder.
    void SaveOrOpenSessionVoices();
    /// The reading log of the game just quit: saved, or once it was, opened.
    void SaveSessionLog();
    struct Ended {
        QString id; ///< The game in the library
        Home::ReadingLog::Session session;
        bool log_saved{}, voices_saved{};
    };
    Ended ended;
    /// The program closes over a game: its voices are saved at the next start, where that is wanted.
    void LeaveSessionVoices();
    void LeaveVoicesOf(const Home::ReadingLog::Session& session);
    void SaveLeftVoices();
    bool joining_voices{}, saving_log{};
    void AskJitenStatus(qint64 deck, const QString& title);
    /// The game just played: its characters to Jiten, where that is on.
    void SendJitenCharacters();
    Home::OftenWords* often_words{}; ///< Made at its first use; the page owns it
    QPointer<Home::GameBacklogOverlay> companion_backlog; ///< The companion's Backlog tab, while it has one
#ifndef READER_NO_EXPLAIN
    QPointer<Home::GameExplainOverlay> explain_overlay;
#endif
    bool game_picker_replacing{};
    /// Whether a picker, the Backlog or Explain Line is over the game now, so that the game is
    /// paused already (asked before the next one is opened).
    [[nodiscard]] bool MenuOverGame() const;
    /// The game's picture behind a picker or overlay `over` opening over the game, handed to
    /// `show`, and the game paused once it is taken (a core such as Vita3K gives none once
    /// paused). `paused`: another menu over the game has it paused already, and the picture
    /// that menu took is shown again.
    void PictureBehind(QWidget* over, bool paused, std::function<void(const QImage&, const QRectF&)> show);
    /// The picture the first menu over the game took as it opened, and where it stands in the
    /// screen widget: its sub-pickers, the Backlog and Explain Line, and the Game menu opened
    /// again stand on it while the game stays paused.
    QImage menu_picture;
    QRectF menu_picture_where;
    /// The text panel (the strip of lines) shown or hidden: a shortcut's action.
    void ToggleTextPanel();
    /// The pointer at `at` (the screen widget's units) to the game's screen under it, where
    /// the core takes one there.
    bool PointerToGame(const QPointF& at, uint32_t flags);
    /// A controller's motors (the core's rumble), on the main thread.
    void Rumble(uint32_t port, uint16_t strong, uint16_t weak);
    /// The Game menu's pickers that change with the game: discs, controllers, patches and
    /// cheats (each with a way back to the Game menu).
    void OpenDiscPicker();
    void OpenPortPicker();
    void OpenPortDevicePicker(uint32_t port);
    void OpenPatchPicker(int row_now = -1);
    /// Whether the running core runs as fast as it can (Fast forward), and the switch.
    [[nodiscard]] bool CanFastForward() const;
    void SetFastForward(bool on);
    void NormalSpeed(); ///< Ends fast forward, with nothing said
    void SaveStateTo(int slot);
    /// The state for a card that is being made, kept as a scene (scene_store.h): its link, or empty.
    [[nodiscard]] QString KeepScene(const QString& line);
    void DropScene(const QString& link);
    void SceneSaved(bool written, const QString& why);
    void StartScene(const Scenes::Scene& scene);
    /// A state kept at a choice that just came up, where that is on (ReaderSettings::ChoiceStates).
    void ChoiceShown(const ReaderApp::PresentedLine& presented);
    void KeepChoiceState(qint64 line);
    /// Whether the running game can go back to a choice.
    [[nodiscard]] bool ChoicesHaveStates() const;
    [[nodiscard]] Scenes::Scene SceneHere() const;
    [[nodiscard]] Home::ChoicesHost HostOfChoices();
    /// Keeps the place the game is at, then loads the state kept at a choice.
    void BackToChoice(qint64 visit, const QString& state);
    void BackToPlace(const Scenes::Scene& place);
    /// The core is done with a state of a choice or of a kept place.
    void ChoiceStateDone(bool saved, int slot, bool done, const QString& why);
    void LoadStateFrom(int slot);
    void LoadChosenState();
    /// Where a savestate's picture is kept: states/pictures/<game>/<slot>.png of its console.
    [[nodiscard]] QString StatePicture(int slot) const;
    /// The running game's save folder, opened in the system's file manager.
    void OpenSaveFolder();
    /// Opens the cheat code editor for the running game (READER_CORE_SETTING_CODES).
    void EditCodes();
    void ToggleFullScreen();
#ifndef READER_NO_SAVE_SYNC
    /// Save sync for an installed core's console (save_sync/host.h), where the core can tell
    /// its save moments and save sync knows the console's saves: started with the program,
    /// whether a game of the console is played or not.
    void StartSaveSync(const CoreManifest& manifest);
    /// The save moments of a core just started, told to its console's save sync.
    void AttachSaveSync(Loaded* entry);
    /// The Save sync window (the reader apps' own), over the game or the page.
    void OpenSaveSync();
#endif
    /// The reading statistics to the service, as the apps send theirs (with save sync on;
    /// nothing in a build without it).
    void SendStats();
    /// The other devices' reading from the save sync service into the statistics folder.
    void TakeOthersStats();
    /// The statistics changed under the page (reading time tidied): its files made again and sent.
    void StatsChanged();
    /// The statistics record written into every console's file among the apps'.
    void WriteOwnStats();
    /// The development channel's commands for what the menu does (reader_host.cpp asks).
    bool ProgramCommand(const QString& name, const QStringList& parts, const std::function<void(const QString&)>& reply);

    /// The reader's windows and session, made once: before the first game or title read.
    void InstallReader();
    /// A page script's commands for the lines and the strip (HomeWindow::SetScriptCommands).
    bool LinesCommand(const QString& word, const QString& rest);
    /// The lines' file of the page (apps/reader-home-lines.json) with what was read of them.
    void WriteLinesFile(bool stats = false); ///< `stats`: with what was read, also before the reader was used
    class LineSource* lines{};
    /// A title read by a hook Furoshiki starts itself (hook_source.h), and the programs seen
    /// running that such titles are hooked in.
    class HookSource* hook{};
    QSet<QString> hooks_seen;
    bool ReadHook(const Lines::Title& title, QString& error);
    void WatchHooks();
    void HookSeen(const QList<Hooks::Program>& programs);
    /// Whether a game is played or read, or one is being added: no title is read by itself then.
    [[nodiscard]] bool ReadsHere() const;
    // A PC title's program started from the library (pc_launch.h).
    /// Starts the title's program unless it runs: found, then Proton (fetched once, after asking).
    /// Looking for it and starting it happen beside the window's thread. `then`, called while the
    /// title is still read: false when something is asked for or downloaded first (the companion
    /// waits for that).
    void StartPcProgram(const Lines::Title& title, std::function<void(bool companion)> then = {});
    [[nodiscard]] bool ReadsTitle(const QString& id) const;
    QString pc_starting; ///< The title whose program is being looked for or started
    /// A title read by OCR from a window that is not open: its game's program started (asked for
    /// once where it is not known yet).
    void StartOcrProgram(const Lines::Title& title);
    /// The title's program file kept in the library once it is seen running.
    void RememberPcProgram();
    /// GE-Proton fetched, then the title `id` read (and its program started).
    void FetchForPc(const QString& id, const QString& key);
    class QObject* proton_fetch{}; ///< Hooks::Fetch of GE-Proton, while one runs
    QString pc_waiting;            ///< The title whose program starts once Proton is here
    QSet<QString> pc_remembered;   ///< Titles whose program's file was looked at this run
    class TextStrip* strip{};
    /// A window read by OCR (ocr_source.h), and the reader's layer over that window.
    class OcrSource* ocr{};
    class OcrOverlay* overlay{};
    // Aligns hooked text lines over the game's rendered text using OCR by reading the game window
    // on each new line and matching character positions.
    class OcrClient* placer{};
    class HookTry* hook_try{};
    Lines::Title read_title; ///< The title that OCR or a hook reads, as the titles' file has it
    bool reading_on{};       ///< The way of reading is being changed: the companion stays
    int place_generation{};
    QRectF place_area{0, 0, 1, 1}; ///< Where in the window the text was last: read there first
    void PlaceHooked(const ReaderApp::PresentedLine& presented);
    void PlaceSeen(const ReaderApp::PresentedLine& presented, int generation);
    void HookedPlaced(const ReaderApp::PresentedLine& presented, bool ok, const QString& seen, const QList<QRectF>& layout);
    // A core's game that has no script, read by OCR from the core's own picture (core_ocr.h;
    // line_titles.h, Lines::CoreGame).
    class CoreOcr* core_ocr{};
    struct PendingPlay {
        QString path;
        QString app;
        QString key;
    };
    struct MissingFile {
        QString key, app, id, title, path;
    } missing_file; ///< The game OfferLocate asked about
    bool find_after_game{}; ///< A game was found in another folder: its neighbours are looked for once it ends
    PendingPlay pending_play; ///< A game waiting for its missing core to be installed from Settings › Cores
    /// Where a game's text is, asked once as a console's game no script reads first runs: at once, when
    /// the first line is read, or not at all (the lower third then). `added`: from Add game.
    void AskWhereText(bool added);
    void ShowWhereText(const QString& id);
    /// The built-in OCR engine that would read, when it is one to download that is not here yet.
    [[nodiscard]] static std::optional<OcrEngines::Engine> EngineToGet();
    /// Downloads it while the game goes on; OCR then starts and asks where the text is.
    void GetOcrEngine();
    QPointer<OcrEngines::Download> ocr_download;
    void AreaAtFirstLine(const QString& text);
    QString area_on_text; ///< The game whose text area is asked for at its first line read
    QString ocr_pending;  ///< A game's file the wizard asked to be read by OCR: added once it says which game it is
    QString ocr_said;     ///< What was last said of OCR over the game (each state once)
    /// The wizard's: the game of `path` (a console's key, or none) goes on the shelf read by OCR and plays.
    bool AddCoreOcrGame(const QString& console, const QString& path);
    /// Whether a script reads the game of that ID.
    [[nodiscard]] static bool HasScript(const QString& id);
    /// Whether an engine script here reads every game of the console, one without a script of its own too.
    [[nodiscard]] static bool EveryGameRead(const QString& console);
    /// Whether a script reads the running game: its own, or its engine's (chosen as the game starts).
    [[nodiscard]] bool PlayingHasScript() const;
    /// The playing game's entry as kept, or one made for it now (not yet kept).
    [[nodiscard]] Lines::CoreGame PlayingCoreGame() const;
    /// Reads the playing game by OCR if it is one that is (and has no script); else stops.
    void StartCoreOcr();
    void StopCoreOcr();
    /// The area step over the playing game's picture, as it stands now; then it is read.
    void AskCoreArea();
    /// The game's own switch.
    void SetCoreOcrOn(bool on);
    void ReadAskedBoxes();
    /// The games read by OCR on the consoles' shelves, and the page told which they are.
    void ShelveOcrGames();
    /// The strip, made once, for whichever source's lines have no place on a screen.
    void MakeStrip();
    // The companion (companion_window.h): while a title of this computer is read (a hook, a
    // window read by OCR, lines), the program's window gives way to it, and comes back after.
    class CompanionWindow* companion{};
    QTimer* companion_watch{}; ///< A hooked program that closes ends the reading
    bool companion_attached{}; ///< The hook has been in its program since the reading began
    bool companion_wanted{true}; ///< A PC game's companion window is shown (out of sight until asked for)
    bool companion_on{}; ///< A title of this computer is read with the companion (shown, or out of sight under gamescope)
    bool companion_core{}; ///< The companion was opened beside a console's game (OpenCoreCompanion)
    bool companion_lookups_last{}; ///< A word was looked up last on the companion's line, not over the game or in the strip
    // The reader's keys while a title of this computer is read and its window is in front (on
    // Windows): taken from the system only while the game is in front, let go when it is not.
    struct ReadingKey {
        class GlobalKey* key{};
        char letter{};
        bool shift{};
    };
    QList<ReadingKey> reading_keys;
    QTimer* reading_keys_watch{};
    bool reading_keys_held{};
    void WatchReadingKeys(bool on);
    /// Whether the window of the title read (its hook's program, the window read by OCR) is in front.
    [[nodiscard]] bool ReadGameInFront() const;
    /// The reading clock paused or going again (Ctrl+T, the companion's pause button).
    void ToggleReadingClock();
    /// The settings pages from the companion's Menu tab: the program's window comes up at the
    /// page `open` chooses, and leaving the pages puts it away again, back to the companion's menu.
    void PagesFromCompanion(const std::function<void()>& open);
    /// The engine or service OCR reads with, as the companion's row says it.
    [[nodiscard]] QString OcrEngineShown() const;
    /// The OCR engines to choose from in the companion; `use` has the one chosen read at once.
    QList<CompanionWindow::Actions::Option> CompanionEngines(const std::function<void(const Lines::OcrSettings& now)>& use);
    /// The open windows to choose from for the game read by OCR.
    QList<CompanionWindow::Actions::Option> CompanionWindows();
    /// What is taken out of the hook's lines, as the companion's row says it, and its list.
    [[nodiscard]] QString CleanUpShown() const;
    QList<CompanionWindow::Actions::Option> CompanionCleanUp();
    bool SetCleanUp(const Lines::Cleaning& clean);
    /// Changes how the game read by OCR is kept and goes on reading it with that.
    bool ChangeReadWindow(const std::function<void(Lines::Title& title)>& change);
    /// The text areas of the game read by OCR drawn anew over its window, then back to the companion.
    void AskWindowArea();
    // A title of this computer read by OCR or by a text hook (hook_try.h, line_titles.h).
    /// Its rows, its notice and the switch between the two, in the companion's Source tab.
    void CompanionWays(CompanionWindow::Info& info);
    /// Reads the title on by a text hook, or by OCR; its library entry and figures stay the same.
    void ReadOnBy(bool by_hook);
    /// Text hooks are tried with the title that OCR reads, from the first again.
    void TryHooks();
    void StopTryingHooks();
    /// The text hook chosen by hand, on the library's own step.
    void ChooseTextHook();
    /// Changes the title that is read, in the titles' file too. False when it could not be saved.
    bool ChangeReadTitle(const std::function<void(Lines::Title& title)>& change);
    void DrawWindowArea(const Windows::Entry& window, const QImage& picture);
    /// One step of the library (a download, text areas) opened over the game from the companion.
    void StepFromCompanion(const std::function<void()>& open);
    /// Ends such a step: the companion and the game again. False when the reading ended meanwhile.
    bool BackToCompanion();
    bool companion_step{};
    /// No reading time counted while `held`: the program's own pages stand over a game that goes on.
    void ReadingHeld(bool held);
    /// The companion's Menu rows (CompanionWindow::Actions::menu).
    [[nodiscard]] QList<CompanionWindow::Actions::Row> CompanionMenu();
    bool quitting{};           ///< The window is closing: nothing shows it again
    void StartCompanion(const Lines::Title& title);
    void ShowHiddenCompanion();
    void EndCompanion();
    /// The companion window, made once, with what it hears of every reading.
    void MakeCompanion();
    /// The companion beside the console's game playing (its Game menu's row), or put away again.
    void OpenCoreCompanion();
    /// The reading's figures as the game's statistics line counts them.
    static void CompanionFigures(CompanionWindow::Info& info);
    /// The companion's Backlog tab: the game screen's backlog list, in its ground.
    QWidget* CompanionBacklog(QWidget* parent, double text, const QColor& ground);
    /// The lookups of the line being read: a console game's own beside it, else the layer's over
    /// the game, else the strip's.
    [[nodiscard]] ReaderUi::LookupFlow* ReadingFlow();
    /// Takes the last card made in any window back out of Anki.
    void UndoLastCard();
    /// A title read by a hook or OCR has begun: its cards take the game window's picture and the
    /// computer's sound (loopback_audio.h), as a core's take the game's.
    void CardsFromWindow();
    /// The title of the game's window being read, where it is known.
    /// The window of the title that is read, found beside the window's thread; its title is empty
    /// where there is none.
    void GameWindowAside(std::function<void(const Windows::Entry& window)> done);
    bool companion_looks{}; ///< Whether a hooked program still runs is being looked at
    bool hooks_looked{};    ///< The programs are being listed for WatchHooks
    /// The layer over the read window: where the window is now, whether its line stands there.
    void PlaceOverlay();

    HomeWindow* home{};
    QPointer<Home::CrtPage> crt_page; ///< Settings › Display › CRT filter, over the pages
    QPointer<Home::CrtMenus> crt_menus;
    uint32_t popup_pad_script{}; ///< Buttons a page script holds in the editor's try-out (popup-pad)
    QPointer<Home::PopupEditor> popup_editor; ///< Settings › Popup › Popup editor, over the pages
    Home::Art::PreviewShots* crt_shots{}; ///< Screenshots for the filter's page while no game is under it
    QImage crt_game_picture; ///< The game under the page, as it stood when that was opened
    QPointer<Home::AnkiBox> anki_box; ///< Settings › Anki › Anki setup, drawn over the pages
    /// The popup's live preview on the home page's Popup settings (HomeWindow::SetPopupPreview):
    /// the reader's popup page with a sample entry, as the settings now have it.
    ReaderUi::PopupWeb* popup_preview{};
    QTimer* popup_preview_timer{};
    QRect popup_preview_place;
    QString popup_preview_shown;
    /// What the open list of styles is on, shown before it is taken.
    std::optional<PopupStyle::Choice> popup_preview_trying;
    void PlacePopupPreview(const QRect& place); ///< Empty: none shown
    void ShowPopupPreview();
    /// The popup with its sample word as the settings now have it, or in the style being tried.
    [[nodiscard]] PopupStyle::Drawn PopupSample(const std::optional<PopupStyle::Choice>& trying) const;
    /// The preview drawn a moment later, once the steps of a held key have stopped coming.
    void ShowPopupPreviewSoon();
    QTimer* popup_preview_soon{};
    GameScreen* screen{};
    QStackedWidget* pages{};
    QList<InstalledCore> installed_cores;           ///< The first core of each console found
    std::map<QString, CoreManifest> manifests;      ///< By core id
    std::map<QString, std::unique_ptr<Loaded>> loaded; ///< By file
    std::unique_ptr<Home::DictionaryShelf> dictionary_shelf; ///< Settings › Dictionaries' work
    std::unique_ptr<Home::ScriptShelf> script_shelf;         ///< Settings › Game scripts' work
    std::unique_ptr<Home::CoreShelf> core_shelf;             ///< Settings › Cores' work
    /// Held while this program runs, so that a second one leaves the cores folder's pending
    /// changes to it (core_folder.h, ApplyPending).
    std::unique_ptr<QLockFile> instance_lock;
    /// Cores that were being started when the program stopped last: not loaded again unless a
    /// game of theirs is started.
    QSet<QString> crashed_cores;
    bool starting_game{}; ///< A game is being started by the user (CoreFor from StartGame)
    Loaded* current{};
    bool game_open{}; ///< From a game's start until its screen goes; `current` outlives the game
    QTimer pads_timer;
    QElapsedTimer polled; ///< Since the controllers were last asked (PollPads)
    QTimer stats_timer; ///< SendStats every few minutes while a game is read
    std::mutex pads_mutex;
    static constexpr int MaxPorts = 8;
    reader_core_pad gamepads[MaxPorts]{}; ///< The controllers' state by port, read on the main thread
    /// SDL's controllers, in the order they came. The one last pressed is port 1's (with the
    /// keyboard and the Steam Controller), the others port 2's and on, in that order.
    std::vector<struct _SDL_GameController*> sdl_pads;
    int active_pad{-1};          ///< SDL's instance id of the controller last pressed; -1: none yet
    Home::PointerHiding pointer_hiding;
    bool pointer_reading{}; ///< Lookup mode was on when LookAtPointer last looked
    std::map<int, uint64_t> pad_input_held; ///< By instance id: its buttons and pushed axes, for "pressed"
    QSet<int> pads_pressed;      ///< Pads a press was seen from (said in the log once)
    QSet<int> pads_unmapped;     ///< Joysticks without a mapping, said in the log once each
    QSet<QString> bundled_mappings; ///< The GUIDs the bundled database maps (for the log)
    bool pads_ready{};              ///< SDL's controllers can be asked (StartControllers has ended)
    QThread* pads_thread{};         ///< Where SDL was started, on Windows
    /// The controller in use, as the controller screen names it: SDL's name, or empty.
    [[nodiscard]] QString PadInUseName() const;
    /// SDL's controllers opened as they come and closed as they go, each said in the log once.
    void OpenPads();
    /// The controller in use: the one last pressed, else the first that came; null for none.
    [[nodiscard]] struct _SDL_GameController* ActivePad() const;
    /// The Steam Controller read by this program (no SDL controller) is the one in use.
    [[nodiscard]] bool SteamInHand() const;
    /// The controller in use, whoever reads it (SDL or this program): where its letters are kept
    /// (pad_layouts), its name, and the letters it says it has (PadNames::Family).
    struct PadHeld {
        QString key, name;
        int reported;
    };
    [[nodiscard]] std::optional<PadHeld> InHand() const;
    /// What the controller in use calls its buttons (pad_names.h); the Steam Controller's
    /// when it was the last pressed.
    [[nodiscard]] Home::PadNames::Names NamesInUse() const;
    /// A title of another program's is being read (a PC game by hook or OCR, lines sent to us):
    /// that program, not Furoshiki, is the one played.
    [[nodiscard]] bool OtherProgramRead() const;
    Home::PadNames::Names pad_names = Home::PadNames::OfFamily(Home::PadNames::Xbox);
    /// What they are called over the game played: the same, or the console's marks where that is
    /// chosen (Settings, Controls). For the popup and the hints there; menus have pad_names.
    Home::PadNames::Names game_names = pad_names;
    [[nodiscard]] Home::PadNames::Names NamesOverGame(const Home::PadNames::Names& own) const;
    /// A controller's key for what is kept of it (its layout): its Bluetooth address where
    /// Windows says one ("bt-E417D85A6799"), else SDL's GUID and name, hashed.
    [[nodiscard]] QString PadKey(struct _SDL_GameController* pad) const;
    /// The key by SDL's GUID and name alone (the only key before Bluetooth addresses were read).
    [[nodiscard]] static QString PadKeyBySdl(struct _SDL_GameController* pad);
    /// A controller's name: its Bluetooth device's ("8BitDo Pro 2") where Windows says one, else SDL's.
    [[nodiscard]] QString PadName(struct _SDL_GameController* pad) const;
    /// By SDL's instance id: each pad's Bluetooth device, looked up once as it was added (Windows).
    std::map<int, Home::PadBluetooth::Found> pad_bluetooth;
    /// The layout set up for a controller (pad_names.h's family), or -1 when it has none yet.
    [[nodiscard]] static int StoredLayout(const QString& key);
    /// The layout the controller in use says it has, by SDL's type and name.
    [[nodiscard]] int ReportedLayout() const;
    /// The first-use setup over the window (pad_setup.h): which letters the controller has, then
    /// whether to map its shortcuts. `key` empty: a page script's, for pictures (nothing kept).
    void OpenPadSetup(const QString& key, const QString& name, int reported);
    QPointer<QWidget> pad_setup;
    QString pad_setup_key;
    QSet<QString> pad_setup_skipped; ///< Closed with Esc in this run: not asked again until the next
    uint32_t pad_setup_held{};       ///< The buttons held at the last look, by role
    uint32_t pad_setup_ignored{};    ///< Held as it opened: their letting go says nothing to it
    struct _SDL_GameController* port_pads[MaxPorts]{}; ///< Which of them is on each port (rumble)
    /// The Steam Controller while a game plays (Windows, without Steam: SteamPad in game mode),
    /// by SDL's button numbers and axes; read with SDL's controller in PollPads.
    uint32_t steam_buttons{};
    uint32_t steam_back{}; ///< Its back buttons that are down, by number (bit 1: the first grip)
    int steam_axes[6]{};
    bool steam_seen{};
    bool pc_pad_kept{};          ///< The popup over a PC game has the controller (PollPads)
    bool pc_was_front{};         ///< A PC game Furoshiki reads was in front at the last look
    Home::PcKeys::Player pc_keys; ///< The Steam Controller's buttons as that game's keys
    bool steam_last{}; ///< The Steam Controller (the bridge) was pressed after any of SDL's
    bool reader_installed{};
    PlaySettings play_settings;     ///< program/settings.json in Furoshiki's folder
    QList<Addon> addons;            ///< The game add-ons found when the program started
    Companions* companions{};       ///< Their companions that run
    std::map<QString, QList<OwnGame>> own_games; ///< By console: found and played
    /// The scan for games under way (FindGames): a later one, or the window's end, gives it up.
    std::shared_ptr<std::atomic<int>> scan_number{std::make_shared<std::atomic<int>>(0)};
    QHash<QString, QString> core_names; ///< The core that plays a game, by app and path, once asked
    /// The page reads the apps' files again. Any thread.
    static void RefreshLater(const QPointer<MainWindow>& window);
    std::map<QString, QList<OwnGame>> unscripted; ///< By console: found, but no script reads them
    int pad_style{};                ///< Active controller button style for page footers (pad_names.family)
    QString announce_console;       ///< The console whose games the page is told of once they are next found
    QString playing;                ///< The file of the game being played
    QString playing_chosen;         ///< The file of its library entry: another disc's where a later one is in
    QStringList playing_discs;      ///< Its discs (Discs): the one started first, then the others in order
    class GuideOverlay* guide_overlay{}; ///< The guide's next step over the game (guide_window.h)
    QPointer<Home::VnGuides> guides;     ///< VN Guide's guide of the game, where no guide service is set up
    QString guide_game, guide_entry;     ///< The game GuideEntry was asked for, and its answer
    bool guide_known{};                  ///< Its guide was opened before: Select+L1 is the guide's
    /// The controller map over the window while it is open (controller_screen.h), and the
    /// actions buttons are given in game (reader_button_action_<number>, the console's first).
    QPointer<ControllerScreen> controller_screen;
    void OpenControllerMap(bool shortcuts = false); ///< On its Shortcuts list, or its game buttons
    [[nodiscard]] Home::ControllerMap::Store ControllerStore();
    QHash<int, QString> button_actions;
    QList<Home::ControllerMap::ChordBinding> chord_actions; ///< Two buttons held together that do an action
    bool button_actions_known{};
    /// The console's buttons on the controller's (pad_button_<id>): for each of the program's
    /// roles, the role whose button presses it; -1: none does; -1 - N: the Steam Controller's back button N.
    int game_source[32]{};
    void ToggleGuide();
    void MakeGuideKeys();
    void GuideDone();
    void GuideBack();
    /// The VNDB entry of `id`, by default the game being played, where VN Guide has a guide for it;
    /// empty: it has none, or a guide service is set up.
    [[nodiscard]] QString GuideEntry(const QString& id = {});
    [[nodiscard]] bool HasGuide(); ///< A guide service, or VN Guide's guide
    /// Opens VN Guide's guide of `entry`.
    Home::VnGuides& OpenGuide(const QString& entry);
    void OpenGuideMenu();
    void OpenGuideSteps();
    /// Asks for the route; then shows its step, or all of its `steps`.
    void OpenGuideRoutes(bool steps = false);
    QPointer<Home::GuideList> guide_list; ///< Every step of the guide, while it is up (game_picker then)
    QPointer<QObject> guide_menu; ///< The guide's menu while it is up, made again as the guide comes in
    QString playing_id;             ///< Its ID, once known (identify, or the core's game_loaded)
    QString console_folder;         ///< program/consoles/<key> of the running core
    int state_slot{1};
    // Resume reading: saves the game state on quit into a dedicated slot beyond the ten
    // user-facing picker slots, and offers to load it on the next launch.
    static constexpr int ResumeSlot = 99;
    QString script_note;            ///< Why the game starting now plays without its script, said once it runs
    bool resume_pending{false};     ///< The game just started may go on from its resume state
    bool resume_skip{false};        ///< This start is from the beginning: nothing loaded
    QString playing_app;            ///< The app Play was asked for, to start the game again
    std::function<void(bool)> resume_saved; ///< Waiting for the resume state's state_done
    [[nodiscard]] bool ResumeOn() const;
    [[nodiscard]] QString ResumeNote() const;
    /// Where the running game keeps its own saves, as its core says.
    [[nodiscard]] std::vector<Saves::SaveSpot> SaveSpots() const;
    /// Saves the resume state and waits for the core's answer, `wait_ms` at most. False with
    /// `resume_why` set when it was not written; the state and note of the time before then stay.
    bool SaveResume(int wait_ms = 3000);
    QString resume_why;       ///< Why the last SaveResume kept nothing
    bool resume_kept{false};  ///< The resume state is written already: the next stop only notes it
    /// "Save state and quit": saves first and calls `quit` only once the state is written. When
    /// it is not, the game stays open and the player chooses to try again, quit without or go on.
    void QuitKeepingPlace(std::function<void()> quit);
    /// In an edition: SIGUSR1 ends the running game (or the program the library started), SIGTERM
    /// quits, both as from the menus. Answered on the window's thread (PollPads).
    void ListenForSignals();
    void AnswerSignals();
    /// The running game is another program's window (READER_CORE_HAS_OWN_WINDOW).
    [[nodiscard]] bool OwnWindowGame() const;
    /// This window again, after such a game.
    void BackFromOwnWindow();
    /// Adds the time since the game started to its play time (edition.h), once.
    void NotePlayEnd();
    qint64 play_started{}; ///< When the running game started (ms), 0: none, or counted already
    GameLists game_lists;  ///< The front end's lists of the game folders, where the edition uses them
    /// A slot's picture is grabbed into a file beside the old one and takes its place only once
    /// the state it belongs to is written (PictureDone).
    void GrabStatePicture(int slot, int size);
    void PictureDone(int slot, bool saved);
    QHash<int, QList<std::shared_ptr<Home::StatePictureFile>>> staged_pictures; ///< By slot, oldest request first
    quint64 picture_request{0};
    QString window_core; ///< The core that last drew in the game's window, by its key
    /// Renames a game's states written under its file name alone to the names with its ID, when
    /// no other game of the console has a file of that name.
    void AdoptOldStates(const QString& key, const QString& id, const QString& path);
    /// The file of the disc that is in: `playing`, or another disc of the game.
    [[nodiscard]] QString PlayingDisc() const;
    void LoadResume();
    /// Whether the player is asked: on quitting, whether the place is kept; on starting, whether
    /// the game goes on from it.
    [[nodiscard]] bool ResumeAsks() const;
    /// When the resume state that this game can go on from was saved (ms), or 0: none it can.
    [[nodiscard]] qint64 ResumeReady() const;
    /// Says why the game's script was passed over, once a game is under way.
    void OfferScriptNote();
    void OfferResume();
    int say_pad_button{7};       ///< SayButton for the reading start in use (7: SDL's left stick, the usual one)
    bool resume_declined{false}; ///< The next stop keeps no place: "Quit without saving"
    bool quit_answered{false};   ///< The question on closing the window has been answered
    void StopGame();
    void StartOver();
    void ReleasePcFaceClick();
    int pointer_screen{-1};         ///< The game's screen the pointer was last on
    Home::PcFaceClick pc_face_click; ///< Face buttons as left mouse clicks on PC engine cores
    QList<PlayConsole> consoles;    ///< What each core here says of its console
    std::map<QString, QString> system_folders; ///< By console: the system folder its core was given
    /// Returns required system files (BIOS, keys) for a console and whether they are present.
    [[nodiscard]] HomeWindow::ConsoleSetup SetupOf(const QString& key) const;
    /// Anki's decks, or `make` made there, asked on a thread of its own; `then` runs here.
    void AskAnkiDecks(const QString& make, std::function<void(const QStringList& decks, const QString& problem)> then);
    /// The page's list of each console's games (for a game's own settings).
    void ShowConsoleGames(const QString& key);
    /// The sound of a core that has no output of its own (main_window.cpp, SoundOut).
    void PlaySound(const int16_t* samples, size_t frames, uint32_t rate);
    class SoundOut* sound{};
    /// The sound output's own thread: the sound card is fed there, never held up by the window
    /// (drawing, the reader's layer, the popup page), which was the clicks in a core's sound.
    QThread sound_thread;
    QAudioSink* sink{}; ///< On sound_thread
    std::atomic<uint32_t> sink_rate{};
    bool fast_forward{}; ///< The running game as fast as it goes (the Game menu's Fast forward)
};

} // namespace Home
