// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Add Game setup wizard. Opened from the shelf or Settings,
// presenting side-by-side entry doors: A for games a Furoshiki script reads (a folder of games,
// one game file, or a supported PC game a PC core plays), B for a text hook or OCR (a game window,
// or a console game without a script), C for an external texthooker (WebSocket or clipboard). Each
// door steps through its configuration (such as window selection, OCR area selection with live
// test reads, or hooking) and title naming matched against known title records before adding the
// game to the shelf.
// Supports both gamepad and pointer navigation; a keyboard is only needed for custom names or an
// OCR service's address.
// Part of home_window.cpp, included after shelf_page.inc inside namespace Home.

struct HomeWindow::Wizard {
    enum Step { Doors, Console, Hook, Ocr, Window, Area, Name, Script, Program, Thread, Match, Way, Game, CoreHook, Furoshiki, Kind, Found };
    Step step{Doors};
    /// The way in use: 0 a Furoshiki script, 1 a text hook or OCR, 2 a texthooker. Set when a
    /// door is taken; `shown` is the door chosen on the first step (A to C).
    int door{};
    int shown{};
    // Door A's folder, added while its games are looked at (Found): taken back unless kept.
    QString found_folder, found_console;
    bool found_new{};       ///< The folder was not one of the console's folders before
    QSet<QString> found_before; ///< The library's games in it before it was added
    bool ocr_only{}; ///< True when opened only to choose the OCR engine (or the service's address)
    /// First-run welcome flow state (welcome_page.inc): active step and whether to open Add Game
    /// after finishing.
    bool welcome{};
    int welcome_step{};
    bool welcome_add{};
    bool welcome_dict_started{};
    bool welcome_cores_started{};
    bool service{};     ///< True when configuring a remote OCR service rather than an engine built in
    /// True when selecting an OCR area for a running emulator core (AskCoreArea), keeping its
    /// captured frame and returning to the game on accept or cancel.
    bool core{};
    /// With `core`: a game script reads the game too. Every area may then be read only on
    /// request, the first included (R), and the first may be removed.
    bool core_script{};
    std::function<void(bool, const QList<Lines::Box>&)> core_done;
    /// With `core`: the game is a window of its own, pictured again as it goes on.
    bool live{};
    std::function<void()> left; ///< Called once when the wizard closes (AskEngine)
    int row{};
    // OCR settings, the service's last connection test, and the engine step: the engine in hand
    // (`field`, an index of WizardEngines()) and its download.
    Lines::OcrSettings ocr;
    int field{};
    QPointer<OcrEngines::Download> download;
    QStringList download_queue; ///< Engines still to download for the chosen one
    qint64 download_done{}, download_total{};
    QString engine_said;
    QString ocr_said;
    bool ocr_ok{}, ocr_asking{}, ocr_then_on{};
    bool ocr_seen{}; ///< True if the OCR step was visited in this flow (affects step count)
    bool ocr_failed{}; ///< True after a connection test fails
    /// The source and token fields are the OCR service's.
    [[nodiscard]] bool MoreFields() const {
        return service;
    }
    // External texthooker WebSocket address (Door C).
    QString address;
    // Discovered local windows and their thumbnails (Door B).
    QList<Windows::Entry> windows;
    QList<Windows::Shot> shots; ///< Each window's picture, in the order of `windows`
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
    // The area moved and sized with a controller (../shared/ocr/area_pad.h).
    Ocr::AreaPad pad;
    uint32_t pad_held{~0U}; ///< By SDL's number; what is held as the step opens does nothing
    qint64 pad_at{};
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

const char* const DoorLetters[] = {"A", "B", "C"};
const char* const DoorNames[] = {"FUROSHIKI SCRIPT", "HOOK OR OCR", "TEXTHOOKER"};
constexpr int DoorCount = 3;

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


constexpr double WizardTop = 196;     // Top offset below the step heading
constexpr double WizardSide = 850;    // Left edge of the right-hand summary and action column
constexpr int WindowColumns = 4, WindowRows = 2;

/// The first row of windows shown, with the chosen window's row in view.
int FirstWindowRow(int chosen) {
    return std::max(0, chosen / WindowColumns - (WindowRows - 1));
}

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
    const bool ocr_only = only != 0;
    auto made = std::make_shared<Wizard>();
    const Lines::Sources sources = Lines::Load(SharedFolder());
    made->ocr = sources.ocr;
    // The OCR service's step or the engine's, by the caller's argument or where OCR runs now.
    made->service = only == 2 || (only == 0 && OcrWhere(made->ocr) == Lines::OcrOnService);
    made->address = sources.address;
    made->ocr_only = ocr_only;
    made->step = ocr_only ? Wizard::Ocr : Wizard::Doors;
    if (ocr_only && !made->service) {
        // The engine in use is the one in hand (WizardGo does the same on the way to this step).
        const QString chosen = OcrEngines::Chosen(made->ocr.builtin_engine);
        made->field = std::max(0, static_cast<int>(WizardEngines().indexOf(chosen)));
    }
    made->door = ocr_only ? 1 : 0;
    made->client.Set(OcrInUse(made->ocr));
    Wizard* w = made.get();
    connect(&w->client, &OcrClient::Answered, this, [this, w](bool ok, const QString& what) {
        if (wizard.get() != w) {
            return;
        }
        w->ocr_asking = false;
        w->ocr_ok = ok;
        // Only mark OCR as failed if a configured endpoint failed to respond.
        w->ocr_failed = w->ocr_failed || (!ok && w->client.Configured());
        w->ocr_said = ok ? QStringLiteral("CONNECTED · %1").arg(Capitals(what)) : w->client.Configured() ? Capitals(w->client.Said()) : QString();
        if (w->step == Wizard::Ocr && ok && w->ocr_then_on) {
            sounds.Play(Sound::Select);
            if (w->ocr_only) {
                CloseWizard();
                Say(w->service ? QStringLiteral("Connected to the OCR service at %1").arg(w->client.Using().address)
                               : QStringLiteral("OCR reads with %1").arg(LocalOcr::EngineName(w->ocr.builtin_engine)));
                return;
            }
            WizardGo(w->window.title.isEmpty() ? Wizard::Window : Wizard::Area);
        }
        w->ocr_then_on = false;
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

void HomeWindow::AskCoreArea(const QString& title, const QImage& picture, const QList<Lines::Box>& boxes, bool scripted,
                             std::function<void(bool, const QList<Lines::Box>&)> done) {
    if (!shelf_on) {
        SetShelf(true, false);
    }
    OpenWizard();
    Wizard& w = *wizard;
    w.core = true;
    w.core_script = scripted;
    w.core_done = std::move(done);
    w.by_ocr = true;
    w.window.title = title;
    if (!boxes.isEmpty() && boxes.first().rect.isValid()) {
        w.boxes = boxes;
        if (!scripted) {
            w.boxes[0].ask = false;
        }
    } else if (scripted && !w.boxes.isEmpty()) {
        // The script reads the dialogue: a new area is for what it does not (a menu, a
        // description), read when asked for.
        w.boxes[0].ask = true;
    }
    // The OCR engine is chosen first where none can read yet.
    const bool reads = w.client.Configured() && (!w.client.BuiltIn() || LocalOcr::Ready(nullptr, w.ocr.builtin_engine));
    WizardGo(reads ? Wizard::Area : Wizard::Ocr);
    w.picture = picture;
}

void HomeWindow::AskWindowArea(const Windows::Entry& window, const QList<Lines::Box>& boxes,
                               std::function<void(bool, const QList<Lines::Box>&)> done) {
    AskCoreArea(window.title, Windows::Grab(window), boxes, false, std::move(done));
    wizard->window = window;
    wizard->live = true;
}

void HomeWindow::AskEngine(const QString& engine, std::function<void()> done) {
    if (!shelf_on) {
        SetShelf(true, false);
    }
    OpenWizard(1);
    wizard->left = std::move(done);
    const int at = static_cast<int>(WizardEngines().indexOf(engine));
    if (at < 0) {
        CloseWizard();
        return;
    }
    wizard->field = at;
    WizardUseEngine();
}

void HomeWindow::LeaveStep() {
    if (wizard && wizard->download) {
        wizard->download->Cancel();
    }
    CloseWizard();
}

QString HomeWindow::EngineNeeds(const QString& id) {
    if (LocalOcr::Ready(nullptr, id)) {
        return {};
    }
    if (id == OcrEngines::OneOcr) {
        return QStringLiteral("Copy from the Snipping Tool");
    }
    const QList<OcrEngines::Engine> engines = OcrEngines::List();
    const OcrEngines::Engine* engine = OcrEngines::Find(engines, id);
    return QStringLiteral("Download · %1 MB").arg(qMax<qint64>(1, qRound64((engine ? engine->Size() : 0) / 1048576.0)));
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
    if (wizard && wizard->left) {
        const auto left = std::move(wizard->left);
        wizard->left = nullptr;
        left();
    }
}

void HomeWindow::WizardGo(int to) {
    Wizard& w = *wizard;
    const qint64 now = clock.elapsed();
    w.step = static_cast<Wizard::Step>(to);
    switch (w.step) {
    case Wizard::Window:
        w.listed_at = -100000;
        w.ocr_asking = true;
        w.client.Set(OcrInUse(w.ocr));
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
    case Wizard::Ocr:
        w.ocr_seen = true;
        if (w.service) {
            w.field = w.ocr.service_address.isEmpty() ? 0 : w.ocr.service_token.isEmpty() ? 2 : 0;
        } else {
            const QString chosen = OcrEngines::Chosen(w.ocr.builtin_engine);
            w.field = std::max(0, static_cast<int>(WizardEngines().indexOf(chosen)));
            w.engine_said.clear();
        }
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
        // Refresh the list of open windows. Their pictures are taken below, one at a time.
        w.listed_at = now;
        const QString chosen = w.row < w.windows.size() ? w.windows[w.row].title : QString();
        const quintptr chosen_handle = w.row < w.windows.size() ? w.windows[w.row].handle : 0;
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
        QList<qint64> owners;
        for (const Hooks::Program& program : w.window_programs) {
            owners.append(program.pid);
        }
        w.shots = Windows::CarryPictures(w.shots, w.windows, owners);
        // Keep the window in hand by its handle (a title may change as the game runs), else by its title.
        int row = -1;
        for (int i = 0; i < w.windows.size(); ++i) {
            if (chosen_handle != 0 && w.windows[i].handle == chosen_handle) {
                row = i;
                break;
            }
            if (!chosen.isEmpty() && w.windows[i].title == chosen) {
                row = i;
            }
        }
        w.row = std::clamp(row >= 0 ? row : w.row, 0, std::max(0, static_cast<int>(w.windows.size()) - 1));
        update();
    }
    if (w.step == Wizard::Window) {
        // One picture a step, of the windows in view alone: each about every 800 ms.
        const int first = FirstWindowRow(w.row) * WindowColumns;
        if (const int next = Windows::NextToPicture(w.shots, w.row, first, first + WindowRows * WindowColumns, now, 800); next >= 0) {
            Windows::Shot& shot = w.shots[next];
            const bool can = shot.window.handle != 0 || !shot.window.file.isEmpty();
            const QImage picture = can ? Windows::Grab(shot.window) : QImage();
            shot.picture = picture.isNull() ? picture : picture.scaled(640, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            shot.at = now;
            update();
        }
    }
    if (w.step == Wizard::Area && w.core && !w.live) {
        // The emulator is paused behind the wizard; resend its captured frame periodically
        // so that the OCR client stays synced with it.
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
    } else if (w.step == Wizard::Ocr && w.service) {
        into = w.field == 0 ? &w.ocr.service_address : w.field == 1 ? &w.ocr.service_source : &w.ocr.service_token;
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
    if (w.step == Wizard::Ocr) {
        w.ocr_said.clear();
        w.ocr_ok = false;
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
        // The door shown (A to C): a script, a text hook or OCR, or an external texthooker.
        w.door = w.shown;
        if (w.shown == 0) {
            if (consoles.isEmpty()) {
                sounds.Play(Sound::Select);
                CloseWizard();
                ShowCores();
                return;
            }
            WizardGo(Wizard::Furoshiki);
        } else if (w.shown == 2) {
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
            WizardFolder(pc[at].console, pc[at].name);
        }
        return;
    }
    case Wizard::Kind:
        // A game window (hooked or OCR), or a console game without a script (by OCR or text hook).
        sounds.Play(Sound::Select);
        if (w.row == 0) {
            w.window = {};
            w.game = {};
            WizardGo(Wizard::Window);
        } else if (w.row == 1) {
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
    case Wizard::Ocr: {
        if (w.service) {
            // Validate and save remote OCR service settings (blank address uses the built-in default).
            const QString typed = w.ocr.service_address.trimmed();
            const QString address = Lines::CleanServiceAddress(typed);
            if (address.isEmpty() && (!typed.isEmpty() || KnownOcrService().isEmpty())) {
                sounds.Play(Sound::Refuse);
                w.ocr_said = QStringLiteral("ENTER AN ADDRESS SUCH AS http://127.0.0.1:8794");
                w.field = 0;
                update();
                return;
            }
            w.ocr.service_address = address;
            w.ocr.service_source = w.ocr.service_source.trimmed().isEmpty() ? QStringLiteral("furoshiki") : w.ocr.service_source.trimmed();
            w.ocr.service_token = w.ocr.service_token.trimmed();
            w.ocr.where = Lines::OcrOnService; // activate the remote OCR service
            Lines::Sources sources = Lines::Load(SharedFolder());
            sources.ocr = w.ocr;
            if (!Lines::Save(SharedFolder(), sources)) {
                sounds.Play(Sound::Refuse);
                Say(QStringLiteral("Couldn't save the OCR service's settings. Check that Furoshiki's data folder can be written"));
                return;
            }
            w.client.Set(OcrInUse(w.ocr));
            w.ocr_asking = true;
            w.ocr_then_on = true;
            w.ocr_said.clear();
            w.client.Ask();
            Changed();
            return;
        }
        WizardUseEngine();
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
        // Hook the window where its program is known (with OCR offered in Match), else OCR directly.
        if (w.game.name.isEmpty()) {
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
            const Lines::Sources sources = Lines::Load(SharedFolder());
            for (const Lines::Title& added : sources.titles) {
                if (added.id == id && core_player) {
                    core_player(Lines::AppKey, Lines::PathOf(added));
                    break;
                }
            }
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
    case Wizard::Ocr:
        if (w.download) {
            w.download->Cancel();
            return;
        }
        if (w.ocr_only || w.core) {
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
        w.row = w.step == Wizard::Window ? 0 : w.step == Wizard::Game ? 1 : 2;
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
    // An engine built in that can't read yet is chosen, downloaded or set up first.
    const bool reads = w.client.Configured() && (!w.client.BuiltIn() || LocalOcr::Ready(nullptr, w.ocr.builtin_engine));
    WizardGo(reads ? Wizard::Area : Wizard::Ocr);
}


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
            games.append({name, core.isEmpty() ? QStringLiteral("PC") : core.toUpper(), game.console, game.in_library});
        }
    }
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

namespace {

/// A controller's buttons by SDL's numbers (SDL_GameControllerButton), by place.
namespace PadButton {
enum : int { South = 0, East = 1, West = 2, North = 3, Select = 4, Start = 6, L1 = 9, R1 = 10, Up = 11, Down = 12, Left = 13, Right = 14 };
}

} // namespace

bool HomeWindow::AreaPadOn() const {
    return wizard_on && wizard && !wizard->welcome && wizard->step == Wizard::Area;
}

void HomeWindow::AreaPad(uint32_t buttons, float left_x, float left_y, float right_x, float right_y) {
    if (!AreaPadOn()) {
        return;
    }
    Wizard& w = *wizard;
    const qint64 now = clock.elapsed();
    const auto down = [&](int button) { return (buttons & (1U << button)) != 0; };
    const auto pressed = [&](int button) { return down(button) && (w.pad_held & (1U << button)) == 0; };
    const bool back = pressed(PadButton::East), use = pressed(PadButton::South) || pressed(PadButton::Start);
    const bool previous = pressed(PadButton::L1), next = pressed(PadButton::R1);
    const bool fresh = pressed(PadButton::West), ask = pressed(PadButton::North), remove = pressed(PadButton::Select);
    w.pad_held = buttons;

    Ocr::AreaPad::Input input;
    input.move_x = left_x;
    input.move_y = left_y;
    input.size_x = right_x;
    input.size_y = right_y;
    input.pad_x = (down(PadButton::Right) ? 1 : 0) - (down(PadButton::Left) ? 1 : 0);
    input.pad_y = (down(PadButton::Down) ? 1 : 0) - (down(PadButton::Up) ? 1 : 0);
    const QRectF rect = w.Rect();
    Ocr::AreaBox area{static_cast<float>(rect.x()), static_cast<float>(rect.y()), static_cast<float>(rect.width()), static_cast<float>(rect.height())};
    const float seconds = w.pad_at > 0 ? static_cast<float>(now - w.pad_at) / 1000.0F : 0.0F;
    const float aspect = w.picture.height() > 0 ? static_cast<float>(w.picture.width()) / static_cast<float>(w.picture.height()) : 1.0F;
    const bool changed = w.pad.Step(input, seconds, aspect, area);
    w.pad_at = now;
    if (changed) {
        WizardArea(QRectF(area.x, area.y, area.width, area.height));
        update();
    }

    if (back) {
        WizardBack();
    } else if (use) {
        WizardAccept();
    } else if (previous || next) {
        const int count = static_cast<int>(w.boxes.size());
        if (count > 1) {
            w.box = (w.box + (next ? 1 : count - 1)) % count;
            w.read_stale = true;
            w.read_ok = false;
            w.read.clear();
            w.area_at = now - 600;
            sounds.Play(Sound::Tab);
            update();
        }
    } else if (fresh) {
        WizardKey(w.core_script ? Qt::Key_M : Qt::Key_N);
    } else if (ask) {
        WizardKey(Qt::Key_R);
    } else if (remove) {
        WizardKey(Qt::Key_X);
    }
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
    const bool types = w.step == Wizard::Name || w.step == Wizard::Ocr;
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
            move(w.row, by, 3);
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
    case Wizard::Ocr:
        if (along && !w.download) {
            move(w.field, by, w.service ? 3 : static_cast<int>(WizardEngines().size()));
            w.engine_said.clear();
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
        } else if (key == Qt::Key_R && (w.box > 0 || w.core_script)) {
            // R: the area in hand read by itself or only on request (the first only beside a script).
            w.boxes[w.box].ask = !w.boxes[w.box].ask;
            sounds.Play(Sound::Tab);
            update();
        } else if (key == Qt::Key_N || key == Qt::Key_M || key == Qt::Key_Tab || key == Qt::Key_Delete || key == Qt::Key_X) {
            // Manage OCR capture boxes: N adds an automatic extra box, M adds an on-request box,
            // Tab cycles the active box, and X/Delete removes the active extra box (not box 0,
            // unless a script reads the game too and another box is left).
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
            } else if (w.box > 0 || (w.core_script && count > 1)) {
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
            int& chosen = w.welcome ? w.row : w.step == Wizard::Doors ? w.shown : w.step == Wizard::Ocr ? w.field : w.row;
            if (chosen == hit.index && (w.step != Wizard::Ocr || !w.service)) {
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

void HomeWindow::SetOcrService(const QString& address, const QString& source, const QString& token) {
    Lines::Sources sources = Lines::Load(SharedFolder());
    sources.ocr.service_address = Lines::CleanServiceAddress(address);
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
    sources.ocr.where = service ? Lines::OcrOnService : Lines::OcrBuiltIn;
    Lines::Save(SharedFolder(), sources);
    const Lines::OcrSettings use = OcrInUse(sources.ocr);
    Say(service && use.address.isEmpty() ? QStringLiteral("Set up the OCR service first, in Settings › OCR")
                                         : QStringLiteral("OCR runs on %1").arg(service ? use.address : QStringLiteral("this computer")));
    Changed();
}

namespace {

/// Whether an engine of the wizard's list can read now.
bool WizardEngineReady(const QString& id) {
    return LocalOcr::Ready(nullptr, id);
}

} // namespace

QStringList HomeWindow::WizardEngines() const {
    QStringList out;
    for (const QString& id : {OcrEngines::MeikiOcr, OcrEngines::Vocr, OcrEngines::ScreenAi, OcrEngines::OneOcr, OcrEngines::GoogleLens}) {
        if (OcrEngines::Offered(id)) {
            out.append(id);
        }
    }
    return out;
}

QString HomeWindow::WizardEngineState(const QString& id) const {
    if (id == OcrEngines::GoogleLens) {
        return QStringLiteral("NOTHING TO DOWNLOAD · SENDS EACH TEXT AREA TO GOOGLE");
    }
    if (id == OcrEngines::OneOcr) {
        return OcrEngines::Installed(id) ? QStringLiteral("SET UP") : QStringLiteral("COPIED FROM THE SNIPPING TOOL");
    }
    if (WizardEngineReady(id)) {
        return QStringLiteral("DOWNLOADED");
    }
    const QList<OcrEngines::Engine> engines = OcrEngines::List();
    const OcrEngines::Engine* engine = OcrEngines::Find(engines, id);
    const qint64 bytes = engine ? engine->Size() : 0;
    return QStringLiteral("DOWNLOAD · %1 MB").arg(qMax<qint64>(1, qRound64(bytes / 1048576.0)));
}

void HomeWindow::WizardUseEngine() {
    if (!wizard || wizard->download) {
        return;
    }
    Wizard& w = *wizard;
    const QString id = WizardEngines().value(w.field);
    if (id.isEmpty()) {
        sounds.Play(Sound::Refuse);
        return;
    }
    const QString builtin = id;
    w.ocr.where = Lines::OcrBuiltIn;
    w.ocr.builtin_engine = builtin;
    Lines::Sources sources = Lines::Load(SharedFolder());
    sources.ocr.where = Lines::OcrBuiltIn;
    sources.ocr.builtin_engine = builtin;
    if (!Lines::Save(SharedFolder(), sources)) {
        sounds.Play(Sound::Refuse);
        Say(QStringLiteral("Couldn't save the OCR settings. Check that Furoshiki's data folder can be written"));
        return;
    }
    LocalOcr::UseReader(builtin);
    Changed();
    auto go_on = [this] {
        if (!wizard) {
            return;
        }
        Wizard& now = *wizard;
        LocalOcr::Reset();
        now.client.Set(OcrInUse(now.ocr));
        now.ocr_ok = true;
        sounds.Play(Sound::Select);
        if (now.ocr_only) {
            CloseWizard();
            Say(QStringLiteral("OCR reads with %1").arg(LocalOcr::EngineName(now.ocr.builtin_engine)));
            return;
        }
        WizardGo(now.window.title.isEmpty() && !now.core ? Wizard::Window : Wizard::Area);
    };
    if (WizardEngineReady(id)) {
        go_on();
        return;
    }
    if (id == OcrEngines::OneOcr) {
        QString error;
        if (!OcrEngines::CopyOneOcr(&error)) {
            sounds.Play(Sound::Refuse);
            w.engine_said = error.toUpper();
            update();
            return;
        }
        go_on();
        return;
    }
    w.download_queue.clear();
    if (!OcrEngines::Installed(id)) {
        w.download_queue.append(id);
    }
    sounds.Play(Sound::Select);
    w.engine_said.clear();
    WizardNextDownload(go_on);
}

void HomeWindow::WizardNextDownload(std::function<void()> then) {
    if (!wizard) {
        return;
    }
    Wizard& w = *wizard;
    if (w.download_queue.isEmpty()) {
        then();
        return;
    }
    const QList<OcrEngines::Engine> engines = OcrEngines::List();
    const OcrEngines::Engine* engine = OcrEngines::Find(engines, w.download_queue.takeFirst());
    if (!engine) {
        sounds.Play(Sound::Refuse);
        w.engine_said = QStringLiteral("THIS ENGINE CAN'T BE DOWNLOADED FOR THIS COMPUTER");
        update();
        return;
    }
    auto* made = new OcrEngines::Download(*engine, this);
    w.download = made;
    w.download_done = 0;
    w.download_total = engine->Size();
    Wizard* mine = wizard.get();
    connect(made, &OcrEngines::Download::Progress, this, [this, mine](qint64 done, qint64 total) {
        if (wizard.get() == mine) {
            mine->download_done = done;
            mine->download_total = total;
            update();
        }
    });
    connect(made, &OcrEngines::Download::Finished, this, [this, mine, made, then](bool ok, const QString& error) {
        made->deleteLater();
        if (wizard.get() != mine) {
            return;
        }
        mine->download = nullptr;
        if (!ok) {
            mine->download_queue.clear();
            if (!error.isEmpty()) {
                sounds.Play(Sound::Refuse);
            }
            mine->engine_said = error.isEmpty() ? QString() : error.toUpper();
            update();
            return;
        }
        WizardNextDownload(then);
    });
    made->Start();
    update();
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
    const bool window_way = w.door == 1 && (w.step == Wizard::Window || w.step == Wizard::Ocr || w.step == Wizard::Area || w.step == Wizard::Name);
    int steps = w.step == Wizard::Doors || w.door == 0 ? 3 : !window_way && w.step != Wizard::Kind ? 3 : HookStepCount();
    int step = w.step == Wizard::Doors ? 1 : w.step == Wizard::Furoshiki || w.step == Wizard::Kind ? 2 : w.step == Wizard::Name ? steps
               : w.step == Wizard::Window || w.step == Wizard::Found || w.step == Wizard::Console || w.step == Wizard::Game ? 3 : 4;
    if (w.door == 1 && (w.step == Wizard::Ocr || w.step == Wizard::Area || (w.step == Wizard::Name && w.by_ocr))) {
        // Window OCR step count: doors, kind, window, optional match step (if process known
        // and hooking was offered), optional OCR setup step, OCR area, and title name.
        const int before = 3 + (w.game.name.isEmpty() ? 0 : 1), ocr_step = w.ocr_seen ? 1 : 0;
        steps = before + ocr_step + 2;
        step = w.step == Wizard::Ocr ? before + 1 : w.step == Wizard::Area ? before + ocr_step + 1 : steps;
    }
    double x = ShelfLeft;
    x += Put(p, small, x, 49, QStringLiteral("‹  LIBRARY"), Mix(l.muted, l.ink, Ease(20, 0, ShelfHovered(20, 0))));
    x += Put(p, small, x, 49, QStringLiteral(" · "), l.muted);
    x += Put(p, small, x, 49, w.core ? QStringLiteral("TEXT AREA") : w.ocr_only ? (w.service ? QStringLiteral("OCR SERVICE") : QStringLiteral("OCR ENGINE")) : QStringLiteral("ADD GAME"), l.ink);
    double right = ShelfRight;
    right -= Put(p, small, right, 49, shelf_minute, l.ink, 1);
    if (!w.ocr_only && !w.core) {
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
        // No question here: the doors say it themselves, and the head already says ADD GAME.
        keys = QStringLiteral("← → CHOOSE   ENTER NEXT   ESC BACK");
        break;
    case Wizard::Furoshiki: {
        question = QStringLiteral("WHERE ARE THE GAMES?");
        keys = QStringLiteral("↑ ↓ CHOOSE   ENTER NEXT   ESC BACK");
        key_label = w.row == 1 ? QStringLiteral("CHOOSE FILE") : QStringLiteral("CHOOSE FOLDER");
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
    case Wizard::Ocr:
        if (w.service) {
            question = QStringLiteral("WHERE IS THE OCR SERVICE?");
            keys = QStringLiteral("↑ ↓ FIELD   TYPE OR PASTE   ENTER TEST   ESC BACK");
            key_label = w.ocr_asking ? QStringLiteral("TESTING…") : QStringLiteral("TEST CONNECTION");
        } else {
            const QString id = WizardEngines().value(w.field);
            question = QStringLiteral("WHICH ENGINE READS THE TEXT?");
            keys = w.download ? QStringLiteral("ESC CANCEL") : QStringLiteral("↑ ↓ CHOOSE   ENTER USE   ESC BACK");
            key_label = w.download                           ? QStringLiteral("DOWNLOADING…")
                        : WizardEngineReady(id) ? QStringLiteral("USE")
                        : id == OcrEngines::OneOcr           ? QStringLiteral("SET UP AND USE")
                                                             : QStringLiteral("DOWNLOAD AND USE");
        }
        break;
    case Wizard::Window:
        question = QStringLiteral("WHICH WINDOW?");
        keys = QStringLiteral("← ↑ ↓ → CHOOSE   ENTER NEXT   ESC BACK");
        key_label = QStringLiteral("USE THIS WINDOW");
        break;
    case Wizard::Area:
        question = QStringLiteral("WHERE IS ITS TEXT?");
        keys = QStringLiteral("DRAG OR ← ↑ ↓ → %1   Q E MOVE / RESIZE   SPACE READ AGAIN   ENTER NEXT   ESC BACK").arg(w.sizing ? QStringLiteral("RESIZE") : QStringLiteral("MOVE"));
        if (PadStyle() >= 0) {
            keys = QStringLiteral("PAD-LEFT MOVE   PAD-RIGHT RESIZE   ENTER USE   ESC BACK");
        }
        key_label = QStringLiteral("USE THIS TEXT AREA");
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
    const int mark = w.step == Wizard::Doors ? w.shown : w.step == Wizard::Ocr ? w.field : w.step == Wizard::Name ? w.suggestion : w.row;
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
        // PC games are mentioned only where a PC engine's scripts are offered (none in a public build).
        QList<QPair<QString, QString>> first_facts{{QStringLiteral("CONSOLES"), consoles.isEmpty() ? QStringLiteral("NONE") : QString::number(consoles.size())}};
        if (pc_games > 0) {
            first_facts.append({QStringLiteral("PC GAMES"), QString::number(pc_games)});
        }
        const QString ocr_fact = OcrWhere(sources.ocr) == Lines::OcrOnService
                                     ? QStringLiteral("OCR SERVICE")
                                     : LocalOcr::EngineName(sources.ocr.builtin_engine).toUpper();
        const QList<QPair<QString, QString>> door_facts[] = {
            first_facts,
            {{QStringLiteral("HOOKS"), QStringLiteral("AGENT, LUNAHOOK, TEXTRACTOR")},
             {QStringLiteral("OCR"), ocr_fact}},
            {{QStringLiteral("SOURCES"), QStringLiteral("WEBSOCKET, CLIPBOARD")},
             {QStringLiteral("ADDRESS"), sources.address.isEmpty() ? QStringLiteral("NOT SET") : QUrl(sources.address).authority()}},
        };
        const QString door_about[] = {pc_games > 0 ? QStringLiteral("CONSOLE GAMES AND SUPPORTED PC GAMES") : QStringLiteral("CONSOLE GAMES"),
                                      QStringLiteral("PC GAMES, ANY WINDOW, OR CONSOLE GAMES WITHOUT A SCRIPT"),
                                      QStringLiteral("EXTERNAL TEXTHOOKER OR CLIPBOARD")};
        const ReadBy door_marks[] = {ReadBy::Script, ReadBy::Hook};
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
            if (i < 2) {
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
        if (w.row == 0) {
            known = {{QStringLiteral("TEXT FROM"), QStringLiteral("FUROSHIKI SCRIPT")},
                     {QStringLiteral("SCANS"), QStringLiteral("FOLDER AND SUBFOLDERS")},
                     {QStringLiteral("SYSTEMS"), QStringLiteral("CONSOLES AND PC")}};
        } else if (w.row == 1) {
            known = {{QStringLiteral("TEXT FROM"), QStringLiteral("FUROSHIKI SCRIPT")},
                     {QStringLiteral("ACTION"), QStringLiteral("ADD AND PLAY")},
                     {QStringLiteral("FORMATS"), QStringLiteral("DISC, ROM, OR PC FILE")}};
        } else {
            const PcGame& game = pc[w.row - 2];
            known = {{QStringLiteral("TEXT FROM"), QStringLiteral("FUROSHIKI SCRIPT")},
                     {QStringLiteral("CORE"), game.side},
                     {QStringLiteral("IN LIBRARY"), game.in_library ? QStringLiteral("YES") : QStringLiteral("NO")}};
        }
        facts(WizardTop + 27, known);
    } else if (w.step == Wizard::Kind) {
        w.row = std::clamp(w.row, 0, 2);
        const QList<QPair<QString, QString>> list = {
            {QStringLiteral("Game window"), QStringLiteral("PC GAME OR ANY APP")},
            {QStringLiteral("Console game by OCR"), QStringLiteral("IN AN EMULATOR")},
            {QStringLiteral("Console game by text hook"), QStringLiteral("IN AN EMULATOR")},
        };
        rows(ShelfLeft, table_width, WizardTop + 30, list, w.row, 21);
        QList<QPair<QString, QString>> known;
        if (w.row == 0) {
            known = {{QStringLiteral("TEXT FROM"), QStringLiteral("HOOK OR OCR")},
                     {QStringLiteral("HOOKS"), QStringLiteral("AGENT · LUNAHOOK · TEXTRACTOR")},
                     {QStringLiteral("OCR"), OcrWhere(w.ocr) == Lines::OcrOnService ? QStringLiteral("OCR SERVICE")
                                                                                       : LocalOcr::EngineName(w.ocr.builtin_engine).toUpper()}};
        } else if (w.row == 1) {
            known = {{QStringLiteral("TEXT FROM"), QStringLiteral("OCR")},
                     {QStringLiteral("RUNS ON"), OcrWhere(w.ocr) == Lines::OcrOnService ? QStringLiteral("OCR SERVICE") : QStringLiteral("THIS COMPUTER")}};
        } else {
            known = {{QStringLiteral("TEXT FROM"), QStringLiteral("TEXT HOOK")},
                     {QStringLiteral("HOOKS"), QStringLiteral("AGENT · LUNAHOOK")}};
        }
        const double after = facts(WizardTop + 27, known);
        const QString about_kind =
            w.row == 0 ? QStringLiteral("A TEXT HOOK READS TEXT DIRECTLY FROM A PC GAME'S MEMORY. OCR READS IT FROM THE SCREEN WHEN NO HOOK MATCHES.")
            : w.row == 1 ? QStringLiteral("READS TEXT FROM THE SCREEN FOR ANY CONSOLE GAME WITHOUT A FUROSHIKI SCRIPT.")
                         : QStringLiteral("A TEXT HOOK READS TEXT DIRECTLY FROM THE GAME'S MEMORY USING COMMUNITY HOOKS (AGENT OR LUNAHOOK).");
        Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, key.top() - after - 12), about_kind, l.muted);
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
                                                                                                {QStringLiteral("OCR RUNS ON"), OcrWhere(w.ocr) == Lines::OcrOnService ? QStringLiteral("OCR SERVICE") : QStringLiteral("THIS COMPUTER")}});
        Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, 150),
                w.row == 0 ? QStringLiteral("ADDS EVERY SUPPORTED GAME IN THE FOLDER. GAME SCRIPTS INSTALL AUTOMATICALLY; VIEW OR UPDATE THEM IN SETTINGS › GAME SCRIPTS.")
                           : QStringLiteral("ANY GAME. CHOOSE WHERE ITS TEXT IS ONCE IT RUNS."), l.muted);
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
        const Lines::OcrSettings use = OcrInUse(w.ocr);
        facts(WizardTop + 27, {{QStringLiteral("TEXT FROM"), QStringLiteral("OCR")},
                               {QStringLiteral("GAMES FOUND"), QString::number(count - 1)},
                               {QStringLiteral("RUNS ON"), OcrWhere(w.ocr) == Lines::OcrOnService ? QStringLiteral("OCR SERVICE") : QStringLiteral("THIS COMPUTER")},
                               OcrWhere(w.ocr) == Lines::OcrOnService
                                   ? std::pair<QString, QString>{QStringLiteral("ADDRESS"), use.address.isEmpty() ? QStringLiteral("NOT SET") : QUrl(use.address).authority()}
                                   : std::pair<QString, QString>{QStringLiteral("ENGINE"), LocalOcr::EngineName(w.ocr.builtin_engine).toUpper()}});
    } else if (w.step == Wizard::Ocr && !w.service) {
        // The engines this computer offers: each one's name and what it needs, the one in hand
        // marked; Enter uses it, downloading it or copying it from the Snipping Tool first.
        const QStringList engines = WizardEngines();
        w.field = std::clamp(w.field, 0, std::max(0, static_cast<int>(engines.size()) - 1));
        const QFont name_face = ShelfFont(l.display, 21, 0.03);
        double y = WizardTop + 36;
        for (int i = 0; i < engines.size(); ++i) {
            const bool on = i == w.field;
            if (on) {
                p.fillRect(QRectF(ShelfLeft, y - 16, 3, 50), l.accent);
            }
            Put(p, name_face, ShelfLeft + 16, y + 6, LocalOcr::EngineName(engines[i]).toUpper(), on ? l.ink : l.muted);
            Put(p, tiny, ShelfLeft + 16, y + 26, WizardEngineState(engines[i]), on ? l.ink : l.muted);
            shelf_hits.append({QRectF(ShelfLeft, y - 18, table_width, 54), 21, i});
            y += 62;
        }
        const QString id = engines.value(w.field);
        const QString state = w.download ? (w.download_total > 0 ? QStringLiteral("DOWNLOADING · %1%").arg(qRound(100.0 * w.download_done / w.download_total))
                                                                 : QStringLiteral("DOWNLOADING"))
                              : WizardEngineReady(id) ? QStringLiteral("READY")
                                                                                                      : QStringLiteral("NOT READY");
        const double after = facts(WizardTop + 27, {{QStringLiteral("ENGINE"), LocalOcr::EngineName(id).toUpper()},
                                                    {QStringLiteral("RUNS"), id == OcrEngines::GoogleLens ? QStringLiteral("GOOGLE") : QStringLiteral("LOCAL")},
                                                    {QStringLiteral("STATUS"), state}});
        QString about = id == OcrEngines::GoogleLens ? QStringLiteral("SENDS EACH TEXT AREA TO GOOGLE FOR RECOGNITION. NO DOWNLOAD NEEDED.")
                        : id == OcrEngines::OneOcr   ? QStringLiteral("USES WINDOWS 11'S SNIPPING TOOL OCR ENGINE, COPIED LOCALLY.")
                        : id == OcrEngines::ScreenAi ? QStringLiteral("CHROME'S LOCAL TEXT RECOGNITION ENGINE, DOWNLOADED FROM GOOGLE. RUNS LOCALLY.")
                        : id == OcrEngines::Vocr     ? QStringLiteral("FAST LOCAL OCR FOR HORIZONTAL VISUAL NOVEL DIALOGUE.")
                                                     : QStringLiteral("BUILT FOR HORIZONTAL AND VERTICAL GAME TEXT. RUNS LOCALLY.");
        if (!w.engine_said.isEmpty()) {
            about = w.engine_said;
        }
        Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, key.top() - after - 12), about,
                w.engine_said.isEmpty() ? l.muted : l.accent);
    } else if (w.step == Wizard::Ocr) {
        const QFont field_face = ShelfFont(l.mono, 19, 0.02);
        const QString labels[] = {QStringLiteral("ADDRESS"), QStringLiteral("PICTURE SOURCE"), QStringLiteral("TOKEN")};
        const QString known = KnownOcrService();
        const QString hints[] = {known.isEmpty() ? QStringLiteral("https://host:8794") : known, QStringLiteral("furoshiki"), QStringLiteral("from service settings")};
        // Mask the token, displaying only its last four characters.
        const QString& whole = w.ocr.service_token;
        const QString token = whole.isEmpty() ? QString() : QString(std::max<qsizetype>(0, whole.size() - 4), QChar(0x2022)) + whole.right(4);
        const QString values[] = {w.ocr.service_address, w.ocr.service_source, token};
        double y = WizardTop + 36;
        w.field = std::clamp(w.field, 0, 2);
        for (int i = 0; i < 3; ++i) {
            const bool on = i == w.field;
            if (on) {
                p.fillRect(QRectF(ShelfLeft, y - 12, 3, 62), l.accent);
            }
            Put(p, tiny, ShelfLeft + 16, y, labels[i], on ? l.ink : l.muted);
            Field(p, l, field_face, ShelfLeft + 16, y + 36, table_width - 16, values[i], hints[i], on);
            shelf_hits.append({QRectF(ShelfLeft, y - 14, table_width, 66), 21, i});
            y += 84;
        }
        const QString said = w.ocr_asking ? QStringLiteral("TESTING %1").arg(w.client.Using().address) : w.ocr_said;
        double after = facts(WizardTop + 27, {{QStringLiteral("OCR SERVICE"),
                                               w.ocr_ok ? QStringLiteral("CONNECTED") : w.ocr_asking ? QStringLiteral("TESTING…") : QStringLiteral("NOT TESTED")}});
        if (!said.isEmpty()) {
            Wrapped(p, body, QRectF(WizardSide, after, ShelfRight - WizardSide, 110), said, w.ocr_ok ? l.ink : l.muted);
        }
    } else if (w.step == Wizard::Window) {
        // Grid of live window thumbnails (four columns), highlighting the selected window.
        const int count = static_cast<int>(w.windows.size());
        // Layout two rows of thumbnails with captions above the footer status line.
        const double gap = 20, cell = (ShelfRight - ShelfLeft - gap * (WindowColumns - 1)) / WindowColumns, under = 36;
        const double pitch = (bottom - 58 - (WizardTop + 4)) / WindowRows, tall = std::min(cell * 9 / 16, pitch - under);
        const int first_row = FirstWindowRow(w.row);
        const QFont caption = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 13.5);
        for (int i = first_row * WindowColumns; i < std::min(count, (first_row + WindowRows) * WindowColumns); ++i) {
            const bool on = i == w.row;
            const int column = i % WindowColumns, line = i / WindowColumns - first_row;
            const QRectF box(ShelfLeft + column * (cell + gap), WizardTop + 4 + line * pitch, cell, tall);
            const double lit = Ease(21, i, ShelfHovered(21, i)), taken = Ease(25, i, on);
            const double seen = 0.6 + 0.4 * std::max(taken, 0.6 * lit);
            p.fillRect(box, l.raised);
            const Windows::Shot shot = w.shots.value(i);
            const QImage& thumb = shot.picture;
            if (!thumb.isNull()) {
                const double scale = std::min(box.width() / thumb.width(), box.height() / thumb.height());
                const QSizeF size(thumb.width() * scale, thumb.height() * scale);
                p.setOpacity(p.opacity() * seen);
                p.drawImage(QRectF(box.center().x() - size.width() / 2, box.center().y() - size.height() / 2, size.width(), size.height()), thumb);
                p.setOpacity(p.opacity() / seen);
            } else if (shot.at >= 0) { // not while its first picture is still to be taken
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
                .arg(!w.service ? QString() : w.ocr_asking ? QStringLiteral(" · CONNECTING TO THE OCR SERVICE…") : w.ocr_ok ? QStringLiteral(" · OCR SERVICE CONNECTED") : QString()), l.muted);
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
            return w.boxes[i].ask ? QStringLiteral("ON REQUEST") : w.core_script ? QStringLiteral("AUTOMATIC") : i == 0 ? QStringLiteral("MAIN") : QStringLiteral("EXTRA");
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
        const bool with_pad = PadStyle() >= 0;
        if (!with_pad) {
            p.fillRect(QRectF(w.sizing ? area.right() - 4 : area.left() - 4, w.sizing ? area.bottom() - 4 : area.top() - 4, 8, 8), l.accent);
        }

        const auto percent = [](double v) { return QStringLiteral("%1").arg(static_cast<int>(std::lround(v * 100)), 2, 10, QLatin1Char('0')); };
        QList<QPair<QString, QString>> about_area{{w.core ? QStringLiteral("GAME") : QStringLiteral("WINDOW"), w.window.title.toUpper()},
                                                    {QStringLiteral("TEXT AREA"), QStringLiteral("%1 OF %2 · %3").arg(w.box + 1).arg(w.boxes.size()).arg(kind_of(w.box))},
                                                    {QStringLiteral("PICTURE"), w.picture.isNull() ? QStringLiteral("NONE") : QStringLiteral("%1 × %2").arg(w.picture.width()).arg(w.picture.height())},
                                                    {QStringLiteral("PLACE"), QStringLiteral("X %1  Y %2  W %3  H %4").arg(percent(w.Rect().x()), percent(w.Rect().y()), percent(w.Rect().width()), percent(w.Rect().height()))}};
        if (!with_pad) {
            about_area.append({QStringLiteral("ARROWS"), w.sizing ? QStringLiteral("RESIZE") : QStringLiteral("MOVE")});
        }
        const double after = facts(WizardTop + 27, about_area);
        if (!with_pad) {
            shelf_hits.append({QRectF(WizardSide, after - 49, ShelfRight - WizardSide, 30), 24, 0});
        }
        // Clickable shortcuts for adding, cycling, and removing OCR boxes.
        if (with_pad) {
            // By the controller's buttons, for what can be done with the area in hand.
            const int style = PadStyle();
            QList<PadHint> hints;
            if (w.boxes.size() < 8) {
                hints.append(PadHintOf(QStringLiteral("PAD-WEST ADD"), w.core_script ? Qt::Key_M : Qt::Key_N, style));
            }
            if (w.box > 0 || w.core_script) {
                hints.append(PadHintOf(w.boxes[w.box].ask ? QStringLiteral("PAD-NORTH AUTOMATIC") : QStringLiteral("PAD-NORTH ON REQUEST"), Qt::Key_R, style));
            }
            if (w.box > 0 || (w.core_script && w.boxes.size() > 1)) {
                hints.append(PadHintOf(QStringLiteral("PAD-SELECT REMOVE"), Qt::Key_X, style));
            }
            if (w.boxes.size() > 1) {
                hints.append(PadHintOf(QStringLiteral("Q E NEXT"), Qt::Key_Tab, style));
            }
            QList<QPair<QRectF, int>> places;
            PutPadHints(p, tiny, ShelfRight, after + 4, hints, l.ink, l.muted, l.ground, &places);
            for (const auto& [where, key_of] : places) {
                shelf_hits.append({where, 26, key_of});
            }
        } else {
            double at = WizardSide;
            const QPair<QString, int> words[] = {{QStringLiteral("N ADD AREA"), Qt::Key_N}, {QStringLiteral("M ADD ON REQUEST"), Qt::Key_M},
                                                 {QStringLiteral("R ON REQUEST OR AUTOMATIC"), Qt::Key_R},
                                                 {QStringLiteral("TAB NEXT"), Qt::Key_Tab}, {QStringLiteral("X REMOVE"), Qt::Key_X}};
            for (const auto& word : words) {
                const bool can = word.second == Qt::Key_X   ? w.box > 0 || (w.core_script && w.boxes.size() > 1)
                                 : word.second == Qt::Key_R ? w.box > 0 || w.core_script
                                 : word.second == Qt::Key_Tab ? w.boxes.size() > 1
                                                              : w.boxes.size() < 8;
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
