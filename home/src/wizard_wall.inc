// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Add game from a window: every open window as a picture (Wall). A game that has a hook script of
// its own is added with that (Answer). For any other the user chooses (Choice): to test a text
// hook in the game (Check, then Answer), or to start with OCR at once, while hooks are tried
// beside it (hook_try.h). What a choice needs is downloaded first (Ready).
// Part of home_window.cpp, included after wizard_hooks.inc inside namespace Home.

namespace {

constexpr double WallTop = 150, WallLow = 632, ShotWide = 760, ShotTall = 427.5, WallSide = 840;
constexpr int GrowMs = 320;
/// The longest a hook engine is waited for before the lines are counted without it.
constexpr qint64 AttachMs = 20000;
/// How long the game may show no Japanese text at all: a saved game is loaded meanwhile.
constexpr qint64 NoTextMs = 120000;
/// A reading that has not come back after this is given up.
constexpr qint64 ReadingMs = 15000;

struct WallGrid {
    int columns;
    double wide, gap, tall, pitch;
};

WallGrid GridFor(int windows) {
    if (windows <= 6) {
        return {3, 348, (ShelfRight - ShelfLeft - 3 * 348) / 2, 348 * 9.0 / 16, 250};
    }
    return {4, 285, 20, 285 * 9.0 / 16, 214};
}

/// A picture whole inside `box`, in its middle.
QRectF Inside(const QRectF& box, const QSizeF& picture) {
    if (picture.isEmpty()) {
        return box;
    }
    const QSizeF size = picture.scaled(box.size(), Qt::KeepAspectRatio);
    return {box.center().x() - size.width() / 2, box.center().y() - size.height() / 2, size.width(), size.height()};
}

} // namespace

bool HomeWindow::WallOn() const {
    return wizard_on && wizard && wizard->wall && !wizard->welcome &&
           (wizard->step == Wizard::Wall || wizard->step == Wizard::Ready || wizard->step == Wizard::Check || wizard->step == Wizard::Answer ||
            wizard->step == Wizard::Choice || wizard->step == Wizard::Clean);
}

void HomeWindow::WallOpen() {
    Wizard& w = *wizard;
    w.wall = std::make_shared<WallSteps>();
    WallSteps* s = w.wall.get();
    Wizard* of = wizard.get();
    s->titles = Lines::Load(SharedFolder()).titles;
    connect(&w.client, &OcrClient::Placed, this, [this, of](bool ok, const QString& text, const QList<QRectF>& boxes) {
        if (wizard.get() != of || !wizard_on) {
            return;
        }
        if (of->step == Wizard::Check) {
            WallRead(ok, text, boxes);
        } else if (of->wall->outline_asked && !of->wall->outlined) {
            of->wall->outlined = true;
            if (const QRectF area = Lines::CleanArea(AddCheck::TextArea(text, boxes)); ok && area.isValid()) {
                of->boxes = {{area, false}};
                update();
            }
        }
    });
    connect(&s->runner, &Hooks::Runner::Line, this, [this, of](const Hooks::Thread& thread, const QString& text) {
        if (wizard.get() == of && of->step == Wizard::Check) {
            of->wall->judge.Hook(thread.key, text);
        }
    });
}

void HomeWindow::WallClose() {
    if (!wizard || !wizard->wall) {
        return;
    }
    WallSteps& s = *wizard->wall;
    s.runner.Stop();
    s.fetch.reset();
    delete s.strip;
}

void HomeWindow::WallGrow(const QRectF& from) {
    wizard->wall->from = from;
    wizard->wall->grow_at = shelf_still || ReaderUi::ReducedMotion() ? -100000 : clock.elapsed();
}

void HomeWindow::WallBack() {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    sounds.Play(Sound::Back);
    if (s.editing) {
        s.editing = false;
        s.focus = 0;
        update();
        return;
    }
    if (w.step == Wizard::Wall || w.step == Wizard::Clean) {
        CloseWizard();
        return;
    }
    s.runner.Stop();
    s.fetch.reset();
    if (w.download) {
        w.download->Cancel();
    }
    s.then = nullptr;
    delete s.strip;
    w.step = Wizard::Wall;
    w.listed_at = -100000;
    s.focus = 0;
    update();
}

bool HomeWindow::WallHas(const Windows::Entry& window, const Hooks::Program& program) const {
    const QList<Lines::Title>& titles = wizard->wall->titles;
    return std::any_of(titles.begin(), titles.end(), [&](const Lines::Title& title) {
        return title.by == QStringLiteral("hook") ? !program.name.isEmpty() && title.process.compare(program.name, Qt::CaseInsensitive) == 0
                                                  : title.by == QStringLiteral("ocr") && title.window == window.title;
    });
}

QString HomeWindow::WallScript(const Hooks::Program& program) const {
    if (scripts == nullptr) {
        return {};
    }
    // The game a PC core plays, by its own file; an emulator's game, by the ID in its title.
    QStringList ids{wizard->wall->ids.value(program.path)};
    static const QRegularExpression disc(QStringLiteral("\\b([A-Z]{4})[-_ ]?(\\d{3})\\.?(\\d{2})\\b")), title(QStringLiteral("\\b(0004[0-9A-Fa-f]{12}|01[0-9A-Fa-f]{14})\\b"));
    if (const auto match = disc.match(program.window); match.hasMatch()) {
        ids.append(match.captured(1) + match.captured(2) + match.captured(3));
    }
    if (const auto match = title.match(program.window); match.hasMatch()) {
        ids.append(match.captured(1));
    }
    ids.removeAll(QString());
    if (ids.isEmpty()) {
        return {};
    }
    for (const ScriptGame& game : scripts->Games()) {
        if (game.script == ScriptGame::Script::None) {
            continue;
        }
        const QString plain = QString(game.id).remove(QLatin1Char('-'));
        for (const QString& id : ids) {
            if (plain.compare(QString(id).remove(QLatin1Char('-')), Qt::CaseInsensitive) == 0) {
                return game.id;
            }
        }
    }
    return {};
}

void HomeWindow::WallList() {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    const Windows::Entry in_hand = w.windows.value(w.row);
    QList<Windows::Entry> windows = Windows::List();
    const QList<Hooks::Program> programs = Hooks::Programs();
    struct Place {
        Windows::Entry window;
        Hooks::Program program;
        int rank{};
        qsizetype before{}; ///< Its place until now, or behind them all
    };
    QList<Place> places;
    const auto add = [&](const Windows::Entry& window, const Hooks::Program& program) {
        qsizetype before = 0;
        while (before < w.windows.size() &&
               (window.handle != 0 ? w.windows[before].handle != window.handle : w.windows[before].handle != 0 || w.windows[before].title != window.title)) {
            ++before;
        }
        places.append({window, program, AddCheck::WindowRank(window.title, program.name), before});
    };
    for (const Windows::Entry& window : windows) {
        add(window, Hooks::ProgramOfWindow(programs, window.handle, window.title));
    }
    // A program whose window could not be pictured can still be hooked.
    for (const Hooks::Program& program : programs) {
        if (!program.window.isEmpty() && std::none_of(places.begin(), places.end(), [&](const Place& one) { return one.program.pid == program.pid && !one.program.name.isEmpty(); })) {
            add({program.window, 0, QString()}, program);
        }
    }
    // Likely games first; a window keeps its place when another comes or is brought to the front.
    std::stable_sort(places.begin(), places.end(), [](const Place& a, const Place& b) { return a.rank != b.rank ? a.rank < b.rank : a.before < b.before; });
    w.windows.clear();
    w.window_programs.clear();
    QList<qint64> owners;
    int row = -1;
    for (const Place& one : places) {
        if (in_hand.handle != 0 ? one.window.handle == in_hand.handle : !in_hand.title.isEmpty() && one.window.title == in_hand.title) {
            row = static_cast<int>(w.windows.size());
        }
        w.windows.append(one.window);
        w.window_programs.append(one.program);
        owners.append(one.program.pid);
        // Which game a program is, read from its folder beside this thread.
        const QString path = one.program.path;
        if (one.rank < 2 && path.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive) && !s.ids.contains(path)) {
            s.ids.insert(path, QString());
            QThreadPool::globalInstance()->start([self = QPointer<HomeWindow>(this), of = std::weak_ptr<WallSteps>(w.wall), path] {
                Identify::Game game;
                if (Identify::IdentifyFile(path.toUtf8().toStdString(), game) != Identify::Result::Found) {
                    return;
                }
                QMetaObject::invokeMethod(QCoreApplication::instance(), [self, of, path, id = QString::fromStdString(game.id)] {
                    if (const auto steps = of.lock(); self && steps) {
                        steps->ids.insert(path, id);
                    }
                }, Qt::QueuedConnection);
            });
        }
    }
    w.shots = Windows::CarryPictures(w.shots, w.windows, owners);
    const int last = static_cast<int>(w.windows.size());
    w.row = row >= 0 ? row : std::clamp(w.row, 0, last); // `last` is the link under the wall
    update();
}

void HomeWindow::WallChoose(int row) {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    if (row < 0 || row >= w.windows.size()) {
        return;
    }
    w.row = row;
    w.window = w.windows[row];
    w.game = w.window_programs.value(row);
    w.picture = w.shots.value(row).picture;
    w.door = 1;
    w.name = AddCheck::NameOf(w.window.title);
    w.boxes = {{Lines::LowerThird, false}};
    w.box = 0;
    s.hooked = s.outline_asked = s.outlined = false;
    s.area_from = -1;
    s.said.clear();
    s.raws.clear();
    s.clean = {};
    s.failed.clear();
    s.trouble.clear();
    s.tried.clear();
    s.focus = 0;
    sounds.Play(Sound::Select);
    WallGrow(s.chosen_at);
    s.own_id = WallScript(w.game);
    if (!s.own_id.isEmpty()) {
        s.answer = WallSteps::Own;
        for (const ScriptGame& game : scripts->Games()) {
            if (game.id == s.own_id) {
                w.name = ShelfTitleOf(game.id, DiscRowTitle(game.title));
            }
        }
        w.step = Wizard::Answer;
        update();
        return;
    }
    WallLook();
}

void HomeWindow::WallLook() {
    Wizard& w = *wizard;
    if (w.game.name.isEmpty() || AddCheck::NoGame(w.game.name)) {
        WallChoice();
        return;
    }
    WallGet(Hooks::Agent::HasRuntime(Hooks::ScriptsFolder(SharedFolder())) ? QStringList() : QStringList{QStringLiteral("scripts")}, [this] { WallKnown(); });
}

/// The list of scripts is read from the disk beside this thread.
void HomeWindow::WallKnown() {
    Wizard& w = *wizard;
    w.step = Wizard::Ready;
    update();
    QThreadPool::globalInstance()->start([self = QPointer<HomeWindow>(this), of = std::weak_ptr<WallSteps>(w.wall), folder = Hooks::ScriptsFolder(SharedFolder()), game = w.game,
                                          title = AddCheck::NameOf(w.game.window.isEmpty() ? w.window.title : w.game.window)] {
        const std::optional<Hooks::Agent::Script> known = Hooks::Agent::Known(Hooks::Agent::List(folder), game.name, game.path, title);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, of, known, pid = game.pid] {
            const auto steps = of.lock();
            if (!self || !steps || !self->WallOn() || self->wizard->wall != steps || self->wizard->step != Wizard::Ready || self->wizard->game.pid != pid) {
                return;
            }
            if (!known) {
                self->WallChoice();
                return;
            }
            const QString shared = SharedFolder();
            const auto take = [self, known] { self->WallProve(*known); };
            self->WallGet(Hooks::FridaInject(shared).isEmpty() ? QStringList{QStringLiteral("frida")} : QStringList(), take);
        }, Qt::QueuedConnection);
    });
}

void HomeWindow::WallProve(const Hooks::Agent::Script& script) {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    if (!HookKitHere(HookSteps::AgentScript, SharedFolder())) {
        WallChoice(); // what runs the script could not be had
        return;
    }
    constexpr qint64 LoadMs = 20000; // for the script to load in the game
    constexpr qint64 FindMs = 4000;  // from then on, for hooks that a script makes a little later
    constexpr qint64 RestMs = 800;   // an error comes right after the script has loaded
    Hooks::Plan plan;
    plan.engine = Hooks::Engine::Agent;
    plan.pid = w.game.pid;
    plan.is32 = w.game.is32;
    plan.script = script.file;
    plan.title = QStringLiteral("wizard");
    plan.shared = SharedFolder();
    if (hook_stop) {
        hook_stop(w.game.name);
    }
    s.proof = std::make_unique<Hooks::Runner>();
    s.checking = script.name;
    w.step = Wizard::Ready;
    const auto end = [this, script](bool works) {
        WallSteps& steps = *wizard->wall;
        const QStringList said = steps.proof->Said();
        steps.proof.release()->deleteLater(); // this comes from its own timer
        steps.checking.clear();
        if (!works) {
            qInfo("add game: %s does not fit %s: %s", qPrintable(script.file), qPrintable(wizard->game.name), qPrintable(said.join(QStringLiteral(" | ")).left(300)));
            WallChoice();
            return;
        }
        HookOpen();
        HookSteps& h = *wizard->hook;
        h.way = HookSteps::AgentScript;
        h.script = script;
        h.program = wizard->game;
        h.chosen.clear(); // a script chooses its own text
        steps.hooked = true;
        qInfo("add game: %s has a hook of its own, %s", qPrintable(h.program.name), qPrintable(script.file));
        WallAnswer(WallSteps::Hook);
    };
    QString error;
    if (!s.proof->Start(plan, error)) {
        qInfo("add game: %s: %s", qPrintable(script.file), qPrintable(error));
        end(false);
        return;
    }
    auto* look = new QTimer(s.proof.get());
    QElapsedTimer began;
    began.start();
    connect(look, &QTimer::timeout, this, [this, look, end, began, loaded = qint64{-1}, runner = s.proof.get()]() mutable {
        if (!WallOn() || wizard->wall->proof.get() != runner) {
            look->stop();
            return;
        }
        if (wizard->step != Wizard::Ready) {
            look->stop();
            wizard->wall->checking.clear();
            wizard->wall->proof.release()->deleteLater(); // gone back meanwhile
            return;
        }
        const qint64 now = began.elapsed();
        if (loaded < 0 && runner->Attached()) {
            loaded = now;
        }
        const bool works = runner->FoundItsText() && now - loaded >= RestMs;
        const bool over = !runner->Running() || !runner->Fault().isEmpty() || (loaded < 0 ? now > LoadMs : now - loaded > FindMs);
        if (works || over) {
            look->stop();
            end(works);
        }
    });
    look->start(100);
    update();
}

void HomeWindow::WallChoice() {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    s.tool.clear();
    if (!w.game.name.isEmpty() && !AddCheck::NoGame(w.game.name)) {
        if (const QList<Hooks::Engine> engines = HookTry::EnginesFor(SharedFolder(), {}); !engines.isEmpty()) {
            s.way = engines.first() == Hooks::Engine::Luna ? HookSteps::LunaHook : HookSteps::Textractor;
            s.tool = Hooks::NameOf(engines.first());
        }
    }
    s.focus = 0; // OCR, which reads at once
    w.step = Wizard::Choice;
    qInfo("add game: no known hook for %s", qPrintable(w.game.name.isEmpty() ? w.window.title : w.game.name));
    update();
}

void HomeWindow::WallGet(const QStringList& keys, std::function<void()> then, bool testing) {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    s.needs.clear();
    s.failed.clear();
    s.then = std::move(then);
    s.testing = testing;
    s.fetch.reset();
    const bool can = !dry_run || !qEnvironmentVariableIsEmpty("READER_HOME_SCRIPTS_URL") || !qEnvironmentVariableIsEmpty("READER_HOME_FRIDA_URL");
    for (const QString& key : keys) {
        if (key == QStringLiteral("ocr")) {
            if (!w.client.Configured()) {
                WizardGo(Wizard::Ocr); // OCR is set to a service without an address
                return;
            }
            const QString id = OcrEngines::Chosen(w.ocr.builtin_engine);
            if (w.client.BuiltIn() && !LocalOcr::Ready(nullptr, w.ocr.builtin_engine)) {
                const QList<OcrEngines::Engine> engines = OcrEngines::List();
                const OcrEngines::Engine* engine = OcrEngines::Find(engines, id);
                s.needs.append({key, LocalOcr::EngineName(id), QStringLiteral("READS TEXT FROM THE SCREEN"), engine != nullptr ? engine->Size() : 0});
            }
        } else if (can && Hooks::CanFetch(key)) {
            const Hooks::Kit kit = Hooks::KitOf(key);
            s.needs.append({key, kit.plain, Capitals(kit.does), static_cast<qint64>(kit.size.section(QLatin1Char(' '), 0, 0).toDouble() * 1e6)});
        }
    }
    s.focus = 0;
    if (!s.needs.isEmpty()) {
        w.step = Wizard::Ready;
        update();
    }
    WallFetch();
}

/// The next thing that is missing; after the last, what they were for.
void HomeWindow::WallFetch() {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    Wizard* of = wizard.get();
    const auto need = std::find_if(s.needs.begin(), s.needs.end(), [](const WallSteps::Need& each) { return !each.done; });
    if (need == s.needs.end()) {
        const auto then = std::move(s.then);
        s.then = nullptr;
        if (then) {
            then();
        }
        return;
    }
    const QString key = need->key;
    const auto got = [this, of, key](bool ok, const QString& said) {
        if (wizard.get() != of || of->step != Wizard::Ready || !of->wall->then) {
            return;
        }
        WallSteps& steps = *of->wall;
        steps.fetch.reset();
        // Without the scripts there is still the choice; without the others nothing of it works.
        if (!ok && key != QStringLiteral("scripts") && key != QStringLiteral("frida")) {
            sounds.Play(Sound::Refuse);
            steps.failed = said;
            update();
            return;
        }
        for (WallSteps::Need& each : steps.needs) {
            each.done = each.done || each.key == key;
        }
        WallFetch();
    };
    if (key != QStringLiteral("ocr")) {
        s.fetch = std::make_unique<Hooks::Fetch>();
        connect(s.fetch.get(), &Hooks::Fetch::Done, this, [this, got, key](const QString&, bool ok, const QString& said) {
            if (!ok) {
                qWarning("add game: %s: %s", qPrintable(key), qPrintable(said));
            }
            // Out of the signal of the object that the next step replaces.
            QTimer::singleShot(0, this, [got, ok, said] { got(ok, said); });
        });
        if (!s.fetch->Start(key, SharedFolder())) {
            got(false, QStringLiteral("Couldn't start the download. Try again"));
        }
        return;
    }
    const QString id = OcrEngines::Chosen(w.ocr.builtin_engine);
    const auto ready = [this, got] {
        LocalOcr::UseReader(wizard->ocr.builtin_engine);
        LocalOcr::Reset();
        wizard->client.Set(OcrInUse(wizard->ocr));
        got(true, {});
    };
    if (id == OcrEngines::OneOcr) {
        QString error;
        if (OcrEngines::CopyOneOcr(&error)) {
            ready();
        } else {
            got(false, error);
        }
        return;
    }
    const QList<OcrEngines::Engine> engines = OcrEngines::List();
    const OcrEngines::Engine* engine = OcrEngines::Find(engines, id);
    if (engine == nullptr) {
        WizardGo(Wizard::Ocr); // another engine is chosen by hand
        return;
    }
    auto* made = new OcrEngines::Download(*engine, this);
    w.download = made;
    w.download_done = 0;
    connect(made, &OcrEngines::Download::Progress, this, [this, of](qint64 done, qint64) {
        if (wizard.get() == of) {
            of->download_done = done;
            update();
        }
    });
    connect(made, &OcrEngines::Download::Finished, this, [this, of, made, got, ready](bool ok, const QString& error) {
        made->deleteLater();
        if (wizard.get() != of || of->download != made) {
            return;
        }
        of->download = nullptr;
        if (of->step != Wizard::Ready) {
            return;
        }
        if (ok) {
            ready();
        } else if (!error.isEmpty()) {
            got(false, error);
        }
    });
    made->Start();
}

void HomeWindow::WallTest() {
    const WallSteps& s = *wizard->wall;
    QStringList keys;
    if (!HookKitHere(s.way, SharedFolder())) {
        keys.append(HookKitOf(s.way));
    }
    keys.append(QStringLiteral("ocr")); // the hook's text is compared with what OCR reads
    WallGet(keys, [this] { WallCheck(); }, true);
}

/// The game is added and read by OCR at once.
void HomeWindow::WallStartOcr() {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    if (w.name.trimmed().isEmpty()) {
        sounds.Play(Sound::Refuse);
        Say(QStringLiteral("Enter a name first"));
        return;
    }
    if (s.fetch && s.fetch->Key() == QStringLiteral("luna")) {
        disconnect(s.fetch.get(), nullptr, this, nullptr);
        Hooks::Fetch::Leave(std::move(s.fetch)); // it goes on for the hooks that are tried beside OCR
    }
    s.runner.Stop();
    delete s.strip;
    WallGet({QStringLiteral("ocr")}, [this] {
        wizard->wall->answer = WallSteps::Ocr;
        WallAdd();
    });
}

void HomeWindow::WallCheck() {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    const qint64 now = clock.elapsed();
    w.step = Wizard::Check;
    s.judge = {};
    s.trouble.clear();
    s.reading = false;
    s.began = s.engine_at = now;
    s.lines_at = 0;
    s.pictured_at = -100000;
    w.client.Set(OcrInUse(w.ocr)); // the pictures taken are counted from here
    w.client.Choose();
    if (hook_stop) {
        hook_stop(w.game.name); // a hook of the library's own in it is let go first
    }
    const ShelfLook& l = *shelf_look;
    delete s.strip;
    s.strip = new AddStrip({ShelfFont(l.display, 15, 0.02), ShelfFont(l.mono, 13, 0.09), ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 19), l.ground, l.ink, l.muted,
                            Mix(l.ground, l.ink, 0.24)});
    const auto leave = [this](bool ocr) {
        QTimer::singleShot(0, this, [this, ocr] { // the strip is deleted by it
            if (WallOn() && wizard->step == Wizard::Check) {
                if (ocr) {
                    if (const QRectF area = Lines::CleanArea(wizard->wall->judge.Area()); area.isValid()) {
                        wizard->boxes = {{area, false}};
                    }
                    WallStartOcr();
                } else {
                    WallFront();
                    WallBack();
                }
            }
        });
    };
    connect(s.strip, &AddStrip::Cancelled, this, [leave] { leave(false); });
    connect(s.strip, &AddStrip::OcrChosen, this, [leave] { leave(true); });
    s.placed_at = -100000;
    Hooks::Plan plan;
    plan.engine = s.way == HookSteps::LunaHook ? Hooks::Engine::Luna : Hooks::Engine::Textractor;
    plan.pid = w.game.pid;
    plan.is32 = w.game.is32;
    plan.title = QStringLiteral("wizard");
    plan.shared = SharedFolder();
    QString error;
    if (!s.runner.Start(plan, error)) {
        qInfo("add game: %s", qPrintable(error));
        s.trouble = QStringLiteral("%1 DIDN'T START").arg(Capitals(s.tool));
        WallAnswer(WallSteps::None);
        return;
    }
    Windows::Raise(w.window);
    update();
}

/// Whether the engine in use is still on its way into the game: lines are not counted yet.
bool HomeWindow::WallHooking() const {
    const WallSteps& s = *wizard->wall;
    return s.runner.Running() && !s.runner.Attached() && s.runner.Fault().isEmpty() && clock.elapsed() - s.engine_at < AttachMs;
}

void HomeWindow::WallRead(bool ok, const QString& text, const QList<QRectF>& boxes) {
    WallSteps& s = *wizard->wall;
    s.reading = false;
    if (!ok || WallHooking()) {
        return;
    }
    if (s.judge.Lines() < AddCheck::Judge::Wanted && s.judge.Screen(text, boxes, clock.elapsed())) {
        s.lines_at = clock.elapsed();
        sounds.Play(Sound::Move);
        update();
    }
}

void HomeWindow::WallStep() {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    const qint64 now = clock.elapsed();
    if (now - s.grow_at < GrowMs) {
        update();
    }
    if (w.step == Wizard::Wall) {
        if (now - w.listed_at > 800) {
            w.listed_at = now;
            WallList();
            if (!wizard_on) {
                return;
            }
        }
        const WallGrid grid = GridFor(static_cast<int>(w.windows.size()));
        const int first = static_cast<int>(s.scroll) * grid.columns;
        if (const int next = Windows::NextToPicture(w.shots, w.row, first, first + 3 * grid.columns, now, 800); next >= 0) {
            Windows::Shot& shot = w.shots[next];
            const bool can = shot.window.handle != 0 || !shot.window.file.isEmpty();
            shot.at = now;
            if (can && !Windows::Grabbing(shot.window)) {
                Windows::GrabAside(shot.window, this, [this, of = wizard.get(), window = shot.window](const QImage& picture) {
                    if (wizard.get() != of || picture.isNull()) {
                        return; // a window that was minimised keeps the last picture of it
                    }
                    for (Windows::Shot& one : wizard->shots) {
                        if (one.window.handle == window.handle && one.window.file == window.file && one.window.title == window.title) {
                            one.picture = picture.scaled(1520, 855, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                            update();
                        }
                    }
                });
            }
        }
        return;
    }
    if (w.step == Wizard::Ready) {
        update(); // the bars
        return;
    }
    if ((w.step == Wizard::Choice || (w.step == Wizard::Answer && s.answer == WallSteps::Hook && s.said.isEmpty())) && !s.outline_asked && !w.picture.isNull() &&
        w.client.Configured() && (!w.client.BuiltIn() || LocalOcr::Ready(nullptr, w.ocr.builtin_engine))) {
        // The picture is read once, so that the outline is where the game has its text.
        if (now - s.pictured_at > 500) {
            s.pictured_at = now;
            if (w.client.Taken() > 0) {
                s.outline_asked = true;
                w.client.Test(QRectF(0, 0, 1, 1));
            } else {
                w.client.Choose();
                w.client.Push(w.picture);
            }
        }
        return;
    }
    if (w.step != Wizard::Check) {
        return;
    }
    if (now - s.pictured_at > 250) {
        s.pictured_at = now;
        const Windows::Entry still = Windows::Find(w.window.title, w.window.handle);
        if (still.title.isEmpty() && w.window.handle != 0) {
            Say(QStringLiteral("%1 was closed").arg(w.window.title));
            WallFront();
            WallBack();
            return;
        }
        if (!still.title.isEmpty() && !Windows::Grabbing(still)) {
            Windows::GrabAside(still, this, [this, of = wizard.get(), handle = w.window.handle, title = w.window.title](const QImage& picture) {
                if (wizard.get() == of && wizard_on && wizard->step == Wizard::Check && wizard->window.handle == handle && wizard->window.title == title && !picture.isNull()) {
                    wizard->picture = picture;
                    wizard->client.Push(picture);
                    update();
                }
            });
        }
    }
    if (now - s.placed_at > 400) {
        s.placed_at = now;
        s.strip->PlaceOver(Windows::Place(w.window));
    }
    if (s.reading && now - s.reading_at > ReadingMs) {
        s.reading = false;
    }
    if (!s.reading && w.client.Taken() > 0) {
        s.reading = true;
        s.reading_at = now;
        w.client.Test(QRectF(0, 0, 1, 1)); // WallRead has the answer
    }
    if (!s.runner.Attached() && (!s.runner.Running() || !s.runner.Fault().isEmpty() || now - s.engine_at > AttachMs)) {
        qInfo("add game: the engine did not start: %s", qPrintable(s.runner.Fault()));
        s.trouble = (s.runner.Fault().contains(QStringLiteral("crashed")) ? QStringLiteral("%1 CRASHED") : QStringLiteral("%1 DIDN'T START")).arg(Capitals(s.tool));
        WallAnswer(WallSteps::None);
        return;
    }
    // One line is enough where the hook said just that; after the last there is no more to try.
    if (s.judge.Lines() > 0 && now - s.lines_at > 700) {
        if (const QString thread = s.judge.Thread(); !thread.isEmpty()) {
            WallHooked(thread);
            return;
        }
        if (s.judge.Lines() >= AddCheck::Judge::Wanted) {
            WallAnswer(WallSteps::None);
            return;
        }
    }
    if (!s.runner.Running()) {
        s.trouble = (s.runner.Fault().contains(QStringLiteral("crashed")) ? QStringLiteral("%1 CRASHED") : QStringLiteral("%1 STOPPED")).arg(Capitals(s.tool));
        WallAnswer(WallSteps::None);
        return;
    }
    if (!s.judge.SawText() && !WallHooking() && now - s.began > NoTextMs) {
        WallAnswer(WallSteps::None);
        return;
    }
    if (s.strip) {
        s.strip->Say(WallHeading(), s.judge.Lines(), WallHooking() ? 0 : AddCheck::Judge::Wanted, Capitals(s.tool), s.judge.Latest());
    }
}

/// The thread of the engine in use is the game's text: kept as the wizard's hook.
void HomeWindow::WallHooked(const QString& thread) {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    HookOpen();
    HookSteps& h = *w.hook;
    h.way = s.way;
    h.script = {};
    h.program = w.game;
    h.chosen = {thread};
    s.hooked = true;
    s.said = s.judge.Said(thread);
    s.raws = s.judge.All(thread);
    s.clean = {Lines::Suggested(s.judge.Pairs(thread)), {}};
    qInfo("add game: cleaned of: %s", qPrintable(s.clean.kinds.join(QStringLiteral(", "))));
    WallAnswer(WallSteps::Hook);
}

void HomeWindow::WallAnswer(int kind) {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    const bool from_game = w.step == Wizard::Check;
    if (const QRectF area = s.judge.Area(); from_game && area.isValid()) {
        w.boxes = {{Lines::CleanArea(area), false}};
        w.box = 0;
    }
    s.answer = static_cast<WallSteps::Kind>(kind);
    if (from_game && s.answer == WallSteps::None && (s.judge.Lines() > 0 || !s.trouble.isEmpty())) {
        s.tried = {Hooks::KeyOf(s.way == HookSteps::LunaHook ? Hooks::Engine::Luna : Hooks::Engine::Textractor)};
    }
    s.focus = 0;
    w.by_ocr = s.answer == WallSteps::Ocr;
    s.runner.Stop();
    delete s.strip;
    w.step = Wizard::Answer;
    qInfo("add game: %s, %d lines", s.answer == WallSteps::Hook ? "text hook" : s.answer == WallSteps::Ocr ? "OCR" : "no hook", s.judge.Lines());
    if (from_game) {
        WallFront();
        sounds.Play(s.answer == WallSteps::None ? Sound::Refuse : Sound::Return);
    }
    update();
}

/// Furoshiki's own window comes to the front of the game's.
void HomeWindow::WallFront() {
    QWidget* top = window();
    if (top->isMinimized()) {
        top->showNormal();
    }
    top->raise();
    top->activateWindow();
#ifdef _WIN32
    // Windows lets only the program in front give that place away: this thread shares the input
    // of the one in front for as long as it takes.
    const HWND own = reinterpret_cast<HWND>(top->winId());
    if (const HWND front = GetForegroundWindow(); front != own) {
        const DWORD theirs = GetWindowThreadProcessId(front, nullptr), ours = GetCurrentThreadId();
        const bool joined = front != nullptr && theirs != ours && !IsHungAppWindow(front) && AttachThreadInput(ours, theirs, TRUE) != 0;
        BringWindowToTop(own);
        SetForegroundWindow(own);
        if (joined) {
            AttachThreadInput(ours, theirs, FALSE);
        }
    }
#endif
}

QString HomeWindow::WallHeading() const {
    const Wizard& w = *wizard;
    const WallSteps& s = *w.wall;
    switch (w.step) {
    case Wizard::Wall:
        return w.windows.isEmpty() ? QStringLiteral("START YOUR GAME") : QStringLiteral("CHOOSE YOUR GAME");
    case Wizard::Ready:
        return QStringLiteral("GETTING READY");
    case Wizard::Choice:
        return QStringLiteral("NO KNOWN TEXT HOOK");
    case Wizard::Clean:
        return QStringLiteral("CLEAN UP TEXT");
    case Wizard::Check:
        return WallHooking() ? QStringLiteral("GETTING READY") : QStringLiteral("CLICK THROUGH THE TEXT");
    default:
        return s.answer == WallSteps::Hook  ? s.said.isEmpty() ? QStringLiteral("TEXT HOOK FOUND") : QStringLiteral("TEXT HOOK WORKS")
               : s.answer == WallSteps::Ocr ? QStringLiteral("READ BY OCR")
               : s.answer == WallSteps::Own ? QStringLiteral("FUROSHIKI CAN PLAY THIS GAME")
               : !s.trouble.isEmpty()       ? s.trouble
               : s.tried.isEmpty()          ? QStringLiteral("NO TEXT FOUND")
                                            : QStringLiteral("NO TEXT HOOK WORKED");
    }
}

QList<HomeWindow::WallSteps::Action> HomeWindow::WallSteps::Actions(const Wizard& w) const {
    const WallSteps& s = *this;
    using S = WallSteps;
    if (w.step == Wizard::Wall) {
        return {{S::Files, QStringLiteral("OPEN A GAME FILE OR FOLDER")}};
    }
    if (w.step == Wizard::Check || (w.step == Wizard::Ready && s.failed.isEmpty())) {
        QList<S::Action> all{{S::Cancel, QStringLiteral("CANCEL")}};
        const bool hook = w.step == Wizard::Ready && s.testing && std::any_of(s.needs.cbegin(), s.needs.cend(), [](const Need& need) { return !need.done && need.key != QStringLiteral("ocr"); });
        if (hook) {
            all.append({S::StartOcr, QStringLiteral("START WITH OCR INSTEAD")});
        }
        return all;
    }
    if (s.editing) {
        QList<S::Action> all{{S::SaveRule, QStringLiteral("SAVE REPLACEMENT")}, {S::LeaveRule, QStringLiteral("CANCEL")}};
        if (s.edit_at >= 0) {
            all.append({S::DropRule, QStringLiteral("REMOVE")});
        }
        return all;
    }
    if (w.step == Wizard::Clean) {
        return {{S::SaveClean, QStringLiteral("SAVE")}, {S::Back, QStringLiteral("CANCEL")}, {S::AddRule, QStringLiteral("ADD REPLACEMENT")}};
    }
    const S::Action back{S::Back, QStringLiteral("BACK")};
    if (w.step == Wizard::Ready) {
        QList<S::Action> all{{S::Again, QStringLiteral("TRY AGAIN")}, back};
        if (s.testing) {
            all.append({S::StartOcr, QStringLiteral("START WITH OCR INSTEAD")});
        }
        return all;
    }
    if (w.step == Wizard::Choice) {
        QList<S::Action> all{{S::StartOcr, QStringLiteral("START WITH OCR")}};
        if (!s.tool.isEmpty()) {
            all.append({S::Test, QStringLiteral("TEST %1").arg(s.tool.toUpper())});
        }
        all.append(back);
        all.append({S::ChangeArea, QStringLiteral("EDIT TEXT AREAS")});
        return all;
    }
    switch (s.answer) {
    case S::Hook:
        return s.CanClean(w) ? QList<S::Action>{{S::Add, QStringLiteral("ADD GAME")}, {S::UseOcr, QStringLiteral("USE OCR INSTEAD")}, back, {S::AddRule, QStringLiteral("ADD REPLACEMENT")}}
                             : QList<S::Action>{{S::Add, QStringLiteral("ADD GAME")}, {S::UseOcr, QStringLiteral("USE OCR INSTEAD")}, back};
    case S::Ocr:
        return {{S::Add, QStringLiteral("ADD GAME")}, {S::ChangeArea, QStringLiteral("CHANGE TEXT AREA")}, back};
    case S::Own:
        return {{S::Add, QStringLiteral("ADD AND PLAY")}, {S::ReadWindow, QStringLiteral("READ THIS WINDOW INSTEAD")}, back};
    default: {
        QList<S::Action> all{{S::StartOcr, QStringLiteral("START WITH OCR")}, back, {S::Again, QStringLiteral("TRY AGAIN")}};
        if (!w.game.name.isEmpty()) {
            all.append({S::ChooseHook, QStringLiteral("CHOOSE TEXT HOOK")});
        }
        return all;
    }
    }
}

QStringList HomeWindow::WallSteps::Kinds() const {
    QStringList out = Lines::Offered(raws);
    for (const QString& kind : Lines::Kinds()) {
        if (clean.Has(kind) && !out.contains(kind)) {
            out.append(kind); // in use, and not in these lines
        }
    }
    return out;
}

int HomeWindow::WallSteps::RowCount() const {
    return editing ? 3 : static_cast<int>(Kinds().size() + clean.own.size());
}

Lines::Cleaning HomeWindow::WallSteps::Shown() const {
    Lines::Cleaning out = clean;
    if (editing) {
        Lines::Replacement now = draft;
        now.on = Lines::CanUse(draft);
        if (edit_at >= 0) {
            out.own[edit_at] = now;
        } else {
            out.own.append(now);
        }
    }
    return out;
}

bool HomeWindow::WallSteps::CanClean(const Wizard& w) const {
    return w.step == Wizard::Clean || (w.step == Wizard::Answer && answer == Hook && !raws.isEmpty());
}

void HomeWindow::WallRow(int row) {
    WallSteps& s = *wizard->wall;
    if (row < 0 || row >= s.RowCount()) {
        return;
    }
    s.focus = WallSteps::Rows + row;
    if (s.editing) {
        if (row == 2) {
            s.draft.regex = !s.draft.regex;
            s.mistake.clear();
            sounds.Play(Sound::Select);
        }
    } else if (const QStringList kinds = s.Kinds(); row < kinds.size()) {
        s.clean.Turn(kinds[row]);
        sounds.Play(Sound::Select);
    } else {
        Lines::Replacement& own = s.clean.own[row - kinds.size()];
        own.on = !own.on;
        sounds.Play(Sound::Select);
    }
    update();
}

void HomeWindow::WallEdit(int at) {
    WallSteps& s = *wizard->wall;
    s.editing = true;
    s.edit_at = at >= 0 && at < s.clean.own.size() ? at : -1;
    s.draft = s.edit_at >= 0 ? s.clean.own[s.edit_at] : Lines::Replacement{};
    s.mistake.clear();
    s.focus = WallSteps::Rows;
    update();
}

void HomeWindow::WallDo(int what) {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    switch (what) {
    case WallSteps::Files:
        sounds.Play(Sound::Select);
        w.door = 0;
        WizardGo(Wizard::Furoshiki);
        return;
    case WallSteps::Cancel:
    case WallSteps::Back:
        WallBack();
        return;
    case WallSteps::Again:
    case WallSteps::Test:
        sounds.Play(Sound::Select);
        if (what == WallSteps::Again && w.step == Wizard::Ready && s.then) {
            s.failed.clear();
            WallFetch(); // the download that failed
            return;
        }
        WallTest();
        return;
    case WallSteps::StartOcr:
        sounds.Play(Sound::Select);
        WallStartOcr();
        return;
    case WallSteps::ReadWindow:
        sounds.Play(Sound::Select);
        w.name = AddCheck::NameOf(w.window.title);
        WallLook();
        return;
    case WallSteps::UseOcr:
        sounds.Play(Sound::Select);
        WallStartOcr();
        return;
    case WallSteps::ChangeArea:
        sounds.Play(Sound::Select);
        s.area_from = w.step;
        s.boxes_before = w.boxes;
        s.outline_asked = s.outlined = true; // the user's areas are not replaced by the one that is found
        WizardOcr();
        return;
    case WallSteps::ChooseHook:
        sounds.Play(Sound::Select);
        HookMatch();
        return;
    case WallSteps::AddRule:
        sounds.Play(Sound::Select);
        WallEdit(-1);
        return;
    case WallSteps::SaveRule:
        if (!Lines::CanUse(s.draft, &s.mistake)) {
            sounds.Play(Sound::Refuse);
            update();
            return;
        }
        s.draft.on = true;
        if (s.edit_at >= 0) {
            s.clean.own[s.edit_at] = s.draft;
        } else {
            s.clean.own.append(s.draft);
        }
        sounds.Play(Sound::Select);
        s.editing = false;
        s.focus = 0;
        update();
        return;
    case WallSteps::DropRule:
        s.clean.own.removeAt(s.edit_at);
        WallBack();
        return;
    case WallSteps::LeaveRule:
        WallBack();
        return;
    case WallSteps::SaveClean: {
        sounds.Play(Sound::Select);
        const Lines::Cleaning clean = s.clean;
        const auto done = std::move(s.clean_done);
        s.clean_done = nullptr;
        CloseWizard();
        if (done) {
            done(&clean);
        }
        return;
    }
    default:
        WallAdd();
        return;
    }
}

/// A test's: the hook chosen by hand for the window that was chosen on the wall.
void HomeWindow::WallByHand() {
    if (WallOn() && wizard->step != Wizard::Wall) {
        WallAnswer(WallSteps::None);
        WallDo(WallSteps::ChooseHook);
    }
}

void HomeWindow::WallAdd() {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    if (s.answer == WallSteps::Own) {
        QString path = s.ids.value(w.game.path).isEmpty() ? QString() : w.game.path;
        if (path.isEmpty()) {
            // An emulator's window says which game it plays, and not where its file is.
            for (const Game& game : library.games) {
                if (game.id == s.own_id && !IsMissing(game)) {
                    path = game.path;
                }
            }
        }
        if (path.isEmpty()) {
            if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
                Say(QStringLiteral("Couldn't open the file chooser: there is no display"));
                return;
            }
            path = QFileDialog::getOpenFileName(this, QStringLiteral("Choose %1 file").arg(w.name));
        }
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
        return;
    }
    const QString name = w.name.trimmed();
    if (name.isEmpty()) {
        sounds.Play(Sound::Refuse);
        Say(QStringLiteral("Enter a name first"));
        return;
    }
    const QString id = s.answer == WallSteps::Hook ? HookTitle(name) : AddWindowTitle(name, w.window.title, w.boxes[0].rect, w.picture, w.boxes.mid(1));
    if (id.isEmpty()) {
        return;
    }
    // The title keeps what the other way of reading needs too, so that it can be changed over.
    Lines::Sources sources = Lines::Load(SharedFolder());
    QString path;
    for (Lines::Title& title : sources.titles) {
        if (title.id != id) {
            continue;
        }
        title.window = w.window.title;
        title.area = w.boxes[0].rect;
        title.more = w.boxes.mid(1);
        title.clean = s.hooked ? s.clean : Lines::Cleaning();
        if (s.answer == WallSteps::Ocr) {
            const bool game = !w.game.name.isEmpty() && Lines::EmulatorConsole(w.window.title, true).isEmpty() && Lines::EmulatorConsole(w.game.name, false).isEmpty();
            title.process = game ? w.game.name : QString();
            title.path = game ? w.game.path : QString();
            title.tried = s.tried;
            if (s.hooked && w.hook) {
                // OCR was preferred to a hook that is there: it is kept, and not offered again.
                const Lines::Title hook = HookFields();
                title.engine = hook.engine;
                title.script = hook.script;
                title.threads = hook.threads;
                title.hooks = QStringLiteral("kept");
            } else if (HookTry::CanTry(title)) {
                title.hooks = QStringLiteral("try");
            }
        }
        path = Lines::PathOf(title);
    }
    Lines::Save(SharedFolder(), sources);
    shelf_want = id;
    shelf_section = 0;
    shelf_stale = true;
    shelf_stage = shelf_log = false;
    // Its game is open: it is read from now on, and is in front again.
    const Windows::Entry window = w.window;
    qInfo("add game: added, read by %s", s.answer == WallSteps::Hook ? "text hook" : "OCR");
    CloseWizard();
    if (core_player) {
        SetPages(false);
        core_player(Lines::AppKey, path);
        Windows::Raise(window);
    }
}

void HomeWindow::WallAccept() {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    if (w.step == Wizard::Wall && w.row < w.windows.size()) {
        WallChoose(w.row);
        return;
    }
    if (s.focus >= WallSteps::Rows && s.CanClean(w)) {
        if (s.editing && s.focus < WallSteps::Rows + 2) {
            WallDo(WallSteps::SaveRule);
        } else {
            WallRow(s.focus - WallSteps::Rows);
        }
        return;
    }
    const QList<WallSteps::Action> all = s.Actions(w);
    WallDo(all[std::clamp(w.step == Wizard::Wall ? 0 : s.focus, 0, static_cast<int>(all.size()) - 1)].what);
}

void HomeWindow::WallKey(int key) {
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    if (key == Qt::Key_Space && s.CanClean(w) && s.focus >= WallSteps::Rows) {
        WallRow(s.focus - WallSteps::Rows);
        return;
    }
    const bool across = key == Qt::Key_Left || key == Qt::Key_Right, along = key == Qt::Key_Up || key == Qt::Key_Down;
    if (!across && !along) {
        return;
    }
    const int by = key == Qt::Key_Left || key == Qt::Key_Up ? -1 : 1;
    int& at = w.step == Wizard::Wall ? w.row : s.focus;
    int next = at;
    if (w.step == Wizard::Wall) {
        // Down from the last row goes to the link under the wall.
        const int count = static_cast<int>(w.windows.size()), columns = GridFor(count).columns;
        const int last_row = (count - 1) / columns;
        if (across) {
            next = std::clamp(at + by, 0, count);
        } else if (by > 0) {
            next = at / columns < last_row ? std::min(at + columns, count - 1) : count;
        } else {
            next = at == count ? std::max(0, count - 1) : at >= columns ? at - columns : at;
        }
    } else if (w.step == Wizard::Choice) {
        // From the top: the test, OCR, the text areas; Back is at the left.
        const int edit = static_cast<int>(s.Actions(w).size()) - 1, back = edit - 1;
        QList<int> column{0, edit};
        if (!s.tool.isEmpty()) {
            column.prepend(1);
        }
        const int row = static_cast<int>(column.indexOf(at));
        next = row < 0 ? (by > 0 && along ? at : 0) : along ? column[std::clamp(row + by, 0, static_cast<int>(column.size()) - 1)] : by < 0 ? back : at;
    } else if (s.CanClean(w)) {
        // From the top: the rows, the link under them, OCR, the button; the other links are at the left.
        const QList<WallSteps::Action> all = s.Actions(w);
        const auto at_of = [&](WallSteps::Do what) {
            return static_cast<int>(std::find_if(all.cbegin(), all.cend(), [&](const WallSteps::Action& one) { return one.what == what; }) - all.cbegin());
        };
        QList<int> column;
        for (int row = 0; row < s.RowCount(); ++row) {
            column.append(WallSteps::Rows + row);
        }
        for (const WallSteps::Do what : {WallSteps::AddRule, WallSteps::UseOcr}) {
            if (const int link = at_of(what); link < all.size()) {
                column.append(link);
            }
        }
        column.append(0);
        const int row = static_cast<int>(column.indexOf(at)), own = at - WallSteps::Rows - static_cast<int>(s.Kinds().size());
        if (along) {
            next = row < 0 ? 0 : column[std::clamp(row + by, 0, static_cast<int>(column.size()) - 1)];
        } else if (by > 0 && !s.editing && own >= 0) {
            sounds.Play(Sound::Select);
            WallEdit(own);
            return;
        } else if (at == 0 || row < 0) {
            QList<int> foot;
            for (const WallSteps::Do what : {WallSteps::Back, WallSteps::LeaveRule, WallSteps::DropRule}) {
                if (const int link = at_of(what); link < all.size()) {
                    foot.append(link);
                }
            }
            foot.append(0);
            next = foot[std::clamp(static_cast<int>(foot.indexOf(at)) + by, 0, static_cast<int>(foot.size()) - 1)];
        }
    } else {
        next = std::clamp(at + by, 0, static_cast<int>(s.Actions(w).size()) - 1);
    }
    if (next != at) {
        at = next;
        sounds.Play(Sound::Move);
        update();
    }
}

bool HomeWindow::WallHover(int kind, int index) {
    if (!WallOn() || kind != 40 || wizard->step != Wizard::Wall || index >= wizard->windows.size()) {
        return false;
    }
    if (wizard->row != index) {
        wizard->row = index;
        sounds.Play(Sound::Move);
    }
    return true;
}

/// The two ways to go on where no hook is known: the one in hand is marked, and Enter's.
void HomeWindow::PaintChoice(QPainter& p, double y) {
    const ShelfLook& l = *shelf_look;
    const WallSteps& s = *wizard->wall;
    const QFont head = ShelfFont(l.display, 15, 0.02), label = ShelfFont(l.mono, 13, 0.09);
    const QList<WallSteps::Action> actions = s.Actions(*wizard);
    const double wide = ShelfRight - WallSide;
    constexpr double Tall = 78;
    p.fillRect(QRectF(WallSide, y, wide, 1), l.rule);
    // The hook test stands first, as the way that reads best where it works.
    for (const WallSteps::Do what : {WallSteps::Test, WallSteps::StartOcr}) {
        const auto action = std::find_if(actions.cbegin(), actions.cend(), [&](const WallSteps::Action& each) { return each.what == what; });
        if (action == actions.cend()) {
            continue;
        }
        const QRectF row(WallSide, y, wide, Tall);
        const bool on = actions.value(s.focus).what == what;
        const double lit = Ease(41, what, ShelfHovered(41, what));
        p.fillRect(row.adjusted(0, 1, 0, 0), Mix(l.ground, l.ink, on ? 0.08 : 0.04 * lit));
        if (on) {
            p.fillRect(QRectF(row.left(), row.top() + 1, 4, Tall - 1), l.accent);
        }
        Put(p, head, WallSide + 20, y + 32, action->label, l.ink);
        Put(p, label, WallSide + 20, y + 57, what == WallSteps::Test ? QStringLiteral("CLICK THROUGH TEXT IN THE GAME") : wizard->boxes.size() > 1 ? QStringLiteral("READS THE OUTLINED TEXT AREAS") : QStringLiteral("READS THE OUTLINED TEXT AREA"), l.muted);
        p.fillRect(QRectF(WallSide, y + Tall, wide, 1), l.rule);
        shelf_hits.append({row, 41, what});
        y += Tall;
    }
}

/// What is taken out of the hook's lines, from `y` down to `low`: a row with a tick for each kind
/// and for each replacement of the user's own; or the replacement that is being written.
void HomeWindow::PaintClean(QPainter& p, double y, double low) {
    const ShelfLook& l = *shelf_look;
    const WallSteps& s = *wizard->wall;
    const QFont label = ShelfFont(l.mono, 13, 0.09), row_face = ShelfFont(l.mono, 14, 0.07), plain = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 14);
    const double wide = ShelfRight - WallSide;
    const auto tick = [&](double x, double middle, bool on) {
        const QRectF box(x + 0.5, middle - 8.5, 17, 17);
        p.setPen(QPen(on ? l.ink : l.muted, 1));
        p.setBrush(on ? QBrush(l.ink) : QBrush(Qt::NoBrush));
        p.drawRect(box);
        if (on) {
            p.save();
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(l.ground, 2));
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(QPolygonF{{box.left() + 4, box.top() + 9}, {box.left() + 7.2, box.top() + 12.2}, {box.left() + 13, box.top() + 5.4}});
            p.restore();
        }
    };
    const auto lit_row = [&](const QRectF& row, int index) {
        const bool on = s.focus == WallSteps::Rows + index;
        p.fillRect(row, Mix(l.ground, l.ink, on ? 0.08 : 0.04 * Ease(42, index, ShelfHovered(42, index))));
        if (on) {
            p.fillRect(QRectF(row.left(), row.top(), 3, row.height()), l.accent);
        }
        shelf_hits.append({row, 42, index});
    };
    if (s.editing) {
        const QFont typed = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 18);
        for (const int field : {0, 1}) {
            Put(p, label, WallSide, y, field == 0 ? QStringLiteral("FIND") : QStringLiteral("REPLACE WITH"), l.muted);
            Field(p, l, typed, WallSide, y + 28, wide, field == 0 ? s.draft.find : s.draft.with, QString(), s.focus == WallSteps::Rows + field);
            shelf_hits.append({QRectF(WallSide, y - 14, wide, 56), 42, field});
            y += 66;
        }
        const QRectF row(WallSide, y - 12, wide, 34);
        lit_row(row, 2);
        tick(WallSide + 12, row.center().y(), s.draft.regex);
        Put(p, row_face, WallSide + 44, row.center().y() + 5, QStringLiteral("REGULAR EXPRESSION"), l.ink);
        if (!s.mistake.isEmpty()) {
            Put(p, label, WallSide, row.bottom() + 26, Capitals(s.mistake), l.accent);
        }
        return;
    }
    if (wizard->step != Wizard::Clean) {
        Put(p, label, WallSide, y, QStringLiteral("CLEAN UP"), l.muted);
    }
    y += 12;
    const QStringList kinds = s.Kinds();
    const int count = s.RowCount();
    const double room = low - 40 - y;
    const double tall = std::clamp(room / std::max(1, count), 26.0, 36.0);
    // Where there are more than fit, the one in hand is among those shown.
    const int fit = std::max(1, static_cast<int>(room / tall)), in_hand = s.focus - WallSteps::Rows;
    const int first = std::clamp(in_hand - fit + 1, 0, std::max(0, count - fit));
    p.fillRect(QRectF(WallSide, y, wide, 1), l.rule);
    for (int i = first; i < std::min(count, first + fit); ++i) {
        const QRectF row(WallSide, y + 1, wide, tall - 1);
        lit_row(row, i);
        const bool own = i >= kinds.size();
        const Lines::Replacement* mine = own ? &s.clean.own[i - kinds.size()] : nullptr;
        tick(WallSide + 12, row.center().y(), own ? mine->on : s.clean.Has(kinds[i]));
        const QString name = own ? QStringLiteral("REPLACE") : Capitals(Lines::KindName(kinds[i]));
        const double left = WallSide + 44 + Put(p, row_face, WallSide + 44, row.center().y() + 5, name, l.ink) + 16;
        const QString side = !own ? Lines::Example(kinds[i], s.raws) : mine->with.isEmpty() ? mine->find : mine->find + QStringLiteral(" → ") + mine->with;
        const QString shown = Paint::Fit(side, plain, ShelfRight - 8 - left);
        const double span = QFontMetricsF(plain).horizontalAdvance(shown), from = ShelfRight - 8 - span;
        Put(p, plain, from, row.center().y() + 5, shown, l.muted);
        if (own) {
            // Its text opens it again.
            const int at = i - static_cast<int>(kinds.size());
            p.fillRect(QRectF(from, row.center().y() + 9, span, 1), Mix(l.muted, l.ink, Ease(43, at, ShelfHovered(43, at))));
            shelf_hits.insert(shelf_hits.size() - 1, {QRectF(from - 6, row.top(), span + 12, row.height()), 43, at});
        }
        y += tall;
        p.fillRect(QRectF(WallSide, y, wide, 1), l.rule);
    }
}

void HomeWindow::PaintWall(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    Wizard& w = *wizard;
    WallSteps& s = *w.wall;
    const QFont link = ShelfFont(l.mono, 13, 0.09), label = ShelfFont(l.mono, 13, 0.09), plain = ShelfFont(l.mono, 15, 0.05);
    const QFont title_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 15);
    const QList<WallSteps::Action> actions = s.Actions(w);

    Put(p, ShelfFont(l.mono, 13, 0.09), ShelfLeft, 49, w.step == Wizard::Clean ? Capitals(w.name) : QStringLiteral("ADD GAME"), l.ink);
    Put(p, ShelfFont(l.mono, 13, 0.09), ShelfRight, 49, shelf_minute, l.ink, 1);
    p.fillRect(QRectF(ShelfLeft, 64, ShelfRight - ShelfLeft, 1), l.rule);
    Put(p, ShelfFont(l.display, 27, 0.02), ShelfLeft, 116, WallHeading(), l.ink);

    // A link: underlined, the line in full ink under the pointer or in hand.
    const auto put_link = [&](double x, double y, const WallSteps::Action& action, bool right, const QColor& ink) {
        const bool in_hand = w.step == Wizard::Wall ? w.row >= w.windows.size() : actions.value(s.focus).what == action.what && s.focus > 0;
        const double lit = Ease(41, action.what, ShelfHovered(41, action.what) || in_hand);
        const double wide = QFontMetricsF(link).horizontalAdvance(action.label), left = right ? x - wide : x;
        Put(p, link, left, y, action.label, Mix(ink, l.ink, lit));
        p.fillRect(QRectF(left, y + 7, wide, in_hand ? 2 : 1), Mix(l.muted, in_hand ? l.accent : l.ink, lit));
        shelf_hits.append({QRectF(left - 8, y - 22, wide + 16, 38), 41, action.what});
        return wide;
    };

    if (w.step == Wizard::Wall) {
        const int count = static_cast<int>(w.windows.size());
        const WallGrid grid = GridFor(count);
        // The rows go so that the one in hand is whole.
        const double room = WallLow - WallTop, most = std::max(0.0, ((count + grid.columns - 1) / grid.columns * grid.pitch - 18 - room) / grid.pitch);
        const int row = std::min(w.row, std::max(0, count - 1)) / grid.columns;
        double to = s.scroll;
        if (row < to) {
            to = row;
        } else if ((row + 1 - to) * grid.pitch - 18 > room) {
            to = row + 1 - (room + 18) / grid.pitch;
        }
        GlideTo(s.scroll, std::clamp(to, 0.0, most), 0.06);
        p.save();
        p.setClipRect(QRectF(ShelfLeft - 4, WallTop - 4, ShelfRight - ShelfLeft + 8, room + 8));
        for (int i = 0; i < count; ++i) {
            const QRectF box(ShelfLeft + i % grid.columns * (grid.wide + grid.gap), WallTop + (i / grid.columns - s.scroll) * grid.pitch, grid.wide, grid.tall);
            if (box.bottom() + 34 < WallTop || box.top() > WallLow) {
                continue;
            }
            const bool on = i == w.row;
            const Windows::Shot shot = w.shots.value(i);
            p.fillRect(box, l.raised);
            if (!shot.picture.isNull()) {
                p.drawImage(Inside(box, shot.picture.size()), shot.picture);
            } else if (shot.at >= 0) {
                Put(p, ShelfFont(l.mono, 12, 0.09), box.center().x(), box.center().y() + 4, QStringLiteral("NO PREVIEW"), l.muted, 2);
            }
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(on ? l.ink : l.rule, on ? 3 : 1));
            p.drawRect(on ? box.adjusted(-0.5, -0.5, 0.5, 0.5) : box.adjusted(0.5, 0.5, -0.5, -0.5));
            double end = box.right();
            if (WallHas(w.windows[i], w.window_programs.value(i))) {
                end -= Put(p, ShelfFont(l.mono, 12, 0.09), end, box.bottom() + 24, QStringLiteral("IN LIBRARY"), l.muted, 1) + 12;
            }
            Put(p, title_face, box.left(), box.bottom() + 25, Paint::Fit(w.windows[i].title, title_face, end - box.left()), on ? l.ink : l.muted);
            if (on) {
                s.chosen_at = Inside(box, shot.picture.size());
            }
            const QRectF hit = QRectF(box.adjusted(0, 0, 0, 34)).intersected(QRectF(ShelfLeft, WallTop, ShelfRight - ShelfLeft, room));
            shelf_hits.append({hit, 40, i});
        }
        p.restore();
        if (count == 0 && w.listed_at >= 0) {
            Put(p, ShelfFont(l.mono, 16, 0.09), ShelfLeft, WallTop + 18, QStringLiteral("NO GAME WINDOWS OPEN"), l.muted);
        }
        PutFoot(p, ShelfFont(l.mono, 9.5, 0.14), count == 0 ? QStringLiteral("ESC CLOSE") : QStringLiteral("ENTER CHOOSE   ESC CLOSE"));
    } else if (w.step == Wizard::Clean) {
        // The last lines as they are kept with this choice, the newest last.
        const QFont line_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 20);
        Put(p, label, ShelfLeft, WallTop + 14, QStringLiteral("RECENT LINES"), l.muted);
        const Lines::Cleaning shown = s.Shown();
        QList<std::pair<QString, double>> fit; // the newest that there is room for, and how tall each is
        double room = WallLow - WallTop - 34;
        for (qsizetype i = s.raws.size() - 1; i >= 0; --i) {
            const QString text = Lines::Normalise(Lines::Cleaned(shown, s.raws[i]));
            const double tall = QFontMetricsF(line_face).boundingRect(QRectF(0, 0, ShotWide, 400), Qt::TextWordWrap | Qt::AlignLeft, text.isEmpty() ? QStringLiteral(" ") : text).height();
            room -= tall + 18;
            if (room < -18) {
                break;
            }
            fit.prepend({text, tall});
        }
        double at = WallTop + 34;
        for (const auto& [text, tall] : fit) {
            Wrapped(p, line_face, QRectF(ShelfLeft, at, ShotWide, tall + 1), text, l.ink);
            at += tall + 18;
        }
        PaintClean(p, WallTop + 14, 600);
        if (!s.editing) {
            put_link(ShelfRight, 614, actions[2], true, l.muted);
        }
    } else {
        // The picture in hand on the left, grown there from its place on the wall.
        QRectF box(ShelfLeft, WallTop, ShotWide, ShotTall);
        if (!w.picture.isNull()) {
            const QSizeF size = QSizeF(w.picture.size()).scaled(box.size(), Qt::KeepAspectRatio);
            box = QRectF(box.topLeft(), size);
        }
        const double t = std::clamp(static_cast<double>(clock.elapsed() - s.grow_at) / GrowMs, 0.0, 1.0);
        if (t < 1 && s.from.isValid()) {
            const double eased = 1 - std::pow(1 - t, 3);
            const auto between = [&](double a, double b) { return a + (b - a) * eased; };
            box = QRectF(between(s.from.x(), box.x()), between(s.from.y(), box.y()), between(s.from.width(), box.width()), between(s.from.height(), box.height()));
        }
        p.fillRect(box, l.raised);
        if (!w.picture.isNull()) {
            p.drawImage(box, w.picture);
        } else {
            Put(p, title_face, box.center().x(), box.center().y() + 5, Paint::Fit(w.window.title, title_face, box.width() - 40), l.ink, 2);
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(l.rule, 1));
        p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        const bool outlined = w.step == Wizard::Choice || (w.step == Wizard::Answer && (s.answer == WallSteps::Ocr || s.answer == WallSteps::None));
        if (outlined && t >= 1 && !w.picture.isNull()) {
            p.setPen(QPen(l.accent, 2));
            for (const Lines::Box& one : w.boxes) {
                p.drawRect(QRectF(box.left() + one.rect.x() * box.width(), box.top() + one.rect.y() * box.height(), one.rect.width() * box.width(), one.rect.height() * box.height()));
            }
        }
        const double wide = ShelfRight - WallSide;
        double y = WallTop + 14;
        if (w.step == Wizard::Ready) {
            if (!s.checking.isEmpty()) {
                Put(p, plain, WallSide, y, QStringLiteral("CHECKING THE TEXT HOOK"), l.ink);
                Put(p, label, WallSide, y + 24, Capitals(s.checking), l.muted);
            } else if (s.failed.isEmpty()) {
                bool running = true; // the first that is not there yet
                for (const WallSteps::Need& need : s.needs) {
                    const qint64 got = need.done ? need.size : !running ? 0 : std::min(need.size, need.key == QStringLiteral("ocr") ? (w.download ? w.download_done : 0) : s.fetch ? s.fetch->Bytes() : 0);
                    running = running && need.done;
                    const double share = need.done ? 1 : need.size > 0 ? static_cast<double>(got) / static_cast<double>(need.size) : 0;
                    const auto millions = [](qint64 bytes) { return bytes > 0 && bytes < 9500000 ? QString::number(bytes / 1e6, 'f', 1) : QString::number(qRound64(bytes / 1e6)); };
                    Put(p, plain, WallSide, y, Capitals(need.name), l.ink);
                    Put(p, plain, ShelfRight, y, QStringLiteral("%1 OF %2 MB").arg(millions(got), millions(need.size)), l.muted, 1);
                    Put(p, label, WallSide, y + 24, need.does, l.muted);
                    p.fillRect(QRectF(WallSide, y + 40, wide, 4), l.rule);
                    p.fillRect(QRectF(WallSide, y + 40, wide * share, 4), l.ink);
                    y += 84;
                }
            } else {
                Wrapped(p, plain, QRectF(WallSide, WallTop, wide, 300), Capitals(s.failed), l.ink);
            }
        } else if (w.step == Wizard::Check) {
            if (!WallHooking()) {
                for (int i = 0; i < AddCheck::Judge::Wanted; ++i) {
                    p.fillRect(QRectF(WallSide + i * 32, WallTop, 26, 4), i < s.judge.Lines() ? l.ink : l.rule);
                }
            }
        } else {
            Put(p, label, WallSide, y, QStringLiteral("NAME"), l.muted);
            y += 36;
            const QFont name_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 24);
            if (w.step == Wizard::Answer && s.answer == WallSteps::Own) {
                Put(p, name_face, WallSide, y, Paint::Fit(w.name, name_face, wide), l.ink);
            } else {
                Field(p, l, name_face, WallSide, y, wide, w.name, QString(), !s.editing);
            }
            y += 54;
            if (w.step == Wizard::Choice) {
                PaintChoice(p, y - 14);
                put_link(ShelfRight, y - 14 + (s.tool.isEmpty() ? 78 : 156) + 36, actions.last(), true, l.muted);
            } else if (s.answer == WallSteps::None) {
                if (s.tried.isEmpty()) {
                    Wrapped(p, plain, QRectF(WallSide, y, wide, 200), QStringLiteral("SHOW A LINE OF JAPANESE TEXT IN THE GAME, THEN TRY AGAIN."), l.ink);
                } else {
                    Put(p, label, WallSide, y, QStringLiteral("TRIED"), l.muted);
                    Put(p, plain, WallSide, y + 28, s.tool, l.ink);
                }
            } else {
                if (!s.said.isEmpty()) {
                    Put(p, label, WallSide, y, QStringLiteral("TEXT"), l.muted);
                    const Lines::Cleaning shown = s.Shown();
                    const QString text = Lines::Normalise(Lines::Cleaned(shown, s.said));
                    const double most = s.CanClean(w) ? 92 : 150;
                    const double tall = Wrapped(p, ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 21), QRectF(WallSide, y + 10, wide, most), text, l.ink);
                    y += 10 + std::clamp(tall, 68.0, most) + 34;
                }
                if (s.CanClean(w)) {
                    PaintClean(p, y, 600);
                    if (!s.editing) {
                        put_link(ShelfRight, 588, actions.last(), true, l.muted);
                        Put(p, plain, WallSide, 626, HookReadBy(), l.ink);
                        put_link(ShelfRight, 626, actions[1], true, l.muted);
                    }
                } else {
                Put(p, label, WallSide, y, QStringLiteral("READ BY"), l.muted);
                Put(p, plain, WallSide, y + 28, s.answer == WallSteps::Hook ? HookReadBy() : s.answer == WallSteps::Ocr ? QStringLiteral("OCR") : QStringLiteral("FUROSHIKI SCRIPT"), l.ink);
                put_link(ShelfRight, y + 28, actions[1], true, l.muted);
                }
            }
        }
    }

    // The foot: links on the left, the button on the right.
    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    double x = ShelfLeft;
    const WallSteps::Do main = w.step == Wizard::Choice ? actions.value(s.focus).what : actions.first().what;
    for (const WallSteps::Action& action : actions) {
        const bool choice = w.step == Wizard::Choice && (action.what == WallSteps::Test || action.what == WallSteps::StartOcr);
        const bool side = action.what == WallSteps::UseOcr || action.what == WallSteps::ChangeArea || action.what == WallSteps::ReadWindow || action.what == WallSteps::AddRule;
        if (choice && action.what != (main == WallSteps::Test ? WallSteps::Test : WallSteps::StartOcr)) {
            continue; // a row of the choice; the button is for the one in hand
        }
        const bool button = choice || (action.what == main && (main == WallSteps::Add || main == WallSteps::Again || main == WallSteps::StartOcr || main == WallSteps::SaveRule || main == WallSteps::SaveClean));
        const QString said = !choice ? action.label : action.what == WallSteps::Test ? QStringLiteral("TEST") : QStringLiteral("START");
        if (button) {
            const QFont face = ShelfFont(l.display, 15, 0.02);
            const double span = QFontMetricsF(face).horizontalAdvance(said) + 80;
            const QRectF key(ShelfRight - span, 655, span, 38);
            const double lit = Ease(41, action.what, ShelfHovered(41, action.what));
            p.fillRect(key, s.focus == 0 || (s.editing && s.focus >= WallSteps::Rows && s.focus < WallSteps::Rows + 2) || (choice && main != WallSteps::Back && main != WallSteps::ChangeArea) ? l.ink : Mix(l.ground, l.ink, 0.72));
            p.fillRect(QRectF(key.left(), key.bottom() - 4 * lit, key.width(), 4 * lit), l.accent);
            Put(p, face, key.center().x(), key.center().y() + 5.4, said, l.ground, 2);
            shelf_hits.append({key, 41, action.what});
        } else if (!side) {
            x += put_link(x, 678, action, false, l.ink) + 28;
        }
    }
    if (!notice.isEmpty()) {
        const QFont say = ShelfFont(l.text, 14);
        const double left = std::max(x, SheetW / 2 - 200);
        Put(p, say, left, 678, Paint::Fit(notice, say, ShelfRight - 260 - left), l.ink);
    }
}
