// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Add game. It opens on the wall of open windows (wizard_wall.inc), where the user chooses a game
// and is told how it is read. From there a game file or a folder of games is opened (Furoshiki,
// Found), and the text's area is drawn by hand (Area). Settings › Library opens the ways for
// experts: an external texthooker or the clipboard (Hook, Name), and a console game's text hook
// (Console, CoreHook). The OCR engine's choice (Ocr) and a core's text area are steps of it too.
// Supports both gamepad and pointer navigation; a keyboard is only needed for custom names or an
// OCR service's address.
// Part of home_window.cpp, included after shelf_page.inc inside namespace Home.

struct HomeWindow::Wizard {
    enum Step { Wall, Ready, Check, Answer, Console, Hook, Ocr, Area, Name, Script, Program, Thread, Match, CoreHook, Furoshiki, Found, Choice, Clean };
    Step step{Wall};
    /// The way in use: 0 a game file or folder, 1 a window or a console game, 2 a texthooker.
    int door{1};
    // A folder of games, added while its games are looked at (Found): taken back unless kept.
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
    /// The hook is chosen for a title of the library (AskHook), which this is given to.
    std::function<void(const Lines::Title* hook)> hook_done;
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
    bool ocr_failed{}; ///< True after a connection test fails
    /// The source and token fields are the OCR service's.
    [[nodiscard]] bool MoreFields() const {
        return service;
    }
    // External texthooker WebSocket address.
    QString address;
    // Discovered local windows and their thumbnails.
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
    // The wall of windows, the check and its answer (wizard_wall.inc).
    std::shared_ptr<WallSteps> wall;
    // Text-hook sub-flow state (wizard_hooks.inc).
    std::shared_ptr<HookSteps> hook;
    // Emulator core hook sub-flow state (wizard_core_hooks.inc).
    std::shared_ptr<CoreHookSteps> core_hook;
};

/// The wall, the choice, the hook test and its answer (wizard_wall.inc).
struct HomeWindow::WallSteps {
    enum Kind { Hook, Ocr, Own, None };
    /// What the user can do on a screen besides choosing a window. The first is Enter's.
    enum Do { Files, Cancel, Back, Add, Again, UseOcr, ChangeArea, ReadWindow, ChooseHook, StartOcr, Test, AddRule, SaveRule, LeaveRule, DropRule, SaveClean };
    struct Action {
        Do what{};
        QString label;
    };
    /// Something downloaded before a step: a hook kit's key, or "ocr" for the OCR engine.
    struct Need {
        QString key, name, does;
        qint64 size{};
        bool done{};
    };

    // The wall.
    QSet<quintptr> known;     ///< Windows listed before, by handle: they keep their places
    QStringList known_titles; ///< The same for those without a handle
    QList<Lines::Title> titles; ///< The library's titles, as last read
    double scroll{};          ///< In rows
    QHash<QString, QString> ids; ///< A program's file to the ID of the game it is, empty for none

    // Downloads.
    std::unique_ptr<Hooks::Fetch> fetch;
    QList<Need> needs;
    std::function<void()> then; ///< What they are downloaded for
    bool testing{};           ///< They are the hook test's: OCR can be started instead
    QString failed;

    // A hook script made for the game, tried without a word before it is taken.
    std::unique_ptr<Hooks::Runner> proof;
    QString checking; ///< Its name while it is tried

    // The choice.
    QString tool;             ///< The hook engine that can be tested: "LunaHook"; none here: empty
    QList<Lines::Box> boxes_before; ///< The text areas before they were changed
    int area_from{-1};        ///< The step the text areas were opened from, and go back to
    bool outline_asked{}, outlined{}; ///< The whole picture is read once, for where its text stands

    // The hook test.
    AddCheck::Judge judge;
    Hooks::Runner runner;
    int way{};                ///< HookSteps::LunaHook or Textractor
    QString trouble;          ///< Why the engine could not be tested
    bool reading{};
    qint64 reading_at{}, began{}, engine_at{}, lines_at{}, pictured_at{-100000}, placed_at{};
    QPointer<AddStrip> strip;

    // The answer.
    Kind answer{None};
    bool hooked{};            ///< HookSteps holds a hook that works
    QString said;             ///< The line shown under TEXT, as the hook gave it
    // What is taken out of the hook's lines (line_clean.h), here and on the Clean step, which the
    // companion opens for a title that is being read.
    QStringList raws;         ///< The lines the hook said, the newest last
    Lines::Cleaning clean;
    bool editing{};           ///< A replacement is being written, in place of the list
    int edit_at{-1};          ///< Which of `clean.own`; -1: a new one
    Lines::Replacement draft;
    QString mistake;
    /// `focus` from here on is a row: of the list, or the replacement's fields and switch.
    static constexpr int Rows = 100;
    [[nodiscard]] QStringList Kinds() const;
    [[nodiscard]] int RowCount() const;
    /// `clean` with the replacement being written, for the text shown.
    [[nodiscard]] Lines::Cleaning Shown() const;
    [[nodiscard]] bool CanClean(const Wizard& w) const;
    std::function<void(const Lines::Cleaning* clean)> clean_done;
    QString own_id;
    QStringList tried;        ///< Hook engines that did not read the game, by key
    int focus{};
    /// What can be done on the wizard's screen now. The first is Enter's, drawn as the button
    /// where the screen has one.
    [[nodiscard]] QList<Action> Actions(const Wizard& w) const;

    // The picture in hand grows from its place on the wall.
    QRectF from, chosen_at;
    qint64 grow_at{-100000};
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


constexpr int StepHit = 50, BackHit = 51; // the first steps' own: a step along the top, back
constexpr double WizardTop = 196;     // Top offset below the step heading
constexpr double WizardSide = 850;    // Left edge of the right-hand summary and action column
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
    const bool ocr_only = only == 1 || only == 2;
    auto made = std::make_shared<Wizard>();
    const Lines::Sources sources = Lines::Load(SharedFolder());
    made->ocr = sources.ocr;
    // The OCR service's step or the engine's, by the caller's argument or where OCR runs now.
    made->service = only == 2 || (!ocr_only && OcrWhere(made->ocr) == Lines::OcrOnService);
    made->address = sources.address;
    made->ocr_only = ocr_only;
    made->step = ocr_only ? Wizard::Ocr : only == 3 ? Wizard::Hook : only == 4 ? Wizard::Console : Wizard::Wall;
    if (ocr_only && !made->service) {
        // The engine in use is the one in hand (WizardGo does the same on the way to this step).
        const QString chosen = OcrEngines::Chosen(made->ocr.builtin_engine);
        made->field = std::max(0, static_cast<int>(WizardEngines().indexOf(chosen)));
    }
    made->door = only == 3 ? 2 : 1;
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
            WizardOcrReady();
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
    if (made->step == Wizard::Wall) {
        WallOpen();
    } else if (made->step == Wizard::Hook) {
        HookOpen();
        HookGo(Wizard::Hook);
    }
    sounds.Play(Sound::Select);
    update();
}

void HomeWindow::AskCoreArea(const QString& title, const QImage& picture, const QList<Lines::Box>& boxes, bool scripted,
                             std::function<void(bool, const QList<Lines::Box>&)> done) {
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

void HomeWindow::AskWindowArea(const Windows::Entry& window, const QImage& picture, const QList<Lines::Box>& boxes,
                               std::function<void(bool, const QList<Lines::Box>&)> done) {
    AskCoreArea(window.title, picture, boxes, false, std::move(done));
    wizard->window = window;
    wizard->live = true;
}

void HomeWindow::AskHook(const Lines::Title& title, const Windows::Entry& window, const Hooks::Program& program, const QImage& picture,
                         std::function<void(const Lines::Title* hook)> done) {
    OpenWizard();
    Wizard& w = *wizard;
    w.hook_done = std::move(done);
    w.window = window;
    w.game = program;
    w.picture = picture;
    w.name = title.title;
    HookMatch();
}

void HomeWindow::AskClean(const Lines::Title& title, const QStringList& raws, std::function<void(const Lines::Cleaning* clean)> done) {
    OpenWizard();
    Wizard& w = *wizard;
    w.name = title.title;
    w.wall->raws = raws;
    w.wall->clean = title.clean;
    w.wall->clean_done = std::move(done);
    w.step = Wizard::Clean;
    if (title.clean.own.isEmpty()) {
        WallEdit(-1);
    }
}

void HomeWindow::AskEngine(const QString& engine, std::function<void()> done) {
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
    if (wizard && wizard->hook_done) {
        const auto done = std::move(wizard->hook_done);
        wizard->hook_done = nullptr;
        done(nullptr);
    }
    if (wizard) {
        wizard->client.Unfollow();
    }
    if (wizard && wizard->wall && wizard->wall->clean_done) {
        const auto done = std::move(wizard->wall->clean_done);
        wizard->wall->clean_done = nullptr;
        done(nullptr);
    }
    HookClose();
    WallClose();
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
    case Wizard::Area:
        if (!w.core) {
            // As the list had it, until the next one comes (WizardStep).
            const auto shot = std::find_if(w.shots.cbegin(), w.shots.cend(), [&](const Windows::Shot& one) {
                return one.window.handle == w.window.handle && one.window.file == w.window.file && one.window.title == w.window.title;
            });
            w.picture = shot != w.shots.cend() ? shot->picture : QImage();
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
        w.typed = w.name;
        w.suggestion = -1;
        break;
    case Wizard::Ocr:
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
    if (WallOn()) {
        WallStep();
        return;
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
            if (!still.title.isEmpty() && !Windows::Grabbing(still)) {
                Windows::GrabAside(still, this, [this, of = wizard.get()](const QImage& picture) {
                    if (wizard.get() == of && wizard_on && wizard->step == Wizard::Area && !picture.isNull()) {
                        wizard->picture = picture;
                        wizard->client.Push(picture);
                        update();
                    }
                });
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
    if (w.wall && w.wall->editing) {
        WallSteps& s = *w.wall;
        if (s.focus > WallSteps::Rows + 1) {
            return false; // the switch or a button is in hand
        }
        into = s.focus == WallSteps::Rows + 1 ? &s.draft.with : &s.draft.find;
        s.mistake.clear();
    } else if (w.wall && WallOn() && key == Qt::Key_Space && w.wall->focus >= WallSteps::Rows) {
        return false; // the row in hand is turned on or off
    } else if (w.wall && (w.step == Wizard::Choice || (w.step == Wizard::Answer && w.wall->answer != WallSteps::Own))) {
        into = &w.name;
    } else if (w.step == Wizard::Name) {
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
    if (WallOn()) {
        WallAccept();
        return;
    }
    switch (w.step) {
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
    case Wizard::Console:
        CoreHookOpen(); // the console's games without a script, by text hook
        return;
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
    case Wizard::Area:
        if (w.wall && w.wall->area_from == Wizard::Choice) {
            // Before the reading starts: an area may be drawn where no text is on the screen yet.
            sounds.Play(Sound::Select);
            w.by_ocr = false;
            w.step = Wizard::Choice;
            w.wall->focus = 0;
            update();
            return;
        }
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
        w.wall->said = w.read;
        WallAnswer(WallSteps::Ocr);
        return;
    case Wizard::Name: {
        const QString name = w.name.trimmed();
        if (name.isEmpty()) {
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("Enter a name first"));
            return;
        }
        const QString id = HookTitle(name);
        if (!id.isEmpty()) {
            shelf_want = id;
            shelf_section = 0;
            shelf_stale = true;
            shelf_stage = false;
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
    if (WallOn()) {
        WallBack();
        return;
    }
    if (HookStepOn() || w.step == Wizard::Name) {
        HookBack();
        return;
    }
    sounds.Play(Sound::Back);
    switch (w.step) {
    case Wizard::Ocr:
        if (w.download) {
            w.download->Cancel();
            return;
        }
        if (w.ocr_only || w.core) {
            CloseWizard();
            return;
        }
        if (w.wall && w.wall->area_from == Wizard::Choice) {
            w.step = Wizard::Choice;
            break;
        }
        w.step = Wizard::Wall;
        break;
    case Wizard::Console:
        CloseWizard();
        return;
    case Wizard::Found:
        WizardFoundDone(false);
        return;
    case Wizard::Furoshiki:
        w.step = Wizard::Wall;
        break;
    case Wizard::Area:
        if (w.core) {
            CloseWizard();
            return;
        }
        if (w.wall && w.wall->area_from == Wizard::Choice) {
            w.boxes = w.wall->boxes_before;
            w.box = 0;
            w.by_ocr = false;
            w.step = Wizard::Choice;
            break;
        }
        w.step = Wizard::Answer; // as it was before the area was drawn
        break;
    default:
        break;
    }
    update();
}

void HomeWindow::WizardChooseWindow(const QString& words) {
    if (!wizard_on || !wizard || wizard->step != Wizard::Wall) {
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

/// An engine that can read was chosen in the Ocr step: on with what it was needed for.
void HomeWindow::WizardOcrReady() {
    if (wizard->core || !wizard->wall || wizard->wall->area_from == Wizard::Choice) {
        WizardGo(Wizard::Area);
    } else {
        WallChoice();
    }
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
        play->Save();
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
    if (WallOn()) {
        if (key == Qt::Key_Escape || (key == Qt::Key_Backspace && w.step != Wizard::Answer && w.step != Wizard::Choice && !w.wall->editing)) {
            WallBack();
        } else if (key == Qt::Key_Backspace) {
            WizardText(key, QString());
        } else {
            WallKey(key);
        }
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
    case Wizard::Furoshiki:
        if (along) {
            move(w.row, by, 2 + static_cast<int>(PcGames().size()));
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
    case Wizard::Ocr:
        if (along && !w.download) {
            move(w.field, by, w.service ? 3 : static_cast<int>(WizardEngines().size()));
            w.engine_said.clear();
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
        } else if (hit.kind == 40) {
            WallChoose(hit.index);
        } else if (hit.kind == 41) {
            WallDo(hit.index);
        } else if (hit.kind == 42) {
            WallRow(hit.index);
        } else if (hit.kind == 43) {
            WallEdit(hit.index);
        } else if (hit.kind == StepHit) {
            WelcomeGoTo(hit.index);
        } else if (hit.kind == BackHit) {
            WelcomeKey(Qt::Key_Escape);
        } else if (hit.kind == 22) {
            WizardAccept();
        } else if (hit.kind == 21) {
            // Single-click selects an item; clicking the already-selected item confirms it.
            int& chosen = w.welcome ? w.row : w.step == Wizard::Ocr ? w.field : w.row;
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
        WizardOcrReady();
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
    if (WallOn()) {
        PaintWall(p);
        return;
    }
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont value = ShelfFont(l.mono, 12.5, 0.05);
    const QFont body = ShelfFont(l.mono, 11.5, 0.03);
    const QFont name_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 15.5);
    const QFont key_face = ShelfFont(l.display, 12, 0.16);

    // Header bar: back link, title and clock.
    double x = ShelfLeft;
    x += Put(p, small, x, 49, QStringLiteral("‹  LIBRARY"), Mix(l.muted, l.ink, Ease(20, 0, ShelfHovered(20, 0))));
    x += Put(p, small, x, 49, QStringLiteral(" · "), l.muted);
    x += Put(p, small, x, 49, w.core ? QStringLiteral("TEXT AREA") : w.ocr_only ? (w.service ? QStringLiteral("OCR SERVICE") : QStringLiteral("OCR ENGINE")) : QStringLiteral("ADD GAME"), l.ink);
    Put(p, small, ShelfRight, 49, shelf_minute, l.ink, 1);
    p.fillRect(QRectF(ShelfLeft, 64, ShelfRight - ShelfLeft, 1), l.rule);
    shelf_hits.append({QRectF(ShelfLeft, 30, 140, 30), 20, 0});

    // Step heading, footer key hints, and primary action button label.
    QString question, about, keys, key_label;
    switch (w.step) {
    case Wizard::Furoshiki: {
        question = QStringLiteral("WHERE ARE THE GAMES?");
        keys = QStringLiteral("↑ ↓ CHOOSE   ENTER NEXT   ESC BACK");
        key_label = w.row == 1 ? QStringLiteral("CHOOSE FILE") : QStringLiteral("CHOOSE FOLDER");
        break;
    }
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
    const int mark = w.step == Wizard::Ocr ? w.field : w.step == Wizard::Name ? w.suggestion : w.row;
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
    // Primary action button .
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

    if (w.step == Wizard::Furoshiki) {
        // A folder, one file, then the PC games a Furoshiki script reads, under their own label.
        const QList<PcGame> pc = PcGames();
        const int count = 2 + static_cast<int>(pc.size());
        w.row = std::clamp(w.row, 0, count - 1);
        constexpr double gap = 56;
        const double top = WizardTop + 30;
        // As many of the PC games as there is room for, the one in hand among them.
        const int shown = static_cast<int>((bottom - top - gap - 2 * 34) / 34) + 1;
        const int first = std::max(0, w.row - 2 - (shown - 1));
        const auto row_y = [&](double at) { return top + (at >= 2 ? at - first : at) * 34 + gap * std::clamp(at - 1, 0.0, 1.0); };
        p.fillRect(QRectF(ShelfLeft, top - 22, table_width, 1), l.rule);
        p.fillRect(QRectF(ShelfLeft, std::max(top, row_y(std::clamp(wizard_mark_at, 0.0, count - 1.0))) - 21, 3, 33), l.accent);
        if (!pc.isEmpty()) {
            Put(p, tiny, ShelfLeft, row_y(2 + first) - 34, QStringLiteral("SUPPORTED PC GAMES"), l.muted);
            p.fillRect(QRectF(ShelfLeft, row_y(2 + first) - 22, table_width, 1), l.rule);
        }
        for (int i = 0; i < std::min(count, 2 + first + shown); ++i) {
            if (i >= 2 && i < 2 + first) {
                continue;
            }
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
            Put(p, tiny, ShelfLeft + table_width, y - 1, line.state, line.mark == ReadBy::None ? SmallAccent(ColoursOf(l)) : line.new_one ? l.ink : l.muted, 1);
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
        if (w.boxes[w.box].ask && read_keys) {
            about_area.append({QStringLiteral("READ WITH"), Capitals(read_keys())});
        }
        if (!with_pad) {
            about_area.append({QStringLiteral("ARROWS"), w.sizing ? QStringLiteral("RESIZE") : QStringLiteral("MOVE")});
        }
        double after = facts(WizardTop + 27, about_area);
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
                if (at > WizardSide && at + QFontMetricsF(tiny).horizontalAdvance(word.first) > ShelfRight) {
                    at = WizardSide; // on to another row
                    after += 22;
                }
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
            {QStringLiteral("TEXT FROM"), HookReadBy()}};
        if (const QString program = HookProgram(); !program.isEmpty()) {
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
