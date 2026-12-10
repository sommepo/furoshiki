// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Add Game setup wizard (docs/furoshiki-3.md, section 8). Opened from the shelf or Settings,
// presenting side-by-side entry doors in the order of the shelf's read-by marks: A for games a
// Furoshiki script reads (a folder of games, one game file, or a supported PC game: a PC core's,
// or on dev builds one with a built-in Furoshiki game module, ../pc/), B for a text hook (a game
// window, or a console game without a script), C for OCR (the same two), D for an external
// texthooker (WebSocket or clipboard). Each door steps through its
// configuration (such as window selection, OCR area selection with live test reads, or hooking)
// and title naming matched against known title records before adding the game to the shelf.
// Supports both gamepad and pointer navigation; a keyboard is only needed for custom names or
// manual helper addresses.
// Part of home_window.cpp, included after shelf_page.inc inside namespace Home.

struct HomeWindow::Wizard {
    enum Step { Doors, Console, Hook, Helper, Window, Area, Name, Script, Program, Thread, Match, Way, Game, CoreHook, Module, Furoshiki, Kind, Found };
    Step step{Doors};
    /// The way in use: 0 a Furoshiki script, 1 a game window (hooked, or read by OCR when
    /// `ocr_door`), 2 a texthooker. Set when a door is taken; `shown` is the door chosen on the
    /// first step (A to D, in the order of the shelf's marks).
    int door{};
    int shown{};
    bool ocr_door{};
    // Door A's folder, added while its games are looked at (Found): taken back unless kept.
    QString found_folder, found_console;
    bool found_new{};       ///< The folder was not one of the console's folders before
    QSet<QString> found_before; ///< The library's games in it before it was added
    bool helper_only{}; ///< True when opened directly from Settings to configure the OCR helper
    /// First-run welcome flow state (welcome_page.inc): active step and whether to open Add Game
    /// after finishing.
    bool welcome{};
    int welcome_step{};
    bool welcome_add{};
    bool welcome_dict_started{};
    bool service{};     ///< True when configuring a remote OCR service rather than the local helper
    /// True when selecting an OCR area for a running emulator core (AskCoreArea), keeping its
    /// captured frame and returning to the game on accept or cancel.
    bool core{};
    std::function<void(bool, const QList<Lines::Box>&)> core_done;
    int row{};
    // OCR helper/service settings and last connection test result.
    Lines::Helper helper;
    int field{};
    QString helper_said;
    bool helper_ok{}, helper_asking{}, helper_then_on{};
    bool helper_seen{}; ///< True if the OCR helper step was visited in this flow (affects step count)
    bool helper_failed{}; ///< True after a connection test fails, exposing advanced fields
    /// Returns true when the source and token fields should be shown: always for a remote OCR
    /// service, and for the local helper only if already configured or after a failed test.
    [[nodiscard]] bool MoreFields() const {
        if (service) {
            return true;
        }
        const QString source = helper.source.trimmed();
        return !helper.token.trimmed().isEmpty() || (!source.isEmpty() && source != QStringLiteral("furoshiki")) || helper_failed;
    }
    // External texthooker WebSocket address (Door C).
    QString address;
    // Discovered local windows and their thumbnails (Door B).
    QList<Windows::Entry> windows;
    QList<QImage> thumbs;
    QList<Hooks::Program> window_programs; ///< Matching process per window (empty entry means OCR only)
    qint64 listed_at{-100000};
    Windows::Entry window;
    Hooks::Program game; ///< Process owning the selected window, used for hooking
    bool by_ocr{};       ///< True if the selected window uses OCR instead of a text hook
    // Selected window frame and OCR capture regions.
    QImage picture;
    qint64 pictured_at{-100000};
    /// OCR capture boxes: index 0 is the main dialogue box; additional boxes are read automatically
    /// or only on request. `box` is the currently selected box index.
    QList<Lines::Box> boxes{{QRectF(0.08, 0.66, 0.84, 0.28), false}};
    int box{};
    QRectF& Rect() {
        return boxes[std::clamp(box, 0, static_cast<int>(boxes.size()) - 1)].rect;
    }
    bool sizing{};
    QRectF picture_box; ///< Rendered bounds of the captured image on screen
    bool drawing{};
    QPointF draw_from;
    QString read;
    bool read_ok{}, read_waiting{}, read_stale{true};
    qint64 area_at{};
    qint64 read_at{}; ///< Timestamp of the last OCR test request
    // Title naming step state.
    QString name;
    QString typed; ///< Raw typed text used to filter known title records
    int suggestion{-1};
    OcrClient client;
    // Text-hook sub-flow state (wizard_hooks.inc).
    std::shared_ptr<HookSteps> hook;
    // Emulator core hook sub-flow state (wizard_core_hooks.inc).
    std::shared_ptr<CoreHookSteps> core_hook;
    // Running processes polled once per second for Door D game modules.
    QList<Hooks::Program> running;
    qint64 running_at{-100000};
};

namespace {

struct NamedRecord {
    QString key, title, english;
};

/// Loads and caches all known title records sorted by display name.
const QList<NamedRecord>& AllRecords() {
    static QList<NamedRecord> all;
    static bool read = false;
    if (!read) {
        read = true;
        const QDir folder(QStringLiteral(":/titles"));
        for (const QString& file : folder.entryList({QStringLiteral("*.json")}, QDir::Files)) {
            QFile data(folder.filePath(file));
            if (data.open(QIODevice::ReadOnly)) {
                const QJsonObject record = QJsonDocument::fromJson(data.readAll()).object();
                all.append({QFileInfo(file).completeBaseName(), record.value(QStringLiteral("title")).toString(),
                            record.value(QStringLiteral("english")).toString()});
            }
        }
        std::sort(all.begin(), all.end(), [](const NamedRecord& a, const NamedRecord& b) {
            return (a.english.isEmpty() ? a.title : a.english).compare(b.english.isEmpty() ? b.title : b.english, Qt::CaseInsensitive) < 0;
        });
    }
    return all;
}

/// Returns title records matching `typed` by English or Japanese name (all if empty).
QList<NamedRecord> RecordsLike(const QString& typed) {
    const QString want = typed.trimmed();
    QList<NamedRecord> found;
    for (const NamedRecord& record : AllRecords()) {
        if (want.isEmpty() || record.english.contains(want, Qt::CaseInsensitive) || record.title.contains(want, Qt::CaseInsensitive)) {
            found.append(record);
        }
    }
    return found;
}

const char* const DoorLetters[] = {"A", "B", "C", "D"};
const char* const DoorNames[] = {"FUROSHIKI SCRIPT", "TEXT HOOK", "OCR", "TEXTHOOKER"};
constexpr int DoorCount = 4;

/// One file or folder path written the same way however it was given (separators, a trailing
/// slash; case on Windows), so one can be found inside another.
QString CleanPath(const QString& path) {
    QString clean = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
    clean = clean.toLower();
#endif
    return clean;
}

/// True when `path` is `folder` or inside it.
bool PathUnder(const QString& path, const QString& folder) {
    const QString file = CleanPath(path), in = CleanPath(folder);
    return !file.isEmpty() && !in.isEmpty() && (file == in || file.startsWith(in + QLatin1Char('/')));
}

#ifndef HOME_PUBLIC

/// Entry for a PC game with a built-in Furoshiki module in Door D, combining the module
/// metadata with its matching title record (../pc/AGENTS.md).
struct ModuleGame {
    Hooks::Agent::Script script;
    QString record;  ///< Title record key, if present
    QString name;    ///< Display title: title record, then module @title, then @name
    QString english; ///< English title from the title record
    QString vndb;
};

QList<ModuleGame> ModuleGames() {
    QList<ModuleGame> games;
    for (const Hooks::Agent::Script& script : Hooks::Agent::Modules()) {
        ModuleGame game{script, {}, {}, {}, {}};
        const QString slug = script.file.mid(Hooks::Agent::ModulePrefix.size());
        for (const NamedRecord& record : AllRecords()) {
            if (record.key == slug) {
                game.record = slug;
                game.name = record.title;
                game.english = record.english;
                game.vndb = RecordOf(Lines::GameId(QString(), slug)).vndb;
            }
        }
        if (game.name.isEmpty()) {
            game.name = script.title.isEmpty() ? script.name : script.title;
        }
        games.append(game);
    }
    std::sort(games.begin(), games.end(), [](const ModuleGame& a, const ModuleGame& b) {
        return (a.english.isEmpty() ? a.name : a.english).compare(b.english.isEmpty() ? b.name : b.english, Qt::CaseInsensitive) < 0;
    });
    return games;
}
#endif

constexpr double WizardTop = 196;     // Top offset below the step heading
constexpr double WizardSide = 850;    // Left edge of the right-hand summary and action column
constexpr int WindowColumns = 4, WindowRows = 2;

/// Draws a single-line text input field with placeholder text, an active caret, and an underline.
template <class LookT> void Field(QPainter& p, const LookT& l, const QFont& face, double x, double baseline, double width, const QString& text,
           const QString& otherwise, bool on) {
    const QFontMetricsF metrics(face);
    const QString shown = metrics.elidedText(text, Qt::ElideLeft, width - 12);
    double at = x;
    if (text.isEmpty()) {
        Put(p, face, x, baseline, metrics.elidedText(otherwise, Qt::ElideRight, width - 12), Faded(l.muted, 0.7));
    } else {
        at += Put(p, face, x, baseline, shown, l.ink);
    }
    if (on) {
        p.fillRect(QRectF(at + 3, baseline - metrics.capHeight() - 3, 2, metrics.capHeight() + 7), l.accent);
    }
    p.fillRect(QRectF(x, baseline + metrics.descent() + 5, width, 1), on ? l.ink : l.rule);
}

/// Draws word-wrapped text inside `box` and returns the rendered height.
double Wrapped(QPainter& p, const QFont& face, const QRectF& box, const QString& text, const QColor& colour) {
    p.setFont(face);
    p.setPen(colour);
    QRectF used;
    p.drawText(box, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, text, &used);
    return used.height();
}

} // namespace

void HomeWindow::OpenWizard(int only) {
    const bool helper_only = only != 0;
    auto made = std::make_shared<Wizard>();
    const Lines::Sources sources = Lines::Load(SharedFolder());
    made->helper = sources.ocr;
    // Select remote OCR service or local helper based on the caller argument or active OCR setting.
    made->service = only == 2 || (only == 0 && OcrWhere(made->helper) == Lines::OcrOnService);
    if (made->helper.address.isEmpty() && !made->service) {
        // Auto-configure a locally installed OCR helper (ocr_helper.h) from its metadata file
        // so its address, source, and token do not need manual entry.
        if (const LocalHelper local = FindLocalHelper(QCoreApplication::applicationDirPath()); local.Valid()) {
            made->helper = SettingOf(local);
            Lines::Sources with = sources;
            with.ocr = made->helper;
            if (Lines::Save(SharedFolder(), with)) {
                Changed();
                Say(QStringLiteral("Using the OCR helper in %1").arg(QDir::toNativeSeparators(local.folder)));
            }
        }
    }
    made->address = sources.address;
    made->helper_only = helper_only;
    made->step = helper_only ? Wizard::Helper : Wizard::Doors;
    made->door = helper_only ? 1 : 0;
    made->client.Set(OcrInUse(made->helper));
    Wizard* w = made.get();
    connect(&w->client, &OcrClient::Answered, this, [this, w](bool ok, const QString& what) {
        if (wizard.get() != w) {
            return;
        }
        w->helper_asking = false;
        w->helper_ok = ok;
        // Only mark the helper as failed if a configured endpoint failed to respond.
        w->helper_failed = w->helper_failed || (!ok && w->client.Configured());
        w->helper_said = ok ? QStringLiteral("CONNECTED · %1").arg(Capitals(what)) : w->client.Configured() ? Capitals(w->client.Said()) : QString();
        if (w->step == Wizard::Helper && ok && w->helper_then_on) {
            sounds.Play(Sound::Select);
            if (w->helper_only) {
                CloseWizard();
                Say(QStringLiteral("Connected to %1 at %2").arg(w->service ? QStringLiteral("the OCR service") : QStringLiteral("the OCR helper"), w->client.Helper().address));
                return;
            }
            WizardGo(w->window.title.isEmpty() ? Wizard::Window : Wizard::Area);
        }
        w->helper_then_on = false;
        update();
    });
    connect(&w->client, &OcrClient::Chosen, this, [this, w](bool ok, const QString& what) {
        if (wizard.get() == w && !ok) {
            w->read_ok = false;
            w->read_waiting = false;
            w->read = what;
            update();
        }
    });
    connect(&w->client, &OcrClient::Tested, this, [this, w](bool ok, const QString& text) {
        if (wizard.get() == w) {
            w->read_waiting = false;
            w->read_ok = ok;
            w->read = text;
            update();
        }
    });
    own_picture = grab().toImage();
    wizard = made;
    wizard_on = true;
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::AskCoreArea(const QString& title, const QImage& picture, const QList<Lines::Box>& boxes,
                             std::function<void(bool, const QList<Lines::Box>&)> done) {
    if (!shelf_on) {
        SetShelf(true, false);
    }
    OpenWizard();
    Wizard& w = *wizard;
    w.core = true;
    w.core_done = std::move(done);
    w.by_ocr = true;
    w.window.title = title;
    if (!boxes.isEmpty() && boxes.first().rect.isValid()) {
        w.boxes = boxes;
        w.boxes[0].ask = false;
    }
    // Prompt for OCR helper configuration first if no OCR endpoint is configured yet.
    WizardGo(w.client.Configured() ? Wizard::Area : Wizard::Helper);
    w.picture = picture;
}

void HomeWindow::CloseWizard() {
    if (!wizard_on) {
        return;
    }
    wizard_on = false;
    if (wizard && wizard->core && wizard->core_done) {
        // Canceled without confirming an OCR area; notify the core callback.
        const auto done = std::move(wizard->core_done);
        wizard->core_done = nullptr;
        done(false, {});
    }
    if (wizard) {
        wizard->client.Unfollow();
    }
    HookClose();
    setCursor(Qt::ArrowCursor);
    update();
}

void HomeWindow::WizardGo(int to) {
    Wizard& w = *wizard;
    const qint64 now = clock.elapsed();
    w.step = static_cast<Wizard::Step>(to);
    switch (w.step) {
    case Wizard::Window:
        w.listed_at = -100000;
        w.helper_asking = true;
        w.client.Set(OcrInUse(w.helper));
        w.client.Ask();
        break;
    case Wizard::Area:
        if (!w.core) {
            w.picture = Windows::Grab(w.window);
        }
        w.pictured_at = -100000;
        w.read.clear();
        w.read_ok = false;
        w.read_waiting = false;
        w.read_stale = true;
        w.area_at = now;
        w.client.Choose(); // register this device as the active OCR image source
        break;
    case Wizard::Name:
        if (w.name.isEmpty() && w.door == 1) {
            w.name = w.window.title;
        }
        w.typed = w.name;
        w.suggestion = -1;
        break;
    case Wizard::Module:
        w.row = 0;
        w.running_at = -100000;
        break;
    case Wizard::Helper:
        w.helper_seen = true;
        w.field = (w.service ? w.helper.service_address : w.helper.address).isEmpty() || !w.MoreFields() ? 0 : (w.service ? w.helper.service_token : w.helper.token).isEmpty() ? 2 : 0;
        break;
    default:
        w.row = 0;
        break;
    }
    update();
}

void HomeWindow::WizardStep() {
    if (!wizard_on || !wizard) {
        return;
    }
    Wizard& w = *wizard;
    const qint64 now = clock.elapsed();
    if (w.step == Wizard::Window && now - w.listed_at > 800) {
        // Periodically refresh the open window list and thumbnails.
        w.listed_at = now;
        const QString chosen = w.row < w.windows.size() ? w.windows[w.row].title : QString();
        w.windows = Windows::List();
        // Map each window to its owning process for hooking, and append hookable processes
        // whose windows could not be captured (e.g., on another desktop or in tests).
        const QList<Hooks::Program> programs = Hooks::Programs();
        w.window_programs.clear();
        for (const Windows::Entry& window : w.windows) {
            w.window_programs.append(Hooks::ProgramOfWindow(programs, window.handle, window.title));
        }
        for (const Hooks::Program& program : programs) {
            const bool shown = std::any_of(w.window_programs.begin(), w.window_programs.end(), [&](const Hooks::Program& one) { return one.pid == program.pid && !one.name.isEmpty(); });
            if (!program.window.isEmpty() && !shown) {
                w.windows.append({program.window, 0, QString()});
                w.window_programs.append(program);
            }
        }
        w.thumbs.clear();
        for (int i = 0; i < w.windows.size(); ++i) {
            const QImage picture = w.windows[i].handle == 0 && w.windows[i].file.isEmpty() ? QImage() : Windows::Grab(w.windows[i]);
            w.thumbs.append(picture.isNull() ? picture : picture.scaled(640, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            if (!chosen.isEmpty() && w.windows[i].title == chosen) {
                w.row = i;
            }
        }
        w.row = std::clamp(w.row, 0, std::max(0, static_cast<int>(w.windows.size()) - 1));
        update();
    }
    if (w.step == Wizard::Module && now - w.running_at > 1000) {
        // Poll running processes to show which module games are currently active.
        w.running_at = now;
        w.running = Hooks::Programs();
        update();
    }
    if (w.step == Wizard::Area && w.core) {
        // The emulator is paused behind the wizard; resend its captured frame periodically
        // so the OCR helper stays synced with it.
        if (now - w.pictured_at > (w.client.Taken() == 0 ? 250 : 1500)) {
            w.pictured_at = now;
            w.client.Push(w.picture);
            update();
        }
    } else if (w.step == Wizard::Area) {
        if (now - w.pictured_at > 250) {
            // Capture and upload window frames at 4 fps, matching live OCR playback.
            w.pictured_at = now;
            const Windows::Entry still = Windows::Find(w.window.title, w.window.handle);
            const QImage picture = still.title.isEmpty() ? QImage() : Windows::Grab(still);
            if (!picture.isNull()) {
                w.picture = picture;
                w.client.Push(picture);
                update();
            }
        }
        // Re-run OCR every two seconds so the preview reflects live text changes in the game.
        if (!w.read_waiting && now - w.read_at > 2000) {
            w.read_stale = true;
        }
    }
    if (w.step == Wizard::Area) {
        if (w.read_stale && !w.read_waiting && !w.drawing && now - w.area_at > 600 && w.client.Taken() > 0) {
            w.read_stale = false;
            w.read_waiting = true;
            w.read_at = now;
            w.client.Test(w.Rect());
            update();
        }
    }
    HookStep();
}

bool HomeWindow::WizardText(int key, const QString& text) {
    if (!wizard_on || !wizard) {
        return false;
    }
    Wizard& w = *wizard;
    if (HookStepOn()) {
        return HookText(key, text);
    }
    QString* into = nullptr;
    if (w.step == Wizard::Name) {
        into = &w.typed;
    } else if (w.step == Wizard::Helper) {
        into = w.service ? (w.field == 0 ? &w.helper.service_address : w.field == 1 ? &w.helper.service_source : &w.helper.service_token)
                         : (w.field == 0 ? &w.helper.address : w.field == 1 ? &w.helper.source : &w.helper.token);
    }
    if (into == nullptr) {
        return false;
    }
    if (key == Qt::Key_Backspace) {
        if (w.step == Wizard::Name && w.suggestion >= 0) {
            w.typed = w.name; // convert the selected suggestion into editable text
        }
        into->chop(1);
    } else if (!text.isEmpty() && text.at(0).isPrint() && key != Qt::Key_Return && key != Qt::Key_Enter && key != Qt::Key_Tab) {
        if (w.step == Wizard::Name && w.suggestion >= 0) {
            w.typed = w.name;
        }
        // Strip line breaks from pasted addresses or tokens.
        into->append(QString(text).remove(QLatin1Char('\n')).remove(QLatin1Char('\r')));
    } else {
        return false;
    }
    if (w.step == Wizard::Name) {
        w.name = w.typed;
        w.suggestion = -1;
    }
    if (w.step == Wizard::Helper) {
        w.helper_said.clear();
        w.helper_ok = false;
    }
    update();
    return true;
}

void HomeWindow::WizardAccept() {
    Wizard& w = *wizard;
    if (w.welcome) {
        WelcomeAccept();
        return;
    }
    if (HookStepOn()) {
        HookAccept();
        return;
    }
    if (CoreHookStepOn()) {
        CoreHookAccept();
        return;
    }
    switch (w.step) {
    case Wizard::Doors:
        // The door shown (A to D) and the way it takes: a script, a window (hook or OCR), a texthooker.
        w.door = w.shown == 0 ? 0 : w.shown == 3 ? 2 : 1;
        w.ocr_door = w.shown == 2;
        if (w.shown == 0) {
            if (consoles.isEmpty()) {
                sounds.Play(Sound::Refuse);
                Say(QStringLiteral("No emulators are installed. Unzip Furoshiki again with its cores folder"));
                return;
            }
            WizardGo(Wizard::Furoshiki);
        } else if (w.shown == 3) {
            HookOpen();
            HookGo(Wizard::Hook);
        } else {
            WizardGo(Wizard::Kind);
        }
        sounds.Play(Sound::Select);
        return;
    case Wizard::Furoshiki: {
        const QList<PcGame> pc = PcGames();
        if (w.row == 0) {
            WizardFolder(QStringLiteral("all"), QString());
        } else if (w.row == 1) {
            if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
                Say(QStringLiteral("Couldn't open the file chooser: there is no display"));
                return;
            }
            const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Choose game file"));
            if (path.isEmpty()) {
                return;
            }
            Home::PutBack(SharedFolder(), path); // a game removed from the library, added again
            if (game_player && game_player(path)) {
                sounds.Play(Sound::Select);
                CloseWizard();
                SetPages(false);
            } else {
                sounds.Play(Sound::Refuse);
            }
        } else if (const int at = w.row - 2; at < pc.size()) {
            if (pc[at].module >= 0) {
#ifndef HOME_PUBLIC
                WizardModule(pc[at].module);
#endif
            } else {
                WizardFolder(pc[at].console, pc[at].name);
            }
        }
        return;
    }
    case Wizard::Kind:
        // A game window, or a console game in an emulator; hooked (door B) or read by OCR (door C).
        sounds.Play(Sound::Select);
        if (w.row == 0) {
            w.window = {};
            w.game = {};
            WizardGo(Wizard::Window);
        } else if (w.ocr_door) {
            WizardGo(Wizard::Game);
        } else {
            WizardGo(Wizard::Console);
        }
        return;
    case Wizard::Found: {
        // The chosen row: a game without a script is read by OCR; otherwise the folder is kept.
        int row = 0;
        for (const Game& game : library.games) {
            row += PathUnder(game.path, w.found_folder) ? 1 : 0;
        }
        if (w.row >= row) {
            int at = row;
            for (const UnreadGame& game : unread_games) {
                if (!PathUnder(game.path, w.found_folder)) {
                    continue;
                }
                if (at++ == w.row) {
                    WizardFoundDone(true);
                    if (core_ocr_adder && core_ocr_adder(game.console, game.path)) {
                        sounds.Play(Sound::Select);
                    }
                    return;
                }
            }
        }
        sounds.Play(Sound::Select);
        WizardFoundDone(true);
        return;
    }
    case Wizard::Console: {
        if (w.door == 1) {
            CoreHookOpen(); // door B: the console's games without a script, by text hook
            return;
        }
        // Reuse the Consoles page folder picker to add a game folder for the selected console.
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
            Say(QStringLiteral("Couldn't open the folder chooser: there is no display"));
            return;
        }
        console_layer = std::clamp(w.row, 0, static_cast<int>(consoles.size()) - 1) + 1;
        console_game = 0;
        const QString console = LayerConsole();
        const int before = play != nullptr ? static_cast<int>(play->Folders(console).size()) : 0;
        ConsoleHeadAction(2, false);
        if (play != nullptr && play->Folders(console).size() > before) {
            const QString name = ConsoleFull(console, consoles[console_layer - 1].name);
            CloseWizard();
            SetPages(false);
            Say(QStringLiteral("Looking for %1 games in %2…").arg(name, QDir::toNativeSeparators(play->Folders(console).last())));
        }
        return;
    }
    case Wizard::Way:
        sounds.Play(Sound::Select);
        WizardGo(w.row == 1 ? Wizard::Game : Wizard::Console);
        return;
    case Wizard::Game: {
        // Add a single console game for OCR playback via file picker or from the list of
        // discovered games without a script; its text area is configured after launch.
        QString console, path;
        if (w.row == 0) {
            if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
                Say(QStringLiteral("Couldn't open the file chooser: there is no display"));
                return;
            }
            path = QFileDialog::getOpenFileName(this, QStringLiteral("Choose game file"));
        } else if (w.row - 1 < unread_games.size()) {
            console = unread_games[w.row - 1].console;
            path = unread_games[w.row - 1].path;
        }
        if (path.isEmpty()) {
            return;
        }
        Home::PutBack(SharedFolder(), path); // a game removed from the library, added again
        if (core_ocr_adder && core_ocr_adder(console, path)) {
            sounds.Play(Sound::Select);
            CloseWizard();
            SetPages(false);
        } else {
            sounds.Play(Sound::Refuse);
        }
        return;
    }
    case Wizard::Helper: {
        if (w.service) {
            // Validate and save remote OCR service settings (blank address uses the built-in default).
            const QString typed = w.helper.service_address.trimmed();
            const QString address = Lines::CleanHelperAddress(typed);
            if (address.isEmpty() && (!typed.isEmpty() || KnownOcrService().isEmpty())) {
                sounds.Play(Sound::Refuse);
                w.helper_said = QStringLiteral("ENTER AN ADDRESS SUCH AS http://127.0.0.1:8794");
                w.field = 0;
                update();
                return;
            }
            w.helper.service_address = address;
            w.helper.service_source = w.helper.service_source.trimmed().isEmpty() ? QStringLiteral("furoshiki") : w.helper.service_source.trimmed();
            w.helper.service_token = w.helper.service_token.trimmed();
            w.helper.where = Lines::OcrOnService; // activate the remote OCR service
            Lines::Sources sources = Lines::Load(SharedFolder());
            sources.ocr = w.helper;
            if (!Lines::Save(SharedFolder(), sources)) {
                sounds.Play(Sound::Refuse);
                Say(QStringLiteral("Couldn't save the OCR service's settings. Check that Furoshiki's data folder can be written"));
                return;
            }
            w.client.Set(OcrInUse(w.helper));
            w.helper_asking = true;
            w.helper_then_on = true;
            w.helper_said.clear();
            w.client.Ask();
            Changed();
            return;
        }
        const QString address = Lines::CleanHelperAddress(w.helper.address);
        if (address.isEmpty()) {
            sounds.Play(Sound::Refuse);
            w.helper_said = QStringLiteral("ENTER AN ADDRESS SUCH AS http://127.0.0.1:8794");
            w.field = 0;
            update();
            return;
        }
        // Clear the managed helper path if the address was changed away from the local installation.
        if (!w.helper.program.isEmpty() && Refreshed(w.helper).address != address) {
            w.helper.program.clear();
        }
        w.helper.address = address;
        w.helper.source = w.helper.source.trimmed().isEmpty() ? QStringLiteral("furoshiki") : w.helper.source.trimmed();
        w.helper.token = w.helper.token.trimmed();
        if (!w.helper.where.isEmpty() || OcrWhere(w.helper) != Lines::OcrOnComputer) {
            w.helper.where = Lines::OcrOnComputer; // activate the local OCR helper
        }
        Lines::Sources sources = Lines::Load(SharedFolder());
        sources.ocr = w.helper;
        if (!Lines::Save(SharedFolder(), sources)) {
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("Couldn't save the OCR helper's settings. Check that Furoshiki's data folder can be written"));
            return;
        }
        w.client.Set(OcrInUse(w.helper));
        w.helper_asking = true;
        w.helper_then_on = true;
        w.helper_said.clear();
        w.client.Ask();
        Changed();
        return;
    }
    case Wizard::Window:
        if (w.row >= w.windows.size()) {
            sounds.Play(Sound::Refuse);
            return;
        }
        w.window = w.windows[w.row];
        w.game = w.window_programs.value(w.row);
        sounds.Play(Sound::Select);
        // Door C reads it by OCR; door B hooks it where its program is known, else OCR.
        if (w.ocr_door || w.game.name.isEmpty()) {
            WizardOcr();
        } else {
            HookMatch();
        }
        return;
    case Wizard::Area:
        if (!w.read_ok) {
            sounds.Play(Sound::Refuse);
            Say(w.read_waiting || w.read.isEmpty() ? QStringLiteral("Still reading the text area. Try again in a moment")
                                                   : QStringLiteral("Couldn't read the text area: %1").arg(w.read));
            return;
        }
        sounds.Play(Sound::Select);
        if (w.core) {
            // Core games already have a title; pass the confirmed OCR boxes back and resume.
            const auto done = std::move(w.core_done);
            w.core_done = nullptr;
            const QList<Lines::Box> boxes = w.boxes;
            CloseWizard();
            if (done) {
                done(true, boxes);
            }
            return;
        }
        WizardGo(Wizard::Name);
        return;
#ifndef HOME_PUBLIC
    case Wizard::Module:
        WizardModule(w.row);
        return;
#endif
    case Wizard::Name: {
        const QString name = w.name.trimmed();
        if (name.isEmpty()) {
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("Enter a name first"));
            return;
        }
        const QString id = w.door == 1 && w.by_ocr ? AddWindowTitle(name, w.window.title, w.boxes[0].rect, w.picture, w.boxes.mid(1))
                                                   : HookTitle(name);
        if (!id.isEmpty()) {
            shelf_want = id;
            shelf_section = 0;
            shelf_stale = true;
            shelf_stage = shelf_log = false;
            CloseWizard();
            SetPages(false);
        }
        return;
    }
    default:
        return; // text-hook steps are handled in wizard_hooks.inc
    }
}

void HomeWindow::WizardBack() {
    Wizard& w = *wizard;
    if (w.welcome) {
        CloseWizard(); // exit the welcome flow and return to the library
        return;
    }
    if (CoreHookStepOn()) {
        CoreHookKey(Qt::Key_Escape);
        return;
    }
    if (HookStepOn() || (w.step == Wizard::Name && (w.door == 2 || (w.door == 1 && !w.by_ocr)))) {
        HookBack();
        return;
    }
    sounds.Play(Sound::Back);
    switch (w.step) {
    case Wizard::Doors:
        CloseWizard();
        return;
    case Wizard::Helper:
        if (w.helper_only || w.core) {
            CloseWizard();
            return;
        }
        if (!w.window.title.isEmpty()) {
            // Return to the step where OCR was selected (Match or Window).
            if (w.game.name.isEmpty()) {
                WizardGo(Wizard::Window);
            } else {
                HookMatch();
            }
            return;
        }
        [[fallthrough]];
    case Wizard::Console:
    case Wizard::Game:
    case Wizard::Window:
        w.row = w.step == Wizard::Window ? 0 : 1;
        w.step = Wizard::Kind;
        break;
    case Wizard::Found:
        WizardFoundDone(false);
        return;
    case Wizard::Way:
    case Wizard::Kind:
    case Wizard::Furoshiki:
        w.step = Wizard::Doors;
        break;
    case Wizard::Module:
        w.row = 0;
        w.step = Wizard::Furoshiki;
        break;
    case Wizard::Area:
        if (w.core) {
            CloseWizard();
            return;
        }
        if (w.game.name.isEmpty()) {
            WizardGo(Wizard::Window);
        } else {
            HookMatch();
        }
        return;
    case Wizard::Name:
        if (w.door == 1) {
            w.step = Wizard::Area;
            w.read_stale = true;
            w.area_at = clock.elapsed();
        }
        break;
    default:
        break;
    }
    update();
}

void HomeWindow::WizardChooseWindow(const QString& words) {
    if (!wizard_on || !wizard) {
        return;
    }
    for (int i = 0; i < wizard->windows.size(); ++i) {
        if (wizard->windows[i].title.contains(words)) {
            wizard->row = i;
            update();
            return;
        }
    }
}

void HomeWindow::WizardOcr() {
    Wizard& w = *wizard;
    w.by_ocr = true;
    HookClose();
    WizardGo(w.client.Configured() ? Wizard::Area : Wizard::Helper);
}

#ifndef HOME_PUBLIC
void HomeWindow::WizardModule(int index) {
    const QList<ModuleGame> games = ModuleGames();
    if (index < 0 || index >= games.size()) {
        sounds.Play(Sound::Refuse);
        return;
    }
    const ModuleGame& game = games[index];
    // Only one hooked title per process is allowed (Lines::HookedIn): reuse the existing entry
    // if it already uses this module, or refuse if the process is hooked differently.
    QString id;
    for (const Lines::Title& known : Lines::Load(SharedFolder()).titles) {
        if (known.by != QStringLiteral("hook") || known.process.compare(game.script.program, Qt::CaseInsensitive) != 0) {
            continue;
        }
        if (known.script != game.script.file) {
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("%1 is already in the library as %2. Remove it first").arg(game.script.program, known.title));
            return;
        }
        id = known.id;
        Say(QStringLiteral("%1 is already in the library").arg(known.title));
    }
    QString path;
    for (const Hooks::Program& one : Hooks::Programs()) {
        if (one.name.compare(game.script.program, Qt::CaseInsensitive) == 0) {
            path = one.path; // executable path used to locate local or Steam cover art
        }
    }
    if (id.isEmpty()) {
        Lines::Title hook;
        hook.engine = Hooks::KeyOf(Hooks::Engine::Agent);
        hook.script = game.script.file;
        hook.process = game.script.program;
        hook.path = path;
        id = AddHookTitle(game.name, hook, game.record);
        if (id.isEmpty()) {
            return;
        }
    }
    sounds.Play(Sound::Select);
    shelf_want = id;
    shelf_section = 0;
    shelf_stale = true;
    shelf_stage = shelf_log = false;
    CloseWizard();
    SetPages(false);
    // Fetch cover art immediately if missing (skipped in dry-run tests).
    if (!dry_run && !QFileInfo::exists(Art::CoverFile(SharedFolder(), id))) {
        FindArtOf(id, game.name, Lines::System, path);
    }
}
#endif

QList<HomeWindow::PcGame> HomeWindow::PcGames() {
    QList<PcGame> games;
    QSet<QString> core_ids;
    QSet<QString> seen;
    if (scripts != nullptr) {
        for (const ScriptGame& game : scripts->Games()) {
            if (!IsPcEngine(game.console) || (!game.in_list && game.script == ScriptGame::Script::None)) {
                continue;
            }
            core_ids.insert(game.id.toUpper());
            const QString name = ShelfTitleOf(game.id, DiscRowTitle(game.title));
            if (seen.contains(name)) {
                continue;
            }
            seen.insert(name);
            // The core that plays it, as the shelf names it (CoreShown): "XSYSTEM4 · RANCE X".
            Game as;
            as.app = QStringLiteral("reader-home-") + game.console;
            as.id = game.id;
            QString path; // the game's file where it is in the library: which core plays it
            for (const Game& known : library.games) {
                if (known.id.compare(game.id, Qt::CaseInsensitive) == 0) {
                    path = known.path;
                }
            }
            QString core = core_name ? core_name(as.app, path) : QString();
            core.replace(QStringLiteral(" ("), QStringLiteral(" · ")).remove(QLatin1Char(')'));
            games.append({name, core.isEmpty() ? QStringLiteral("PC") : core.toUpper(), game.console, game.in_library, -1});
        }
    }
#ifndef HOME_PUBLIC
    const QList<ModuleGame> modules = ModuleGames();
    const QList<Lines::Title> titles = Lines::Load(SharedFolder()).titles;
    for (int i = 0; i < modules.size(); ++i) {
        // A module of a game a core plays is not offered: the core reads it.
        bool cored = false;
        if (QFile record(QStringLiteral(":/titles/%1.json").arg(modules[i].record)); !modules[i].record.isEmpty() && record.open(QIODevice::ReadOnly)) {
            for (const QJsonValue& id : QJsonDocument::fromJson(record.readAll()).object().value(QStringLiteral("ids")).toArray()) {
                cored = cored || core_ids.contains(id.toString().toUpper());
            }
        }
        if (cored) {
            continue;
        }
        const bool in = std::any_of(titles.begin(), titles.end(), [&](const Lines::Title& title) {
            return title.by == QStringLiteral("hook") && title.process.compare(modules[i].script.program, Qt::CaseInsensitive) == 0;
        });
        games.append({modules[i].english.isEmpty() ? modules[i].name : modules[i].english, QStringLiteral("STANDALONE"), QString(), in, i});
    }
#endif
    std::stable_sort(games.begin(), games.end(), [](const PcGame& a, const PcGame& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    return games;
}

void HomeWindow::WizardFolder(const QString& console, const QString& title) {
    Wizard& w = *wizard;
    if (play == nullptr) {
        sounds.Play(Sound::Refuse);
        return;
    }
    if (script_choice.isEmpty() && QGuiApplication::platformName() == QStringLiteral("offscreen")) {
        Say(QStringLiteral("Couldn't open the folder chooser: there is no display"));
        return;
    }
    QStringList folders = play->Folders(console);
    const QString chosen = !script_choice.isEmpty() ? std::exchange(script_choice, QString()) : QFileDialog::getExistingDirectory(
        this, title.isEmpty() ? QStringLiteral("Choose game folder") : QStringLiteral("Choose %1 folder").arg(title),
        folders.isEmpty() ? QDir::homePath() : folders.last());
    if (chosen.isEmpty()) {
        return;
    }
    w.found_folder = chosen;
    w.found_console = console;
    w.found_before.clear();
    for (const Game& game : library.games) {
        if (PathUnder(game.path, chosen)) {
            w.found_before.insert(game.id);
        }
    }
    w.found_new = std::none_of(folders.begin(), folders.end(), [&](const QString& one) { return CleanPath(one) == CleanPath(chosen); });
    Home::PutBack(SharedFolder(), chosen); // games removed from the library, added again
    if (w.found_new) {
        folders.append(chosen);
        play->SetFolders(console, folders);
        if (!play->Save()) {
            Say(QStringLiteral("Couldn't save settings to %1").arg(play->File()));
        }
    }
    if (console_folders_changed) {
        console_folders_changed(console); // looked through now; its games show as they are found
    }
    sounds.Play(Sound::Select);
    Changed();
    WizardGo(Wizard::Found);
}

void HomeWindow::WizardFoundDone(bool keep) {
    Wizard& w = *wizard;
    int added = 0;
    for (const Game& game : library.games) {
        added += PathUnder(game.path, w.found_folder) && !w.found_before.contains(game.id) ? 1 : 0;
    }
    if (!keep && w.found_new && play != nullptr) {
        QStringList folders = play->Folders(w.found_console);
        folders.removeIf([&](const QString& one) { return CleanPath(one) == CleanPath(w.found_folder); });
        play->SetFolders(w.found_console, folders);
        play->Save();
        if (console_folders_changed) {
            console_folders_changed(w.found_console);
        }
        Changed();
    }
    if (!keep) {
        sounds.Play(Sound::Back);
        w.step = Wizard::Furoshiki;
        update();
        return;
    }
    CloseWizard();
    SetPages(false);
    if (added > 0) {
        Say(added == 1 ? QStringLiteral("Added 1 game to the library") : QStringLiteral("Added %1 games to the library").arg(added));
    }
}

void HomeWindow::WizardArea(const QRectF& area) {
    Wizard& w = *wizard;
    const QRectF clean = Lines::CleanArea(area);
    if (!clean.isValid() || clean == w.Rect()) {
        return;
    }
    w.Rect() = clean;
    w.area_at = clock.elapsed();
    w.read_stale = true;
    w.read_ok = false;
    w.read.clear();
    update();
}

bool HomeWindow::WizardKey(int key) {
    Wizard& w = *wizard;
    if (key == Qt::Key_F4) {
        return false; // let the parent handle F4 theme toggling
    }
    if (w.welcome) {
        return WelcomeKey(key);
    }
    if (HookStepOn()) {
        return HookKey(key);
    }
    if (CoreHookStepOn()) {
        return CoreHookKey(key);
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        WizardAccept();
        return true;
    }
    const bool types = w.step == Wizard::Name || w.step == Wizard::Helper;
    if (key == Qt::Key_Escape || (key == Qt::Key_Backspace && !types)) {
        WizardBack();
        return true;
    }
    if (key == Qt::Key_Backspace) {
        WizardText(key, QString());
        return true;
    }
    const auto move = [&](int& value, int by, int count) {
        const int next = std::clamp(value + by, 0, std::max(0, count - 1));
        if (next != value) {
            value = next;
            sounds.Play(Sound::Move);
            update();
        }
    };
    const int by = key == Qt::Key_Left || key == Qt::Key_Up ? -1 : 1;
    const bool across = key == Qt::Key_Left || key == Qt::Key_Right, along = key == Qt::Key_Up || key == Qt::Key_Down;
    switch (w.step) {
    case Wizard::Doors:
        if (across) {
            move(w.shown, by, DoorCount);
        }
        break;
    case Wizard::Furoshiki:
        if (along) {
            move(w.row, by, 2 + static_cast<int>(PcGames().size()));
        }
        break;
    case Wizard::Kind:
        if (along) {
            move(w.row, by, 2);
        }
        break;
    case Wizard::Found: {
        int count = 0;
        for (const Game& game : library.games) {
            count += PathUnder(game.path, w.found_folder) ? 1 : 0;
        }
        for (const UnreadGame& game : unread_games) {
            count += PathUnder(game.path, w.found_folder) ? 1 : 0;
        }
        if (along) {
            move(w.row, by, count);
        }
        break;
    }
#ifndef HOME_PUBLIC
    case Wizard::Module:
        if (along) {
            move(w.row, by, static_cast<int>(ModuleGames().size()));
        }
        break;
#endif
    case Wizard::Console:
        if (along) {
            move(w.row, by, static_cast<int>(consoles.size()));
        }
        break;
    case Wizard::Way:
        if (along) {
            move(w.row, by, 2);
        }
        break;
    case Wizard::Game:
        if (along) {
            move(w.row, by, static_cast<int>(unread_games.size()) + 1);
        }
        break;
    case Wizard::Helper:
        if (along) {
            move(w.field, by, w.MoreFields() ? 3 : 1);
        }
        break;
    case Wizard::Window:
        if (across) {
            move(w.row, by, static_cast<int>(w.windows.size()));
        } else if (along) {
            move(w.row, by * WindowColumns, static_cast<int>(w.windows.size()));
        }
        break;
    case Wizard::Area:
        if (across || along) {
            // Adjust the active OCR box position or size (toggled by Q/E/PageUp/PageDown) in 1% steps.
            const double dx = across ? by * 0.01 : 0, dy = along ? by * 0.01 : 0;
            QRectF area = w.Rect();
            if (w.sizing) {
                area.setWidth(std::clamp(area.width() + dx, 0.02, 1 - area.x()));
                area.setHeight(std::clamp(area.height() + dy, 0.02, 1 - area.y()));
            } else {
                area.moveTo(std::clamp(area.x() + dx, 0.0, 1 - area.width()), std::clamp(area.y() + dy, 0.0, 1 - area.height()));
            }
            if (area != w.Rect()) {
                sounds.Play(Sound::Move);
                WizardArea(area);
            }
        } else if (key == Qt::Key_Q || key == Qt::Key_E || key == Qt::Key_PageUp || key == Qt::Key_PageDown) {
            w.sizing = !w.sizing;
            sounds.Play(Sound::Tab);
            update();
        } else if (key == Qt::Key_N || key == Qt::Key_M || key == Qt::Key_Tab || key == Qt::Key_Delete || key == Qt::Key_X) {
            // Manage OCR capture boxes: N adds an automatic extra box, M adds an on-request box,
            // Tab cycles the active box, and X/Delete removes the active extra box (not box 0).
            const int count = static_cast<int>(w.boxes.size());
            if (key == Qt::Key_Tab) {
                w.box = (w.box + 1) % count;
            } else if (key == Qt::Key_N || key == Qt::Key_M) {
                if (count >= 8) {
                    sounds.Play(Sound::Refuse);
                    return true;
                }
                w.boxes.append({QRectF(0.08, 0.06 + 0.16 * ((count - 1) % 4), 0.4, 0.12), key == Qt::Key_M});
                w.box = count;
            } else if (w.box > 0) {
                w.boxes.removeAt(w.box);
                w.box = std::min(w.box, static_cast<int>(w.boxes.size()) - 1);
            } else {
                sounds.Play(Sound::Refuse);
                Say(QStringLiteral("The main text area can't be removed"));
                return true;
            }
            w.sizing = false;
            w.read_stale = true;
            w.read_ok = false;
            w.read.clear();
            w.area_at = clock.elapsed() - 600;
            sounds.Play(Sound::Tab);
            update();
        } else if (key == Qt::Key_Space || key == Qt::Key_F5) {
            w.read_stale = true;
            w.area_at = clock.elapsed() - 600;
            sounds.Play(Sound::Move);
            update();
        }
        break;
    case Wizard::Name:
        if (along) {
            // Navigate down into matching title record suggestions or back up to free-text entry.
            const QList<NamedRecord> like = RecordsLike(w.typed);
            const int next = std::clamp(w.suggestion + by, -1, static_cast<int>(like.size()) - 1);
            if (next != w.suggestion) {
                w.suggestion = next;
                w.name = next < 0 ? w.typed : like[next].english.isEmpty() ? like[next].title : like[next].english;
                sounds.Play(Sound::Move);
                update();
            }
        }
        break;
    default:
        break;
    }
    return true; // consume all keys while the wizard is open
}

bool HomeWindow::WizardPress(const QPointF& at) {
    Wizard& w = *wizard;
    if (w.step == Wizard::Area && w.picture_box.contains(at)) {
        w.drawing = true;
        w.draw_from = at;
        return true;
    }
    for (const Hit& hit : shelf_hits) {
        if (!hit.area.contains(at)) {
            continue;
        }
        if (hit.kind == 20) {
            WizardBack();
        } else if (hit.kind == 22) {
            WizardAccept();
        } else if (hit.kind == 21) {
            // Single-click selects an item; clicking the already-selected item confirms it.
            int& chosen = w.welcome ? w.row : w.step == Wizard::Doors ? w.shown : w.step == Wizard::Helper ? w.field : w.row;
            if (chosen == hit.index && w.step != Wizard::Helper) {
                WizardAccept();
            } else {
                chosen = hit.index;
                sounds.Play(Sound::Move);
                update();
            }
        } else if (hit.kind == 23) {
            const QList<NamedRecord> like = RecordsLike(w.typed);
            if (hit.index < like.size()) {
                w.suggestion = hit.index;
                w.name = like[hit.index].english.isEmpty() ? like[hit.index].title : like[hit.index].english;
                sounds.Play(Sound::Move);
                update();
            }
        } else if (hit.kind == 24) {
            w.sizing = !w.sizing;
            update();
        } else if (hit.kind == 26) {
            WizardKey(hit.index);
        }
        return true;
    }
    return true;
}

void HomeWindow::WizardDrag(const QPointF& at, bool done) {
    Wizard& w = *wizard;
    if (!w.drawing) {
        return;
    }
    // Convert pointer drag endpoints into a normalized OCR box within the image bounds.
    const QRectF box = w.picture_box;
    const auto share = [&](const QPointF& point) {
        return QPointF(std::clamp((point.x() - box.left()) / box.width(), 0.0, 1.0), std::clamp((point.y() - box.top()) / box.height(), 0.0, 1.0));
    };
    const QRectF drawn = QRectF(share(w.draw_from), share(at)).normalized();
    if (drawn.width() >= 0.02 && drawn.height() >= 0.02) {
        WizardArea(drawn);
    }
    if (done) {
        w.drawing = false;
        w.area_at = clock.elapsed();
        update();
    }
}

QString HomeWindow::AddWindowTitle(const QString& title, const QString& window, const QRectF& area, const QImage& picture,
                                   const QList<Lines::Box>& more) {
    const QString folder = SharedFolder();
    Lines::Sources sources = Lines::Load(folder);
    const QString id = Lines::AddWindow(sources, title, window, area, RecordNamed(title.trimmed()), more);
    if (id.isEmpty() || !Lines::Save(folder, sources)) {
        sounds.Play(Sound::Refuse);
        Say(id.isEmpty() ? QStringLiteral("Enter a name and draw a text area first")
                         : QStringLiteral("Couldn't save the game. Check that Furoshiki's data folder can be written"));
        return {};
    }
    if (!picture.isNull()) {
        // Save the current window capture as the initial cover image.
        const QString cover = Lines::CoverOf(folder, id);
        QDir().mkpath(QFileInfo(cover).path());
        picture.scaled(1280, 1280, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(cover, "JPEG", 90);
        covers.remove(cover);
    }
    if (lines_changed) {
        lines_changed();
    } else {
        Lines::WriteApp(folder, sources, QCoreApplication::applicationFilePath(), nullptr);
    }
    sounds.Play(Sound::Select);
    ReloadKeepingChoice();
    Changed();
    Say(QStringLiteral("Added %1 to the library").arg(title.trimmed()));
    return id;
}

void HomeWindow::SetOcrHelper(const QString& address, const QString& source, const QString& token) {
    Lines::Sources sources = Lines::Load(SharedFolder());
    sources.ocr.address = Lines::CleanHelperAddress(address);
    if (!source.isEmpty()) {
        sources.ocr.source = source;
    }
    sources.ocr.token = token;
    sources.ocr.program.clear(); // manual endpoint; do not auto-launch a local helper
    Lines::Save(SharedFolder(), sources);
    Changed();
}

void HomeWindow::SetOcrService(const QString& address, const QString& source, const QString& token) {
    Lines::Sources sources = Lines::Load(SharedFolder());
    sources.ocr.service_address = Lines::CleanHelperAddress(address);
    if (!source.isEmpty()) {
        sources.ocr.service_source = source;
    }
    sources.ocr.service_token = token;
    sources.ocr.where = Lines::OcrOnService;
    Lines::Save(SharedFolder(), sources);
    Changed();
}

void HomeWindow::SetOcrWhere(bool service) {
    Lines::Sources sources = Lines::Load(SharedFolder());
    sources.ocr.where = service ? Lines::OcrOnService : Lines::OcrOnComputer;
    Lines::Save(SharedFolder(), sources);
    const Lines::Helper use = OcrInUse(sources.ocr);
    Say(use.address.isEmpty() ? (service ? QStringLiteral("Set up the OCR service first: the row below") : QStringLiteral("Set up the OCR helper first: the row below"))
                              : QStringLiteral("OCR runs on %1").arg(service ? use.address : QStringLiteral("this computer")));
    Changed();
}

void HomeWindow::PaintWizard(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    Wizard& w = *wizard;
    if (w.welcome) {
        PaintWelcome(p); // first-run welcome steps in welcome_page.inc
        return;
    }
    if (HookStepOn()) {
        PaintHook(p); // text-hook steps in wizard_hooks.inc
        return;
    }
    if (CoreHookStepOn()) {
        PaintCoreHook(p); // core hook steps in wizard_core_hooks.inc
        return;
    }
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont value = ShelfFont(l.mono, 12.5, 0.05);
    const QFont body = ShelfFont(l.mono, 11.5, 0.03);
    const QFont name_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 15.5);
    const QFont key_face = ShelfFont(l.display, 12, 0.16);

    // Header bar: back link, title, door label, step counter, and clock.
    // Door A: doors, where the games are, what was found. Doors B and C: doors, the kind of game,
    // then a window's steps or a console game's.
    const bool window_way = w.door == 1 && (w.step == Wizard::Window || w.step == Wizard::Helper || w.step == Wizard::Area || w.step == Wizard::Name);
    int steps = w.step == Wizard::Doors || w.door == 0 ? 3 : !window_way && w.step != Wizard::Kind ? 3 : w.ocr_door ? 5 : HookStepCount();
    int step = w.step == Wizard::Doors ? 1 : w.step == Wizard::Furoshiki || w.step == Wizard::Kind ? 2 : w.step == Wizard::Name ? steps
               : w.step == Wizard::Window || w.step == Wizard::Found || w.step == Wizard::Console || w.step == Wizard::Game || w.step == Wizard::Module ? 3 : 4;
    if (w.door == 1 && (w.step == Wizard::Helper || w.step == Wizard::Area || (w.step == Wizard::Name && w.by_ocr))) {
        // Window OCR step count: doors, kind, window, optional match step (if process known
        // and hooking was offered), optional helper setup step, OCR area, and title name.
        const int before = 3 + (w.game.name.isEmpty() || w.ocr_door ? 0 : 1), helper = w.helper_seen ? 1 : 0;
        steps = before + helper + 2;
        step = w.step == Wizard::Helper ? before + 1 : w.step == Wizard::Area ? before + helper + 1 : steps;
    }
    double x = ShelfLeft;
    x += Put(p, small, x, 49, QStringLiteral("‹  LIBRARY"), Mix(l.muted, l.ink, Ease(20, 0, ShelfHovered(20, 0))));
    x += Put(p, small, x, 49, QStringLiteral(" · "), l.muted);
    x += Put(p, small, x, 49, w.core ? QStringLiteral("TEXT AREA") : w.helper_only ? (w.service ? QStringLiteral("OCR SERVICE") : QStringLiteral("OCR HELPER")) : QStringLiteral("ADD GAME"), l.ink);
    double right = ShelfRight;
    right -= Put(p, small, right, 49, shelf_minute, l.ink, 1);
    if (!w.helper_only && !w.core) {
        right -= Put(p, small, right, 49, QStringLiteral("STEP %1 OF %2 · ").arg(step).arg(steps), l.muted, 1);
        if (w.step != Wizard::Doors) {
            Put(p, small, right, 49, QStringLiteral("%1 · %2 · ").arg(QLatin1String(DoorLetters[w.shown]), QLatin1String(DoorNames[w.shown])), l.muted, 1);
        }
    }
    p.fillRect(QRectF(ShelfLeft, 64, ShelfRight - ShelfLeft, 1), l.rule);
    shelf_hits.append({QRectF(ShelfLeft, 30, 140, 30), 20, 0});

    // Step heading, footer key hints, and primary action button label.
    QString question, about, keys, key_label;
    switch (w.step) {
    case Wizard::Doors:
        question = QStringLiteral("HOW IS THE GAME READ?");
        keys = QStringLiteral("← → CHOOSE   ENTER NEXT   ESC BACK");
        break;
    case Wizard::Furoshiki: {
        question = QStringLiteral("WHERE ARE THE GAMES?");
        keys = QStringLiteral("↑ ↓ CHOOSE   ENTER NEXT   ESC BACK");
        const QList<PcGame> pc = w.row >= 2 ? PcGames() : QList<PcGame>();
        key_label = w.row == 0 ? QStringLiteral("CHOOSE FOLDER") : w.row == 1 ? QStringLiteral("CHOOSE FILE")
                    : w.row - 2 < pc.size() && pc[w.row - 2].module >= 0 ? QStringLiteral("ADD GAME") : QStringLiteral("CHOOSE FOLDER");
        break;
    }
    case Wizard::Kind:
        question = QStringLiteral("WHAT KIND OF GAME?");
        keys = QStringLiteral("↑ ↓ CHOOSE   ENTER NEXT   ESC BACK");
        key_label = QStringLiteral("NEXT");
        break;
    case Wizard::Found: {
        question = QStringLiteral("GAMES FOUND");
        keys = QStringLiteral("↑ ↓ CHOOSE   ENTER ADD   ESC CANCEL");
        int in = 0, fresh = 0;
        for (const Game& game : library.games) {
            if (PathUnder(game.path, w.found_folder)) {
                ++in;
                fresh += w.found_before.contains(game.id) ? 0 : 1;
            }
        }
        key_label = w.row >= in && in + static_cast<int>(std::count_if(unread_games.begin(), unread_games.end(), [&](const UnreadGame& game) {
                                                     return PathUnder(game.path, w.found_folder);
                                                 })) > w.row
                        ? QStringLiteral("USE OCR")
                    : fresh == 0 ? QStringLiteral("DONE")
                    : fresh == 1 ? QStringLiteral("ADD 1 GAME")
                                 : QStringLiteral("ADD %1 GAMES").arg(fresh);
        break;
    }
    case Wizard::Console:
        question = QStringLiteral("WHICH CONSOLE?");
        keys = QStringLiteral("↑ ↓ CHOOSE   ENTER NEXT   ESC BACK");
        key_label = QStringLiteral("NEXT");
        break;
    case Wizard::Way:
        question = QStringLiteral("WHERE DOES THE TEXT COME FROM?");
        keys = QStringLiteral("↑ ↓ CHOOSE   ENTER NEXT   ESC BACK");
        key_label = QStringLiteral("NEXT");
        break;
    case Wizard::Game:
        question = QStringLiteral("WHICH GAME?");
        keys = QStringLiteral("↑ ↓ CHOOSE   ENTER ADD   ESC BACK");
        key_label = w.row == 0 ? QStringLiteral("CHOOSE FILE") : QStringLiteral("ADD AND PLAY");
        break;
    case Wizard::Helper:
        question = w.service ? QStringLiteral("WHERE IS THE OCR SERVICE?") : QStringLiteral("WHERE IS THE OCR HELPER?");
        keys = w.MoreFields() ? QStringLiteral("↑ ↓ FIELD   TYPE OR PASTE   ENTER TEST   ESC BACK") : QStringLiteral("TYPE OR PASTE   ENTER TEST   ESC BACK");
        key_label = w.helper_asking ? QStringLiteral("TESTING…") : QStringLiteral("TEST CONNECTION");
        break;
    case Wizard::Window:
        question = QStringLiteral("WHICH WINDOW?");
        keys = QStringLiteral("← ↑ ↓ → CHOOSE   ENTER NEXT   ESC BACK");
        key_label = QStringLiteral("USE THIS WINDOW");
        break;
    case Wizard::Area:
        question = QStringLiteral("WHERE IS ITS TEXT?");
        keys = QStringLiteral("DRAG OR ← ↑ ↓ → %1   Q E MOVE / RESIZE   SPACE READ AGAIN   ENTER NEXT   ESC BACK").arg(w.sizing ? QStringLiteral("RESIZE") : QStringLiteral("MOVE"));
        key_label = QStringLiteral("USE THIS TEXT AREA");
        break;
    case Wizard::Module:
        question = QStringLiteral("WHICH GAME?");
        keys = QStringLiteral("↑ ↓ CHOOSE   ENTER ADD GAME   ESC BACK");
        key_label = QStringLiteral("ADD GAME");
        break;
    case Wizard::Name:
        question = QStringLiteral("WHAT IS IT CALLED?");
        keys = QStringLiteral("TYPE A NAME   ↑ ↓ KNOWN GAMES   ENTER ADD GAME   ESC BACK");
        key_label = QStringLiteral("ADD GAME");
        break;
    default:
        break;
    }
    // Reset transition animation and selection indicator when entering a new step.
    const int mark = w.step == Wizard::Doors ? w.shown : w.step == Wizard::Helper ? w.field : w.step == Wizard::Name ? w.suggestion : w.row;
    if (wizard_seen_step != static_cast<int>(w.step)) {
        wizard_seen_step = static_cast<int>(w.step);
        wizard_t = shelf_still ? 1 : 0;
        wizard_mark_at = mark;
    }
    GlideTo(wizard_mark_at, mark, 0.035);
    shelf_busy = shelf_busy || wizard_t != 1;
    p.save();
    p.setOpacity(p.opacity() * wizard_t);
    p.translate(14 * (1 - wizard_t) * (1 - wizard_t), 0);
    Put(p, ShelfFont(l.display, 27, 0.02), ShelfLeft, ShelfTop + 44, question, l.ink);

    const double bottom = ShelfBottom;
    // Primary action button (Doors renders its own button inside the selected door).
    const QRectF key(WizardSide, bottom - 44, ShelfRight - WizardSide, 44);
    if (!key_label.isEmpty()) {
        // Draw an accent bottom bar on hover.
        const double lit = Ease(22, 0, ShelfHovered(22, 0));
        p.fillRect(key, l.ink);
        p.fillRect(QRectF(key.left(), key.bottom() - 4 * lit, key.width(), 4 * lit), l.accent);
        Put(p, key_face, key.center().x(), key.center().y() + 4.6 - 1.5 * lit, key_label, l.ground, 2);
        shelf_hits.append({key, 22, 0});
    }
    // Right-column key/value summary table.
    const auto facts = [&](double y, const QList<QPair<QString, QString>>& rows) {
        for (const auto& row : rows) {
            p.fillRect(QRectF(WizardSide, y - 19, ShelfRight - WizardSide, 1), l.rule);
            Put(p, tiny, WizardSide, y, row.first, l.muted);
            // Use the Japanese UI font when the value contains Japanese glyphs.
            const QFont said = HasJapanese(row.second) ? ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 14) : value;
            Put(p, said, ShelfRight, y, Paint::Fit(row.second, said, ShelfRight - WizardSide - 96), l.ink, 1);
            y += 30;
        }
        p.fillRect(QRectF(WizardSide, y - 19, ShelfRight - WizardSide, 1), l.rule);
        return y;
    };
    // Draws a selection list with horizontal dividers and an animated indicator.
    const auto rows = [&](double left, double width, double y, const QList<QPair<QString, QString>>& list, int chosen, int kind) {
        p.fillRect(QRectF(left, y - 22, width, 1), l.rule);
        if (!list.isEmpty()) {
            p.fillRect(QRectF(left, y - 21 + std::clamp(wizard_mark_at, 0.0, list.size() - 1.0) * 34, 3, 33), l.accent); // animated active indicator
        }
        for (int i = 0; i < list.size(); ++i) {
            const bool on = i == chosen;
            const double lit = Ease(kind, i, ShelfHovered(kind, i));
            if (!on && lit > 0) {
                p.fillRect(QRectF(left, y - 21, 3, 33), Faded(l.accent, 0.4 * lit));
            }
            Put(p, name_face, left + 16, y, Paint::Fit(list[i].first, name_face, width - 16 - 320), on ? l.ink : Mix(Faded(l.ink, 0.62), l.ink, lit));
            Put(p, value, left + width, y - 1, Paint::Fit(list[i].second, value, 300), on ? l.ink : Mix(l.muted, l.ink, lit), 1);
            p.fillRect(QRectF(left, y + 12, width, 1), l.rule);
            shelf_hits.append({QRectF(left, y - 22, width, 34), kind, i});
            y += 34;
        }
        return y;
    };
    const double table_width = WizardSide - 50 - ShelfLeft;

    if (w.step == Wizard::Doors) {
        // Side-by-side entry doors separated by vertical rules; the active door shows the action button.
        const double width = (ShelfRight - ShelfLeft) / DoorCount;
        const Lines::Sources sources = Lines::Load(SharedFolder());
        const int pc_games = static_cast<int>(PcGames().size());
        const QList<QPair<QString, QString>> door_facts[] = {
            {{QStringLiteral("CONSOLES"), consoles.isEmpty() ? QStringLiteral("NONE") : QString::number(consoles.size())},
             {QStringLiteral("PC GAMES"), QString::number(pc_games)}},
            {{QStringLiteral("SCRIPTS"), QStringLiteral("AGENT")},
             {QStringLiteral("HOOKS"), QStringLiteral("LUNAHOOK, TEXTRACTOR")}},
            {{QStringLiteral("RUNS ON"), OcrWhere(sources.ocr) == Lines::OcrOnService ? QStringLiteral("OCR SERVICE") : QStringLiteral("THIS COMPUTER")},
             {QStringLiteral("ADDRESS"), OcrInUse(sources.ocr).address.isEmpty() ? QStringLiteral("NOT SET") : QUrl(OcrInUse(sources.ocr).address).authority()}},
            {{QStringLiteral("SOURCES"), QStringLiteral("WEBSOCKET, CLIPBOARD")},
             {QStringLiteral("ADDRESS"), sources.address.isEmpty() ? QStringLiteral("NOT SET") : QUrl(sources.address).authority()}},
        };
        const QString door_about[] = {QStringLiteral("CONSOLE GAMES AND SUPPORTED PC GAMES"), QStringLiteral("PC GAMES OR CONSOLE GAMES WITHOUT A SCRIPT"),
                                      QStringLiteral("ANY WINDOW OR CONSOLE GAMES WITHOUT A SCRIPT"), QStringLiteral("EXTERNAL TEXTHOOKER OR CLIPBOARD")};
        const ReadBy door_marks[] = {ReadBy::Script, ReadBy::Hook, ReadBy::Ocr};
        p.fillRect(QRectF(ShelfLeft, WizardTop, ShelfRight - ShelfLeft, 1), l.rule);
        for (int i = 0; i < DoorCount; ++i) {
            const bool on = i == w.shown;
            const double left = ShelfLeft + i * width, inner = left + (i == 0 ? 0 : 28), room = width - 28 - (i == 0 ? 0 : 28);
            if (i > 0) {
                p.fillRect(QRectF(left, WizardTop, 1, bottom - WizardTop), l.rule);
            }
            const double lit = Ease(21, i, ShelfHovered(21, i));
            // Draw an animated top accent bar across the selected door.
            const double taken = Ease(25, i, on);
            if (taken > 0) {
                p.fillRect(QRectF(inner, WizardTop, room * taken, 3), l.accent);
            }
            if (!on && lit > 0) {
                p.fillRect(QRectF(inner, WizardTop, room, 3), Faded(l.accent, 0.35 * lit));
            }
            Put(p, ShelfFont(l.display, 64, 0), inner - 3, WizardTop + 96 - 3 * lit * (on ? 0 : 1), QLatin1String(DoorLetters[i]), on ? l.ink : Mix(Faded(l.muted, 0.55), l.ink, 0.8 * lit));
            // The door's name after the mark its games have on the shelf (a texthooker's has none).
            const QFont door_face = ShelfFont(l.display, 16, 0.03);
            double name_x = inner;
            if (i < 3) {
                name_x = PutReadBy(p, door_face, inner, WizardTop + 142, door_marks[i], i == 0 ? l.ink : l.muted, l.muted, false) + 12;
            }
            Put(p, door_face, name_x, WizardTop + 142, Paint::Fit(QLatin1String(DoorNames[i]), door_face, inner + room - name_x), on ? l.ink : Mix(l.muted, l.ink, lit));
            Wrapped(p, tiny, QRectF(inner, WizardTop + 156, room, 40), door_about[i], on ? l.muted : Faded(l.muted, 0.7));
            double y = WizardTop + 222;
            for (const auto& fact : door_facts[i]) {
                p.fillRect(QRectF(inner, y - 19, room, 1), l.rule);
                const double label_w = Put(p, tiny, inner, y, fact.first, on ? l.muted : Faded(l.muted, 0.7));
                Put(p, value, inner + room, y, Paint::Fit(fact.second, value, room - label_w - 12), on ? l.ink : l.muted, 1);
                y += 30;
            }
            p.fillRect(QRectF(inner, y - 19, room, 1), l.rule);
            if (on) {
                const QRectF take(inner, bottom - 62, room, 36);
                p.fillRect(take, l.ink);
                p.fillRect(QRectF(take.left(), take.bottom() - 4 * lit, take.width(), 4 * lit), l.accent);
                Put(p, key_face, take.center().x(), take.center().y() + 4.4, QStringLiteral("CHOOSE"), l.ground, 2);
            }
            shelf_hits.append({QRectF(left, WizardTop, width, bottom - WizardTop), 21, i});
        }
#ifndef HOME_PUBLIC
    } else if (w.step == Wizard::Module) {
        // List PC games with built-in Furoshiki modules.
        const QList<ModuleGame> games = ModuleGames();
        const auto runs = [&](const QString& program) {
            return std::any_of(w.running.begin(), w.running.end(), [&](const Hooks::Program& one) { return one.name.compare(program, Qt::CaseInsensitive) == 0; });
        };
        QList<QPair<QString, QString>> list;
        for (const ModuleGame& game : games) {
            list.append({game.name, (game.script.program + QStringLiteral(" · ") + game.script.version).toUpper()});
        }
        w.row = std::clamp(w.row, 0, std::max(0, static_cast<int>(list.size()) - 1));
        rows(ShelfLeft, table_width, WizardTop + 30, list, w.row, 21);
        if (games.isEmpty()) {
            Wrapped(p, body, QRectF(ShelfLeft, WizardTop + 10, table_width, 80), QStringLiteral("THIS BUILD OF FUROSHIKI HAS NO GAME MODULES."), l.muted);
        } else {
            const ModuleGame& game = games[w.row];
            QString engine = game.script.runs_on; // Extract engine details after the program name (e.g., "PC, Rance10.exe (32-bit, AliceSoft System 4)")
            engine = engine.section(QStringLiteral(", "), 1).trimmed();
            if (engine.startsWith(game.script.program, Qt::CaseInsensitive)) {
                engine = engine.mid(game.script.program.size()).trimmed();
            }
            engine.remove(QRegularExpression(QStringLiteral("^\\(|\\)$")));
            QList<QPair<QString, QString>> known{{QStringLiteral("TEXT FROM"), QStringLiteral("GAME MODULE")}};
            if (!game.english.isEmpty()) {
                known.append({QStringLiteral("GAME"), game.english.toUpper()});
            }
            known.append({QStringLiteral("PROGRAM"), game.script.program.toUpper()});
            known.append({QStringLiteral("VERSION"), game.script.version.toUpper()});
            if (!engine.isEmpty()) {
                known.append({QStringLiteral("ENGINE"), engine.toUpper()});
            }
            known.append({QStringLiteral("RUNNING NOW"), runs(game.script.program) ? QStringLiteral("YES") : QStringLiteral("NO")});
            known.append({QStringLiteral("BOX ART"), !game.script.release.isEmpty() ? QStringLiteral("VNDB · ") + game.script.release
                                                     : !game.vndb.isEmpty() ? QStringLiteral("VNDB · ") + game.vndb : QStringLiteral("SEARCH BY NAME")});
            const double after = facts(WizardTop + 27, known);
            Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, 120),
                    QStringLiteral("THE GAME IS READ WHENEVER %1 RUNS, WITH EACH LINE PLACED OVER THE GAME'S OWN TEXT. OTHER VERSIONS OF THE PROGRAM ARE REFUSED.")
                        .arg(game.script.program.toUpper()), l.muted);
        }
#endif
    } else if (w.step == Wizard::Furoshiki) {
        // A folder, one file, then the PC games a Furoshiki script reads, under their own label.
        const QList<PcGame> pc = PcGames();
        const int count = 2 + static_cast<int>(pc.size());
        w.row = std::clamp(w.row, 0, count - 1);
        constexpr double gap = 56;
        const double top = WizardTop + 30;
        const auto row_y = [&](double at) { return top + at * 34 + gap * std::clamp(at - 1, 0.0, 1.0); };
        p.fillRect(QRectF(ShelfLeft, top - 22, table_width, 1), l.rule);
        p.fillRect(QRectF(ShelfLeft, row_y(std::clamp(wizard_mark_at, 0.0, count - 1.0)) - 21, 3, 33), l.accent);
        if (!pc.isEmpty()) {
            Put(p, tiny, ShelfLeft, row_y(2) - 34, QStringLiteral("SUPPORTED PC GAMES"), l.muted);
            p.fillRect(QRectF(ShelfLeft, row_y(2) - 22, table_width, 1), l.rule);
        }
        for (int i = 0; i < count; ++i) {
            const bool on = i == w.row;
            const double y = row_y(i), lit = Ease(21, i, ShelfHovered(21, i));
            if (!on && lit > 0) {
                p.fillRect(QRectF(ShelfLeft, y - 21, 3, 33), Faded(l.accent, 0.4 * lit));
            }
            const QColor ink = on ? l.ink : Mix(Faded(l.ink, 0.62), l.ink, lit), side_ink = on ? l.ink : Mix(l.muted, l.ink, lit);
            if (i < 2) {
                Put(p, name_face, ShelfLeft + 16, y, i == 0 ? QStringLiteral("Game folder") : QStringLiteral("Single game file"), ink);
                Put(p, value, ShelfLeft + table_width, y - 1, i == 0 ? QStringLiteral("SCANS SUBFOLDERS") : QStringLiteral("ADD AND PLAY"), side_ink, 1);
            } else {
                const PcGame& game = pc[i - 2];
                Put(p, name_face, ShelfLeft + 16, y, Paint::Fit(game.name, name_face, table_width - 16 - 420), ink);
                Put(p, tiny, ShelfLeft + table_width - 400, y - 1, Paint::Fit(game.side, tiny, 240), l.muted);
                if (game.in_library) {
                    Put(p, tiny, ShelfLeft + table_width, y - 1, QStringLiteral("IN LIBRARY"), l.muted, 1);
                }
            }
            p.fillRect(QRectF(ShelfLeft, y + 12, table_width, 1), l.rule);
            shelf_hits.append({QRectF(ShelfLeft, y - 22, table_width, 34), 21, i});
        }
        QList<QPair<QString, QString>> known;
        QString about;
        if (w.row == 0) {
            known = {{QStringLiteral("TEXT FROM"), QStringLiteral("FUROSHIKI SCRIPT")},
                     {QStringLiteral("SCANS"), QStringLiteral("FOLDER AND SUBFOLDERS")},
                     {QStringLiteral("SYSTEMS"), QStringLiteral("CONSOLES AND PC")}};
        } else if (w.row == 1) {
            known = {{QStringLiteral("TEXT FROM"), QStringLiteral("FUROSHIKI SCRIPT")},
                     {QStringLiteral("ACTION"), QStringLiteral("ADD AND PLAY")},
                     {QStringLiteral("FORMATS"), QStringLiteral("DISC, ROM, OR PC FILE")}};
        } else if (const PcGame& game = pc[w.row - 2]; game.module >= 0) {
            known = {{QStringLiteral("TEXT FROM"), QStringLiteral("BUILT-IN HOOK")},
                     {QStringLiteral("MODE"), QStringLiteral("STANDALONE")},
                     {QStringLiteral("IN LIBRARY"), game.in_library ? QStringLiteral("YES") : QStringLiteral("NO")}};
            about = QStringLiteral("READS AUTOMATICALLY WHEN THE GAME RUNS.");
        } else {
            known = {{QStringLiteral("TEXT FROM"), QStringLiteral("FUROSHIKI SCRIPT")},
                     {QStringLiteral("CORE"), game.side},
                     {QStringLiteral("IN LIBRARY"), game.in_library ? QStringLiteral("YES") : QStringLiteral("NO")}};
        }
        const double after = facts(WizardTop + 27, known);
        if (!about.isEmpty()) {
            Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, 150), about, l.muted);
        }
    } else if (w.step == Wizard::Kind) {
        w.row = std::clamp(w.row, 0, 1);
        const QList<QPair<QString, QString>> list =
            w.ocr_door ? QList<QPair<QString, QString>>{{QStringLiteral("Game window"), QStringLiteral("ANY APP")},
                                                       {QStringLiteral("Console game without a script"), QStringLiteral("IN AN EMULATOR")}}
                       : QList<QPair<QString, QString>>{{QStringLiteral("PC game window"), QStringLiteral("RUNNING APP")},
                                                       {QStringLiteral("Console game without a script"), QStringLiteral("IN AN EMULATOR")}};
        rows(ShelfLeft, table_width, WizardTop + 30, list, w.row, 21);
        QList<QPair<QString, QString>> known{{QStringLiteral("TEXT FROM"), w.ocr_door ? QStringLiteral("OCR") : QStringLiteral("TEXT HOOK")}};
        if (w.ocr_door) {
            known.append({QStringLiteral("RUNS ON"), OcrWhere(w.helper) == Lines::OcrOnService ? QStringLiteral("OCR SERVICE") : QStringLiteral("THIS COMPUTER")});
        } else {
            known.append({QStringLiteral("HOOKS"), w.row == 0 ? QStringLiteral("AGENT · LUNAHOOK · TEXTRACTOR") : QStringLiteral("AGENT · LUNAHOOK")});
        }
        facts(WizardTop + 27, known);
    } else if (w.step == Wizard::Found) {
        // The folder's games: the library's (new, or there before), then those with no script.
        struct Line {
            QString title, side, state;
            ReadBy mark;
            bool new_one;
        };
        QList<Line> lines;
        int fresh = 0, before = 0, unscripted = 0;
        for (const Game& game : library.games) {
            if (PathUnder(game.path, w.found_folder)) {
                const bool old = w.found_before.contains(game.id);
                (old ? before : fresh) += 1;
                lines.append({ShelfTitleOf(game.id, game.title), SystemShown(game, game.system).toUpper(), old ? QStringLiteral("IN LIBRARY") : QStringLiteral("NEW"), HowRead(game), !old});
            }
        }
        for (const UnreadGame& game : unread_games) {
            if (PathUnder(game.path, w.found_folder)) {
                ++unscripted;
                lines.append({ShelfName(game.title), game.console_name.toUpper() + QStringLiteral(" · NO SCRIPT"), QStringLiteral("NOT ADDED"), ReadBy::None, false});
            }
        }
        w.row = std::clamp(w.row, 0, std::max(0, static_cast<int>(lines.size()) - 1));
        Put(p, small, ShelfLeft, ShelfTop + 72, QDir::toNativeSeparators(w.found_folder).toUpper(), l.muted);
        const int shown = 11, first = std::clamp(w.row - shown / 2, 0, std::max(0, static_cast<int>(lines.size()) - shown));
        double y = WizardTop + 30;
        p.fillRect(QRectF(ShelfLeft, y - 22, table_width, 1), l.rule);
        if (lines.isEmpty()) {
            Put(p, ShelfFont(l.display, 19, 0.04), ShelfLeft, y + 30, QStringLiteral("SCANNING…"), l.muted);
        }
        for (int i = first; i < std::min(static_cast<int>(lines.size()), first + shown); ++i) {
            const Line& line = lines[i];
            const bool on = i == w.row;
            const double lit = Ease(21, i, ShelfHovered(21, i));
            if (on || lit > 0) {
                p.fillRect(QRectF(ShelfLeft, y - 21, 3, 33), on ? l.accent : Faded(l.accent, 0.4 * lit));
            }
            PutReadBy(p, value, ShelfLeft + 16, y, line.mark, ReadColour(line.mark), l.muted, false);
            Put(p, name_face, ShelfLeft + 48, y, Paint::Fit(line.title, name_face, table_width - 48 - 400), on ? l.ink : Mix(Faded(l.ink, 0.62), l.ink, lit));
            Put(p, tiny, ShelfLeft + table_width - 380, y - 1, Paint::Fit(line.side, tiny, 240), l.muted);
            Put(p, tiny, ShelfLeft + table_width, y - 1, line.state, line.mark == ReadBy::None ? l.accent : line.new_one ? l.ink : l.muted, 1);
            p.fillRect(QRectF(ShelfLeft, y + 12, table_width, 1), l.rule);
            shelf_hits.append({QRectF(ShelfLeft, y - 22, table_width, 34), 21, i});
            y += 34;
        }
        QList<QPair<QString, QString>> known{{QStringLiteral("NEW"), QString::number(fresh)}, {QStringLiteral("IN LIBRARY"), QString::number(before)}};
        if (unscripted > 0) {
            known.append({QStringLiteral("NO SCRIPT"), QString::number(unscripted)});
        }
        const double after = facts(WizardTop + 27, known);
        Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, 150),
                QStringLiteral("NEW GAMES IN THIS FOLDER ARE ADDED AUTOMATICALLY."), l.muted);
    } else if (w.step == Wizard::Console) {
        QList<QPair<QString, QString>> list;
        for (const PlayConsole& console : consoles) {
            const int folders = play != nullptr ? static_cast<int>(play->Folders(console.key).size()) : 0;
            list.append({console.name, folders == 0 ? QStringLiteral("NO FOLDERS") : folders == 1 ? QStringLiteral("1 FOLDER") : QStringLiteral("%1 FOLDERS").arg(folders)});
        }
        w.row = std::clamp(w.row, 0, std::max(0, static_cast<int>(list.size()) - 1));
        rows(ShelfLeft, table_width, WizardTop + 30, list, w.row, 21);
        facts(WizardTop + 27, {{QStringLiteral("TEXT FROM"), w.door == 1 ? QStringLiteral("TEXT HOOK") : QStringLiteral("FUROSHIKI SCRIPT")},
                               {QStringLiteral("CONSOLE"), w.row < consoles.size() ? consoles[w.row].name.toUpper() : QString()}});
    } else if (w.step == Wizard::Way) {
        const int found = static_cast<int>(unread_games.size());
        w.row = std::clamp(w.row, 0, 1);
        rows(ShelfLeft, table_width, WizardTop + 30,
             {{QStringLiteral("A folder of games"), QStringLiteral("GAME SCRIPT")}, {QStringLiteral("One game"), QStringLiteral("OCR")}}, w.row, 21);
        const double after = facts(WizardTop + 27, w.row == 0 ? QList<QPair<QString, QString>>{{QStringLiteral("TEXT FROM"), QStringLiteral("GAME SCRIPT")},
                                                                                                {QStringLiteral("ADDED"), QStringLiteral("GAMES WITH A GAME SCRIPT")}}
                                                              : QList<QPair<QString, QString>>{{QStringLiteral("TEXT FROM"), QStringLiteral("OCR")},
                                                                                                {QStringLiteral("GAMES FOUND"), QString::number(found)},
                                                                                                {QStringLiteral("OCR RUNS ON"), OcrWhere(w.helper) == Lines::OcrOnService ? QStringLiteral("OCR SERVICE") : QStringLiteral("THIS COMPUTER")}});
        Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, 150),
                w.row == 0 ? QStringLiteral("ADDS EVERY SUPPORTED GAME IN THE FOLDER. GAME SCRIPTS INSTALL AUTOMATICALLY; VIEW OR UPDATE THEM IN SETTINGS › GAME SCRIPTS.")
                           : QStringLiteral("ANY GAME. WHEN TEXT APPEARS, PRESS ESC AND CHOOSE \"SET TEXT AREA\"."), l.muted);
    } else if (w.step == Wizard::Game) {
        // Show the manual file-picker row first, followed by discovered games without a script.
        const int count = static_cast<int>(unread_games.size()) + 1;
        w.row = std::clamp(w.row, 0, count - 1);
        const int shown = 11, first = std::clamp(w.row - shown / 2, 0, std::max(0, count - shown));
        double y = WizardTop + 30;
        p.fillRect(QRectF(ShelfLeft, y - 22, table_width, 1), l.rule);
        for (int i = first; i < std::min(count, first + shown); ++i) {
            const bool on = i == w.row;
            const double lit = Ease(21, i, ShelfHovered(21, i));
            if (on || lit > 0) {
                p.fillRect(QRectF(ShelfLeft, y - 21, 3, 33), on ? l.accent : Faded(l.accent, 0.4 * lit));
            }
            const QString name = i == 0 ? QStringLiteral("Choose game file…") : ShelfName(unread_games[i - 1].title);
            const QString side = i == 0 ? QStringLiteral("ANY CONSOLE") : unread_games[i - 1].console_name.toUpper() + QStringLiteral(" · ") + unread_games[i - 1].id;
            Put(p, name_face, ShelfLeft + 16, y, Paint::Fit(name, name_face, table_width - 16 - 320), on ? l.ink : Mix(Faded(l.ink, 0.62), l.ink, lit));
            Put(p, value, ShelfLeft + table_width, y - 1, Paint::Fit(side, value, 300), on ? l.ink : Mix(l.muted, l.ink, lit), 1);
            p.fillRect(QRectF(ShelfLeft, y + 12, table_width, 1), l.rule);
            shelf_hits.append({QRectF(ShelfLeft, y - 22, table_width, 34), 21, i});
            y += 34;
        }
        const Lines::Helper use = OcrInUse(w.helper);
        facts(WizardTop + 27, {{QStringLiteral("TEXT FROM"), QStringLiteral("OCR")},
                               {QStringLiteral("GAMES FOUND"), QString::number(count - 1)},
                               {QStringLiteral("RUNS ON"), OcrWhere(w.helper) == Lines::OcrOnService ? QStringLiteral("OCR SERVICE") : QStringLiteral("THIS COMPUTER")},
                               {QStringLiteral("ADDRESS"), use.address.isEmpty() ? QStringLiteral("NOT SET") : QUrl(use.address).authority()}});
    } else if (w.step == Wizard::Helper) {
        const QFont field_face = ShelfFont(l.mono, 19, 0.02);
        const QString labels[] = {QStringLiteral("ADDRESS"), QStringLiteral("PICTURE SOURCE"), QStringLiteral("TOKEN")};
        const QString known = KnownOcrService();
        const QString hints[] = {w.service ? (known.isEmpty() ? QStringLiteral("https://host:8794") : known) : QStringLiteral("http://127.0.0.1:8794"), QStringLiteral("furoshiki"),
                                 w.service ? QStringLiteral("from service settings") : QStringLiteral("from helper settings")};
        // Mask the token, displaying only its last four characters.
        const QString& whole = w.service ? w.helper.service_token : w.helper.token;
        const QString token = whole.isEmpty() ? QString() : QString(std::max<qsizetype>(0, whole.size() - 4), QChar(0x2022)) + whole.right(4);
        const QString values[] = {w.service ? w.helper.service_address : w.helper.address, w.service ? w.helper.service_source : w.helper.source, token};
        double y = WizardTop + 36;
        // Show only the address field unless source/token fields are required (Wizard::MoreFields).
        const int fields = w.MoreFields() ? 3 : 1;
        w.field = std::clamp(w.field, 0, fields - 1);
        for (int i = 0; i < fields; ++i) {
            const bool on = i == w.field;
            if (on) {
                p.fillRect(QRectF(ShelfLeft, y - 12, 3, 62), l.accent);
            }
            Put(p, tiny, ShelfLeft + 16, y, labels[i], on ? l.ink : l.muted);
            Field(p, l, field_face, ShelfLeft + 16, y + 36, table_width - 16, values[i], hints[i], on);
            shelf_hits.append({QRectF(ShelfLeft, y - 14, table_width, 66), 21, i});
            y += 84;
        }
        const QString said = w.helper_asking ? QStringLiteral("%1 %2").arg(OcrHelper::Instance().Starting() ? QStringLiteral("STARTING THE OCR HELPER AT") : QStringLiteral("TESTING"), w.client.Helper().address)
                             : w.helper_said;
        double after = facts(WizardTop + 27, {{w.service ? QStringLiteral("OCR SERVICE") : QStringLiteral("OCR HELPER"),
                                               w.helper_ok ? QStringLiteral("CONNECTED") : w.helper_asking ? QStringLiteral("TESTING…") : QStringLiteral("NOT TESTED")},
                                              {QStringLiteral("OCR RUNS ON"), OcrWhere(w.helper) == Lines::OcrOnService ? QStringLiteral("OCR SERVICE") : QStringLiteral("THIS COMPUTER")}});
        // Render connection status below the summary table, followed by local helper download instructions.
        if (!said.isEmpty()) {
            after += Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, 110), said, w.helper_ok ? l.ink : l.muted) + 14;
        }
        if (!w.service && !w.helper_ok) {
            Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, key.top() - after - 12),
                    QStringLiteral("THE OCR HELPER IS A SEPARATE DOWNLOAD FROM THE FUROSHIKI RELEASES PAGE: Furoshiki-ocr-helper.zip. UNZIP IT INTO FUROSHIKI'S FOLDER AND RUN install.cmd. FUROSHIKI THEN FINDS IT BY ITSELF."),
                    l.muted);
        }
    } else if (w.step == Wizard::Window) {
        // Grid of live window thumbnails (four columns), highlighting the selected window.
        const int count = static_cast<int>(w.windows.size());
        // Layout two rows of thumbnails with captions above the footer status line.
        const double gap = 20, cell = (ShelfRight - ShelfLeft - gap * (WindowColumns - 1)) / WindowColumns, under = 36;
        const double pitch = (bottom - 58 - (WizardTop + 4)) / WindowRows, tall = std::min(cell * 9 / 16, pitch - under);
        const int first_row = std::max(0, w.row / WindowColumns - (WindowRows - 1));
        const QFont caption = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 13.5);
        for (int i = first_row * WindowColumns; i < std::min(count, (first_row + WindowRows) * WindowColumns); ++i) {
            const bool on = i == w.row;
            const int column = i % WindowColumns, line = i / WindowColumns - first_row;
            const QRectF box(ShelfLeft + column * (cell + gap), WizardTop + 4 + line * pitch, cell, tall);
            const double lit = Ease(21, i, ShelfHovered(21, i)), taken = Ease(25, i, on);
            const double seen = 0.6 + 0.4 * std::max(taken, 0.6 * lit);
            p.fillRect(box, l.raised);
            const QImage& thumb = w.thumbs.value(i);
            if (!thumb.isNull()) {
                const double scale = std::min(box.width() / thumb.width(), box.height() / thumb.height());
                const QSizeF size(thumb.width() * scale, thumb.height() * scale);
                p.setOpacity(p.opacity() * seen);
                p.drawImage(QRectF(box.center().x() - size.width() / 2, box.center().y() - size.height() / 2, size.width(), size.height()), thumb);
                p.setOpacity(p.opacity() / seen);
            } else {
                Put(p, tiny, box.center().x(), box.center().y() + 3, QStringLiteral("NO PICTURE"), l.muted, 2);
            }
            p.setPen(QPen(Mix(l.rule, l.ink, std::max(taken, 0.6 * lit)), 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
            if (taken > 0) {
                p.fillRect(QRectF(box.left(), box.top(), box.width() * taken, 3), l.accent);
            }
            const QString title = w.windows[i].title;
            Put(p, HasJapanese(title) ? caption : ShelfFont(l.mono, 11.5, 0.03), box.left(), box.bottom() + 22,
                Paint::Fit(HasJapanese(title) ? title : title.toUpper(), HasJapanese(title) ? caption : ShelfFont(l.mono, 11.5, 0.03), cell - 2), on ? l.ink : Mix(l.muted, l.ink, lit));
            shelf_hits.append({box.adjusted(0, 0, 0, 30), 21, i});
        }
        if (count == 0) {
            Put(p, ShelfFont(l.display, 19, 0.04), ShelfLeft, WizardTop + 60, QStringLiteral("NO OPEN WINDOWS"), l.muted);
        }
        Put(p, small, ShelfLeft, bottom - 14, QStringLiteral("%1 %2%3").arg(count).arg(count == 1 ? QStringLiteral("WINDOW") : QStringLiteral("WINDOWS"))
                .arg(w.helper_asking ? (OcrHelper::Instance().Starting() ? QStringLiteral(" · STARTING THE OCR HELPER…") : QStringLiteral(" · CONNECTING TO THE OCR HELPER…")) : w.helper_ok ? QStringLiteral(" · OCR HELPER CONNECTED") : QString()), l.muted);
    } else if (w.step == Wizard::Area) {
        // Fit the captured window image in the left column, dimming everything outside the
        // OCR capture boxes and highlighting the active box with a corner handle.
        const QRectF room(ShelfLeft, WizardTop + 4, WizardSide - 40 - ShelfLeft, bottom - WizardTop - 4);
        QRectF box = room;
        if (!w.picture.isNull()) {
            const double scale = std::min(room.width() / w.picture.width(), room.height() / w.picture.height());
            box = QRectF(room.left(), room.top(), w.picture.width() * scale, w.picture.height() * scale);
            p.drawImage(box, w.picture);
        } else {
            p.fillRect(box, l.raised);
            Put(p, tiny, box.center().x(), box.center().y(), QStringLiteral("NO PICTURE OF THE WINDOW"), l.muted, 2);
        }
        w.picture_box = box;
        const auto on_sheet = [&](const QRectF& share) {
            return QRectF(box.left() + share.x() * box.width(), box.top() + share.y() * box.height(), share.width() * box.width(), share.height() * box.height());
        };
        const QRectF area = on_sheet(w.Rect());
        QPainterPath boxes_path;
        for (const Lines::Box& each : w.boxes) {
            boxes_path.addRect(on_sheet(each.rect));
        }
        QPainterPath outside;
        outside.addRect(box);
        outside = outside.subtracted(boxes_path);
        p.fillPath(outside, Faded(l.ground, 0.62));
        p.setPen(QPen(l.rule, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        // Draw each OCR box with its label; highlight the active box and use a dashed border
        // for on-request boxes.
        const auto kind_of = [&](int i) {
            return i == 0 ? QStringLiteral("MAIN") : w.boxes[i].ask ? QStringLiteral("ON REQUEST") : QStringLiteral("EXTRA");
        };
        for (int i = 0; i < w.boxes.size(); ++i) {
            const bool on = i == w.box;
            const QRectF each = on_sheet(w.boxes[i].rect);
            QPen edge(on ? l.accent : l.ink, on ? 1.5 : 1);
            if (w.boxes[i].ask) {
                edge.setStyle(Qt::DashLine);
            }
            p.setPen(edge);
            p.drawRect(each);
            Put(p, tiny, each.left(), each.top() - 8 < box.top() + 10 ? each.bottom() + 16 : each.top() - 8,
                w.boxes.size() > 1 ? QStringLiteral("%1  %2").arg(i + 1).arg(kind_of(i)) : kind_of(i), on ? l.accent : l.ink);
        }
        p.fillRect(QRectF(w.sizing ? area.right() - 4 : area.left() - 4, w.sizing ? area.bottom() - 4 : area.top() - 4, 8, 8), l.accent);

        const auto percent = [](double v) { return QStringLiteral("%1").arg(static_cast<int>(std::lround(v * 100)), 2, 10, QLatin1Char('0')); };
        const double after = facts(WizardTop + 27, {{w.core ? QStringLiteral("GAME") : QStringLiteral("WINDOW"), w.window.title.toUpper()},
                                                    {QStringLiteral("TEXT AREA"), QStringLiteral("%1 OF %2 · %3").arg(w.box + 1).arg(w.boxes.size()).arg(kind_of(w.box))},
                                                    {QStringLiteral("PICTURE"), w.picture.isNull() ? QStringLiteral("NONE") : QStringLiteral("%1 × %2").arg(w.picture.width()).arg(w.picture.height())},
                                                    {QStringLiteral("PLACE"), QStringLiteral("X %1  Y %2  W %3  H %4").arg(percent(w.Rect().x()), percent(w.Rect().y()), percent(w.Rect().width()), percent(w.Rect().height()))},
                                                    {QStringLiteral("ARROWS"), w.sizing ? QStringLiteral("RESIZE") : QStringLiteral("MOVE")}});
        shelf_hits.append({QRectF(WizardSide, after - 49, ShelfRight - WizardSide, 30), 24, 0});
        // Clickable shortcuts for adding, cycling, and removing OCR boxes.
        {
            double at = WizardSide;
            const QPair<QString, int> words[] = {{QStringLiteral("N ADD AREA"), Qt::Key_N}, {QStringLiteral("M ADD ON REQUEST"), Qt::Key_M},
                                                 {QStringLiteral("TAB NEXT"), Qt::Key_Tab}, {QStringLiteral("X REMOVE"), Qt::Key_X}};
            for (const auto& word : words) {
                const bool can = word.second == Qt::Key_X ? w.box > 0 : word.second == Qt::Key_Tab ? w.boxes.size() > 1 : w.boxes.size() < 8;
                const double wide = Put(p, tiny, at, after + 4, word.first, can ? Mix(l.muted, l.ink, Ease(26, word.second & 0xffff, ShelfHovered(26, word.second))) : Faded(l.muted, 0.45));
                shelf_hits.append({QRectF(at - 4, after - 12, wide + 8, 24), 26, word.second});
                at += wide + 16;
            }
        }
        // Live OCR test result for the active capture box.
        Put(p, tiny, WizardSide, after + 36, QStringLiteral("READ"), l.muted);
        const QRectF said(WizardSide, after + 50, ShelfRight - WizardSide, key.top() - after - 68);
        if (w.read_ok && !w.read.isEmpty()) {
            Wrapped(p, ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 19), said, w.read, l.ink);
        } else {
            const QString state = w.read_ok ? QStringLiteral("NO JAPANESE TEXT FOUND IN THIS AREA")
                                  : !w.read.isEmpty() ? Capitals(w.read)
                                  : w.client.Taken() == 0 ? Capitals(w.client.Said()) : QStringLiteral("READING…");
            Wrapped(p, body, said, state, l.muted);
        }
    } else if (w.step == Wizard::Name) {
        // Title name input field and filtered list of known title records.
        const bool japanese = HasJapanese(w.name);
        Field(p, l, japanese ? ShelfFont(l.text, 30) : ShelfFont(l.display, 24, 0.02), ShelfLeft, WizardTop + 52, table_width, japanese ? w.name : w.name.toUpper(),
              QStringLiteral("NAME"), w.suggestion < 0);
        const QString key_of = RecordNamed(w.name.trimmed());
        const QList<NamedRecord> like = RecordsLike(w.typed);
        double y = WizardTop + 118;
        Put(p, tiny, ShelfLeft, y - 30, like.isEmpty() ? QStringLiteral("NO KNOWN GAME WITH THIS NAME") : QStringLiteral("KNOWN GAMES · %1").arg(like.size()), l.muted);
        const int shown = 8;
        const int first = std::clamp(w.suggestion - shown / 2, 0, std::max(0, static_cast<int>(like.size()) - shown));
        if (!like.isEmpty()) {
            p.fillRect(QRectF(ShelfLeft, y - 22, table_width, 1), l.rule);
        }
        const QFont own = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 13.5);
        for (int i = first; i < std::min<int>(like.size(), first + shown); ++i) {
            const bool on = i == w.suggestion;
            const bool exact = like[i].key == key_of;
            const double lit = Ease(23, i, ShelfHovered(23, i));
            if (on || lit > 0) {
                p.fillRect(QRectF(ShelfLeft, y - 21, 3, 33), on ? l.accent : Faded(l.accent, 0.4 * lit));
            }
            const QString english = like[i].english.isEmpty() ? like[i].title : like[i].english;
            const double room = table_width - 16 - 300;
            if (HasJapanese(english)) {
                Put(p, name_face, ShelfLeft + 16, y, Paint::Fit(english, name_face, room), on || exact ? l.ink : Mix(Faded(l.ink, 0.62), l.ink, lit));
            } else {
                const QFont face = ShelfFont(l.display, 11.5, 0.05);
                Put(p, face, ShelfLeft + 16, y - 1, Paint::Fit(english.toUpper(), face, room), on || exact ? l.ink : Mix(Faded(l.ink, 0.62), l.ink, lit));
            }
            if (!like[i].english.isEmpty()) {
                Put(p, own, ShelfLeft + table_width, y, Paint::Fit(like[i].title, own, 280), l.muted, 1);
            }
            p.fillRect(QRectF(ShelfLeft, y + 12, table_width, 1), l.rule);
            shelf_hits.append({QRectF(ShelfLeft, y - 22, table_width, 34), 23, i});
            y += 34;
        }
        // Right-column summary of the title to be added.
        int more = 0;
        if (!key_of.isEmpty()) {
            CastOf(key_of, 0, &more);
        }
        QString english_of;
        for (const NamedRecord& record : AllRecords()) {
            if (record.key == key_of) {
                english_of = record.english;
            }
        }
        QList<QPair<QString, QString>> known{
            {QStringLiteral("TEXT FROM"), w.door == 1 && w.by_ocr ? QStringLiteral("OCR · WINDOW") : HookReadBy()}};
        if (w.door == 1 && w.by_ocr) {
            known.append({QStringLiteral("WINDOW"), w.window.title.toUpper()});
        } else if (const QString program = HookProgram(); !program.isEmpty()) {
            known.append({QStringLiteral("PROGRAM"), program.toUpper()});
        }
        known.append({QStringLiteral("KNOWN GAME"), key_of.isEmpty() ? QStringLiteral("NO") : QStringLiteral("YES")});
        if (!key_of.isEmpty()) {
            known.append({QStringLiteral("DISPLAY NAME"), english_of.isEmpty() ? QStringLiteral("AS ENTERED") : english_of.toUpper()});
            known.append({QStringLiteral("CHARACTER NAMES"), more > 0 ? QString::number(more) : QStringLiteral("NONE YET")});
        }
        const double after = facts(WizardTop + 27, known);
        if (key_of.isEmpty() && !w.name.trimmed().isEmpty()) {
            Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, 80),
                    QStringLiteral("NOT A KNOWN GAME: ITS CHARACTERS' NAMES WON'T BE LOOKED UP. CHOOSE ONE FROM THE LIST IF YOURS IS THERE."), l.muted);
        }
    }

    p.restore();
    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    if (!notice.isEmpty()) {
        const QFont say = ShelfFont(l.text, 14);
        Put(p, say, SheetW / 2, 676, Paint::Fit(notice, say, ShelfRight - ShelfLeft), l.ink, 2);
        return;
    }
    PutFoot(p, tiny, keys);
}
