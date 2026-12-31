// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// First-run setup flow: on first launch with nothing configured, opens a 4-step setup flow styled
// like the Add game wizard: 1) game folders, 2) cores, 3) dictionaries, and 4) optional Anki setup.
// The four are named along the top, and a click on one goes to it. Escape goes back a step. Reuses the wizard container (Wizard::welcome) for
// input and transitions.
// Can be reopened from Settings › About › Run setup again.
// Included by home_window.cpp after wizard_page.inc, inside namespace Home.

namespace {

constexpr const char* WelcomeNames[] = {"GAME FOLDERS", "CORES", "DICTIONARIES", "ANKI"};

struct WelcomeCorePlan {
    QStringList ids;
    QStringList systems;
    qint64 bytes{};
    int installed{};
    int available{};
    bool offline{};
    QString problem;
};

bool HasSavedConsoleData(const QString& shared_folder) {
    const QDir consoles_dir(shared_folder + QStringLiteral("/program/consoles"));
    if (!consoles_dir.exists()) {
        return false;
    }
    for (const QString& entry : consoles_dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QDir saves(consoles_dir.filePath(entry + QStringLiteral("/saves")));
        if (saves.exists() && !saves.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot).isEmpty()) {
            return true;
        }
    }
    return false;
}

WelcomeCorePlan PlanWelcomeCores(const Library& library, CoreShelf* cores, QSet<QString> needed_consoles) {
    WelcomeCorePlan plan;
    if (cores == nullptr) {
        return plan;
    }
    plan.offline = cores->Offline();
    plan.problem = cores->IndexProblem();
    needed_consoles.unite(ConsolesIn(library));
    const QList<CoreRow> rows = cores->Cores();
    for (const CoreRow& row : rows) {
        plan.installed += row.installed ? 1 : 0;
        plan.available += row.listed && row.download_size > 0 && row.needs_program.isEmpty() ? 1 : 0;
    }
    const MissingCores missing = MissingFor(rows, needed_consoles);
    plan.ids = missing.ids;
    plan.systems = missing.systems;
    plan.bytes = missing.bytes;
    return plan;
}

} // namespace

void HomeWindow::OpenWelcome() {
    OpenWelcomeAt(0);
}

void HomeWindow::OpenWelcomeAt(int step, bool add) {
    OpenWizard();
    Wizard& w = *wizard;
    w.welcome = true;
    // Setup has its own Cores step. Do not ask a second time on the next launch.
    QSettings().setValue(QStringLiteral("cores/migration_offered"), true);
    w.welcome_step = std::clamp(step, 0, 3);
    w.welcome_add = add;
    w.welcome_dict_started = false;
    w.welcome_cores_started = false;
    w.row = 0;
    if (cores != nullptr && !cores->Fetched()) {
        cores->Refresh();
    }
    // "shown" is written when the last step is left (WelcomeNext). Until then the step is kept, so
    // that the next start can go on from it (WelcomeIfFirst).
    QSettings().setValue(QStringLiteral("welcome/step"), w.welcome_step);
    update();
}

bool HomeWindow::WelcomeIfFirst() {
    if (!ReadingMode()) {
        return false; // its steps set up reading
    }
    // A first start: never shown before, and nothing here yet (no game, no dictionary, no saves).
    QSettings settings;
    if (settings.value(QStringLiteral("welcome/shown")).toBool() || wizard_on || dry_welcome_off) {
        return false;
    }
    const bool has_dicts = setting_value && !setting_value(QStringLiteral("Dictionaries")).startsWith(QStringLiteral("NONE"));
    const bool has_saves = HasSavedConsoleData(SharedFolder());
    // Left half way with something set up: asked about once. With nothing set up it just opens.
    const int step = std::max(settings.value(QStringLiteral("welcome/step"), -1).toInt(), 0);
    if (settings.contains(QStringLiteral("welcome/step")) && (step > 0 || has_dicts || !library.games.isEmpty())) {
        settings.setValue(QStringLiteral("welcome/shown"), true);
        settings.remove(QStringLiteral("welcome/step"));
        OpenChoices(QStringLiteral("SETUP IS NOT FINISHED"), {QStringLiteral("Continue setup"), QStringLiteral("Skip")}, 0,
                    [this, next = std::clamp(step, 0, 3)](int index) {
                        if (index == 0) {
                            QSettings().remove(QStringLiteral("welcome/shown")); // closed half way again, it asks again
                            OpenWelcomeAt(next);
                        }
                    });
        return true;
    }
    if (!library.games.isEmpty() || has_dicts || has_saves) {
        settings.setValue(QStringLiteral("welcome/shown"), true); // existing user profile
        return false;
    }
    OpenWelcome();
    return true;
}

int HomeWindow::WelcomeRows() const {
    const Wizard& w = *wizard;
    if (w.welcome_step == 0) {
        return 3; // Add game folder, Add game another way, Continue / Not now
    }
    if (w.welcome_step == 1) {
        const WelcomeCorePlan plan = PlanWelcomeCores(library, cores, core_hints);
        return !plan.ids.isEmpty() ? 3 : 2;
    }
    if (w.welcome_step == 2) {
        return 3; // Download recommended, Choose your own, Continue / Not now
    }
    return 2; // Set up Anki, Done / Not now
}

void HomeWindow::WelcomeNext() {
    Wizard& w = *wizard;
    if (w.welcome_step < 3) {
        ++w.welcome_step;
        QSettings().setValue(QStringLiteral("welcome/step"), w.welcome_step);
        w.row = 0;
        wizard_seen_step = -1; // the next step comes in as a step does
        if (w.welcome_step == 1 && cores != nullptr && !cores->Fetched()) {
            cores->Refresh();
        }
        sounds.Play(Sound::Select);
        update();
        return;
    }
    const bool add = w.welcome_add;
    QSettings().setValue(QStringLiteral("welcome/shown"), true);
    QSettings().remove(QStringLiteral("welcome/step"));
    CloseWizard();
    SetPages(false);
    sounds.Play(Sound::Select);
    if (add) {
        OpenWizard(); // "Add game another way", asked for at the game folders step
    } else if ((cores == nullptr || !cores->Work().busy) && (dictionaries == nullptr || !dictionaries->Work().busy)) {
        Say(QStringLiteral("Setup is done. To run it again: Settings › About › Run setup again."));
    }
}

void HomeWindow::WelcomeAccept() {
    Wizard& w = *wizard;
    const int rows = WelcomeRows();
    w.row = std::clamp(w.row, 0, rows - 1);
    if (w.row == rows - 1) {
        WelcomeNext(); // not now / continue
        return;
    }
    if (w.welcome_step == 0) {
        if (w.row == 0) {
            if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
                Say(QStringLiteral("Couldn't open the folder chooser: there is no display."));
                return;
            }
            if (play != nullptr) {
                GameFolders(QStringLiteral("all"), QString(), false);
            } else {
                sounds.Play(Sound::Refuse);
            }
            update();
            return;
        }
        w.welcome_add = true;
        WelcomeNext();
        return;
    }
    if (w.welcome_step == 1) {
        const WelcomeCorePlan plan = PlanWelcomeCores(library, cores, core_hints);
        if (!plan.ids.isEmpty() && w.row == 0) {
            if (cores != nullptr) {
                cores->Install(plan.ids);
                w.welcome_cores_started = true;
                WelcomeNext();
            } else {
                sounds.Play(Sound::Refuse);
            }
            update();
            return;
        }
        // Choose cores / Open cores (works offline for From file…): return to Setup when closed.
        cores_from_welcome = true;
        cores_from_welcome_add = w.welcome_add;
        CloseWizard();
        ShowCores();
        update();
        return;
    }
    if (w.welcome_step == 2) {
        if (dictionaries == nullptr) {
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("Dictionaries aren't available here yet."));
            return;
        }
        if (dictionaries->Work().busy) {
            w.welcome_dict_started = true;
            WelcomeNext(); // already on their way
            return;
        }
        if (w.row == 0) {
            // The recommended ones, fetched and installed while the next steps are answered:
            // how far they are is said beside the steps, and their end at the window's foot.
            dictionaries->DownloadRecommended();
        } else {
            // Import local Yomitan dictionary archives using the same flow as the Dictionaries page.
            DictionaryImportFrom(0);
        }
        if (dictionaries->Work().busy) {
            w.welcome_dict_started = true;
            WelcomeNext();
        }
        update();
        return;
    }
    if (setting_step) {
        anki_from_welcome = true;
        setting_step(QStringLiteral("Anki"), 0);
        if (over_open && over_open()) {
            update();
            return; // the setup is up over this step: it goes on when that is put away (AnkiClosed)
        }
        anki_from_welcome = false;
        if (setting_value && !setting_value(QStringLiteral("Anki")).startsWith(QStringLiteral("NOT SET"))) {
            WelcomeNext();
        }
        update();
    } else {
        sounds.Play(Sound::Refuse);
    }
}

void HomeWindow::WelcomeGoTo(int step) {
    Wizard& w = *wizard;
    if (step == w.welcome_step || step < 0 || step >= static_cast<int>(std::size(WelcomeNames))) {
        return;
    }
    sounds.Play(step < w.welcome_step ? Sound::Back : Sound::Select);
    w.welcome_step = step;
    QSettings().setValue(QStringLiteral("welcome/step"), step);
    w.row = 0;
    wizard_seen_step = -1; // it comes in as a step does
    update();
}

bool HomeWindow::WelcomeKey(int key) {
    Wizard& w = *wizard;
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        WelcomeAccept();
    } else if (key == Qt::Key_Escape || key == Qt::Key_Backspace || key == Qt::Key_Left) {
        if (w.welcome_step > 0) {
            WelcomeGoTo(w.welcome_step - 1);
        } else if (key == Qt::Key_Escape) {
            WizardBack(); // out to the library; the next start offers the setup again
        }
    } else if (key == Qt::Key_Up || key == Qt::Key_Down) {
        const int next = std::clamp(w.row + (key == Qt::Key_Up ? -1 : 1), 0, WelcomeRows() - 1);
        if (next != w.row) {
            w.row = next;
            sounds.Play(Sound::Move);
            update();
        }
    }
    return true;
}

void HomeWindow::PaintWelcome(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    Wizard& w = *wizard;
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont value = ShelfFont(l.mono, 12.5, 0.05);
    const QFont body = ShelfFont(l.mono, 11.5, 0.03);
    const QFont name_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 15.5);
    const QFont key_face = ShelfFont(l.display, 12, 0.16);
    const double bottom = ShelfBottom, table_width = WizardSide - 50 - ShelfLeft;
    const int rows = WelcomeRows();
    w.row = std::clamp(w.row, 0, rows - 1);

    // The head: the way out.
    double x = ShelfLeft;
    x += Put(p, small, x, 49, QStringLiteral("‹  LIBRARY"), Mix(l.muted, l.ink, Ease(20, 0, ShelfHovered(20, 0))));
    x += Put(p, small, x, 49, QStringLiteral(" · "), l.muted);
    Put(p, small, x, 49, QStringLiteral("SETUP"), l.ink);
    Put(p, small, ShelfRight, 49, shelf_minute, l.ink, 1);
    shelf_hits.append({QRectF(ShelfLeft, 30, 140, 30), 20, 0});

    // The steps along the top, each its share of the width: the bar over those behind in the ink,
    // over this one in the accent, over those to come faint.
    constexpr int Steps = static_cast<int>(std::size(WelcomeNames));
    constexpr double StepGap = 12, StepWidth = (ShelfRight - ShelfLeft - (Steps - 1) * StepGap) / Steps;
    const QFont step_face = ShelfFont(l.display, 14, 0.12);
    for (int i = 0; i < Steps; ++i) {
        const double left = ShelfLeft + i * (StepWidth + StepGap);
        const bool here = i == w.welcome_step, behind = i < w.welcome_step;
        const double lit = here ? 0 : Ease(StepHit, i, ShelfHovered(StepHit, i));
        p.fillRect(QRectF(left, 64, StepWidth, here ? 5 : 3), here ? l.accent : behind ? l.ink : Mix(l.rule, l.ink, 0.5 * lit));
        const QColor said = here || behind ? l.ink : Mix(l.muted, l.ink, lit);
        const double number = Put(p, step_face, left, 92, QString::number(i + 1), here ? l.accent : said);
        Put(p, step_face, left + number + 12, 92, QLatin1String(WelcomeNames[i]), said);
        shelf_hits.append({QRectF(left, 62, StepWidth, 40), StepHit, i});
    }

    QString question, note, key_label;
    QList<QPair<QString, QString>> list, facts;
    QPair<QString, QString> working;
    double working_share = -1;
    const QString dictionaries = setting_value ? setting_value(QStringLiteral("Dictionaries")) : QString();
    const QString anki = setting_value ? setting_value(QStringLiteral("Anki")) : QString();
    const bool has_dict = !dictionaries.isEmpty() && !dictionaries.startsWith(QStringLiteral("NONE"));
    const CoreWork core_work = cores != nullptr ? cores->Work() : CoreWork{};
    const DictionaryWork dict_work = this->dictionaries != nullptr ? this->dictionaries->Work() : DictionaryWork{};
    if (core_work.busy) {
        working = {core_work.doing.isEmpty() ? QStringLiteral("INSTALLING CORES") : core_work.doing, QString()};
        if (core_work.total > 0) {
            working_share = std::clamp(static_cast<double>(core_work.done) / core_work.total, 0.0, 1.0);
        }
    } else if (dict_work.busy) {
        working = {dict_work.doing.isEmpty() ? QStringLiteral("WORKING") : dict_work.doing, QString()};
        if (dict_work.total > 0) {
            working_share = std::clamp(static_cast<double>(dict_work.done) / dict_work.total, 0.0, 1.0);
        }
    } else if (const ScriptWork script_work = FoundScriptWork(); script_work.busy) {
        working = {script_work.doing, QString()};
        if (script_work.total > 0) {
            working_share = std::clamp(static_cast<double>(script_work.done) / script_work.total, 0.0, 1.0);
        }
    }

    if (w.welcome_step == 0) {
        question = QStringLiteral("GAME FOLDERS");
        const int all_folders = play != nullptr ? static_cast<int>(play->Folders(QStringLiteral("all")).size()) : 0;
        const bool any_folder = all_folders > 0 || !library.games.isEmpty();
        const QString folder_badge = all_folders == 0 ? QStringLiteral("ALL SYSTEMS")
                                                      : all_folders == 1 ? QStringLiteral("1 FOLDER")
                                                                         : QStringLiteral("%1 FOLDERS").arg(all_folders);
        list = {{QStringLiteral("Add game folder…"), folder_badge},
                {QStringLiteral("Add game another way"), QStringLiteral("GAME WINDOW · SINGLE FILE")},
                {any_folder ? QStringLiteral("Continue") : QStringLiteral("Not now"), QString()}};
        facts = {{QStringLiteral("GAMES IN THE LIBRARY"), QString::number(library.games.size())}};
        if (library.games.isEmpty()) {
            note = QStringLiteral("Games/PS1, PSP, PS2, PC…");
        }
        key_label = w.row == 0 ? QStringLiteral("CHOOSE A FOLDER…")
                  : w.row == 1 ? QStringLiteral("ADD GAME AFTER SETUP")
                               : (any_folder ? QStringLiteral("NEXT") : QStringLiteral("SKIP"));
    } else if (w.welcome_step == 1) {
        question = QStringLiteral("CORES");
        const WelcomeCorePlan plan = PlanWelcomeCores(library, cores, core_hints);
        const bool offline = plan.offline || !plan.problem.isEmpty();
        const QString installed_label = plan.installed == 0 ? QStringLiteral("NONE INSTALLED")
                                                            : plan.installed == 1 ? QStringLiteral("1 INSTALLED")
                                                                                  : QStringLiteral("%1 INSTALLED").arg(plan.installed);
        facts = {{QStringLiteral("CORES"), installed_label}};
        if (!plan.ids.isEmpty()) {
            const QString size = SizeSaid(plan.bytes);
            const QString get_title = plan.ids.size() == 1
                ? QStringLiteral("Get %1 · %2").arg(plan.systems.first(), size)
                : QStringLiteral("Get %1 cores · %2").arg(plan.ids.size()).arg(size);
            list = {{get_title, Capitals(plan.systems.join(QStringLiteral(" · ")))},
                    {QStringLiteral("Choose cores…"), QStringLiteral("SETTINGS › CORES")},
                    {plan.installed > 0 || core_work.busy ? QStringLiteral("Continue") : QStringLiteral("Not now"), QString()}};
            key_label = w.row == 0 ? Capitals(get_title) : w.row == 1 ? QStringLiteral("OPEN CORES") : QStringLiteral("SKIP");
        } else if (offline) {
            list = {{QStringLiteral("Open cores…"), QStringLiteral("FROM FILE…")},
                    {QStringLiteral("Continue"), QString()}};
            note = plan.problem.isEmpty()
                ? QStringLiteral("Couldn't load the core list. You can install cores later in Settings › Cores.")
                : plan.problem;
            key_label = w.row == 0 ? QStringLiteral("OPEN CORES") : QStringLiteral("CONTINUE");
        } else {
            list = {{QStringLiteral("Choose cores…"), QStringLiteral("BROWSE OR FROM FILE…")},
                    {plan.installed > 0 || core_work.busy ? QStringLiteral("Continue") : QStringLiteral("Not now"), QString()}};
            if (plan.available > 0) {
                facts.append({QStringLiteral("AVAILABLE"), QStringLiteral("%1 CORES").arg(plan.available)});
            }
            note = QStringLiteral("Emulators and engines for your games.");
            key_label = w.row == 0 ? QStringLiteral("OPEN CORES") : (plan.installed > 0 ? QStringLiteral("NEXT") : QStringLiteral("SKIP"));
        }
    } else if (w.welcome_step == 2) {
        question = QStringLiteral("ADD DICTIONARIES");
        QStringList installed;
        for (const DictionaryEntry& entry : this->dictionaries != nullptr ? this->dictionaries->List() : QList<DictionaryEntry>()) {
            installed.append(entry.title);
        }
        const auto to_fetch = ReaderApp::RecommendedToFetch(installed);
        const QString offered = ReaderApp::RecommendedSummary(to_fetch);
        list = {{QStringLiteral("Download recommended dictionaries"),
                 offered.isEmpty() ? QStringLiteral("INSTALLED") : offered.toUpper()},
                {QStringLiteral("Choose your own…"), QStringLiteral("YOMITAN .ZIP FILES")},
                {has_dict ? QStringLiteral("Continue") : QStringLiteral("Not now"), QString()}};
        // Each recommended one with what it gives and whether it is there already.
        for (const ReaderApp::RecommendedDictionary& one : ReaderApp::RecommendedDictionaries) {
            facts.append({QStringLiteral("%1 · %2").arg(QLatin1String(one.name), QLatin1String(one.gives)).toUpper(),
                          !to_fetch.contains(&one)          ? QStringLiteral("INSTALLED")
                          : dict_work.busy                  ? QString()
                                                            : QStringLiteral("%1 MB").arg(one.megabytes)});
        }
        key_label = w.row == 0 ? QStringLiteral("DOWNLOAD") : w.row == 1 ? QStringLiteral("CHOOSE FILES…") : has_dict ? QStringLiteral("NEXT") : QStringLiteral("SKIP");
    } else {
        question = QStringLiteral("ANKI");
        const bool anki_set = !anki.isEmpty() && !anki.startsWith(QStringLiteral("NOT SET")) && anki != QStringLiteral("OFF");
        list = {{QStringLiteral("Set up Anki…"), QStringLiteral("DECK · NOTE TYPE · FIELDS")},
                {anki_set ? QStringLiteral("Done") : QStringLiteral("Not now"), QString()}};
        facts = {{QStringLiteral("ANKI"), anki.isEmpty() ? QStringLiteral("NOT SET") : anki}};
        note = QStringLiteral("ANKICONNECT REQUIRED");
        key_label = w.row == 0 ? QStringLiteral("SET UP ANKI…") : QStringLiteral("FINISH");
    }

    int working_row = -1;
    if (!working.first.isEmpty()) {
        working_row = static_cast<int>(facts.size());
        facts.append({Capitals(working.first), QString()});
    } else if (w.welcome_dict_started && w.welcome_step > 2) {
        // Keep the dictionary result visible after a background download or import finishes.
        const bool failed = this->dictionaries != nullptr && !this->dictionaries->Problems().isEmpty() && !has_dict;
        facts.append({QStringLiteral("DICTIONARIES"), failed ? QStringLiteral("FAILED") : dictionaries.isEmpty() ? QStringLiteral("NONE INSTALLED") : dictionaries});
    }

    // The step comes in as a wizard's does, and the mark glides from row to row.
    if (wizard_seen_step != 100 + w.welcome_step) {
        wizard_seen_step = 100 + w.welcome_step;
        wizard_t = shelf_still ? 1 : 0;
        wizard_mark_at = w.row;
    }
    GlideTo(wizard_mark_at, w.row, 0.035);
    shelf_busy = shelf_busy || wizard_t != 1;
    p.save();
    p.setOpacity(p.opacity() * wizard_t);
    p.translate(14 * (1 - wizard_t) * (1 - wizard_t), 0);
    Put(p, ShelfFont(l.display, 27, 0.02), ShelfLeft, ShelfTop + 62, question, l.ink);

    // Back beside the main key, on every step that has one behind it.
    const double back_width = w.welcome_step > 0 ? 116 : 0;
    if (back_width > 0) {
        const QRectF back(WizardSide, bottom - 44, back_width - 12, 44);
        const double lit = Ease(BackHit, 0, ShelfHovered(BackHit, 0));
        p.setPen(QPen(Mix(l.muted, l.ink, lit), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(back.adjusted(0.5, 0.5, -0.5, -0.5));
        Put(p, key_face, back.center().x(), back.center().y() + 4.6, QStringLiteral("‹  BACK"), Mix(l.muted, l.ink, 0.5 + 0.5 * lit), 2);
        shelf_hits.append({back, BackHit, 0});
    }
    const QRectF key(WizardSide + back_width, bottom - 44, ShelfRight - WizardSide - back_width, 44);
    {
        const double lit = Ease(22, 0, ShelfHovered(22, 0));
        p.fillRect(key, l.ink);
        p.fillRect(QRectF(key.left(), key.bottom() - 4 * lit, key.width(), 4 * lit), l.accent);
        Put(p, key_face, key.center().x(), key.center().y() + 4.6 - 1.5 * lit, key_label, l.ground, 2);
        shelf_hits.append({key, 22, 0});
    }
    double y = WizardTop + 30;
    p.fillRect(QRectF(ShelfLeft, y - 22, table_width, 1), l.rule);
    p.fillRect(QRectF(ShelfLeft, y - 21 + std::clamp(wizard_mark_at, 0.0, rows - 1.0) * 34, 3, 33), l.accent);
    for (int i = 0; i < list.size(); ++i) {
        const bool on = i == w.row;
        const double lit = Ease(21, i, ShelfHovered(21, i));
        if (!on && lit > 0) {
            p.fillRect(QRectF(ShelfLeft, y - 21, 3, 33), Faded(l.accent, 0.4 * lit));
        }
        Put(p, name_face, ShelfLeft + 16, y, Paint::Fit(list[i].first, name_face, table_width - 16 - 320), on ? l.ink : Mix(Faded(l.ink, 0.62), l.ink, lit));
        Put(p, value, ShelfLeft + table_width, y - 1, Paint::Fit(list[i].second, value, 310), on ? l.ink : Mix(l.muted, l.ink, lit), 1);
        p.fillRect(QRectF(ShelfLeft, y + 12, table_width, 1), l.rule);
        shelf_hits.append({QRectF(ShelfLeft, y - 22, table_width, 34), 21, i});
        y += 34;
    }
    double fy = WizardTop + 27;
    for (int i = 0; i < facts.size(); ++i) {
        const auto& fact = facts[i];
        const bool bar = i == working_row;
        p.fillRect(QRectF(WizardSide, fy - 19, ShelfRight - WizardSide, 1), l.rule);
        const double value_room = bar ? 120 : fact.second.isEmpty() ? 0 : 150;
        Put(p, tiny, WizardSide, fy, Paint::Fit(fact.first, tiny, ShelfRight - WizardSide - value_room - 12), l.muted);
        if (bar) {
            // The work's bar: filled as far as it is, or a piece going along it while that is not known.
            const QRectF track(ShelfRight - 110, fy - 6, 110, 3);
            p.fillRect(track, Faded(l.muted, 0.35));
            if (working_share >= 0) {
                p.fillRect(QRectF(track.left(), track.top(), track.width() * working_share, track.height()), l.accent);
            } else {
                const double along = shelf_still ? 0.35 : std::fmod(static_cast<double>(QDateTime::currentMSecsSinceEpoch() % 1400) / 1400.0, 1.0);
                const double piece = track.width() * 0.3;
                const double left = track.left() - piece + (track.width() + piece) * along;
                const QRectF part = QRectF(left, track.top(), piece, track.height()).intersected(track);
                p.fillRect(part, l.accent);
                shelf_busy = shelf_busy || !shelf_still;
            }
        } else if (!fact.second.isEmpty()) {
            Put(p, value, ShelfRight, fy, Paint::Fit(Capitals(fact.second), value, ShelfRight - WizardSide - 150), l.ink, 1);
        }
        fy += 30;
    }
    p.fillRect(QRectF(WizardSide, fy - 19, ShelfRight - WizardSide, 1), l.rule);
    if (!note.isEmpty()) {
        Wrapped(p, body, QRectF(WizardSide, fy - 4, ShelfRight - WizardSide, key.top() - fy - 8), note, l.muted);
    }
    p.restore();

    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    if (!notice.isEmpty()) {
        const QFont say = ShelfFont(l.text, 14);
        Put(p, say, SheetW / 2, 676, Paint::Fit(notice, say, ShelfRight - ShelfLeft), l.ink, 2);
        return;
    }
    const QString foot = w.welcome_step == 0 ? QStringLiteral("↑ ↓ CHOOSE   ENTER SELECT   ESC LIBRARY")
                                             : QStringLiteral("↑ ↓ CHOOSE   ENTER SELECT   ESC BACK");
    PutFoot(p, tiny, foot);
}
