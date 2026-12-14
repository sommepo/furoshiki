// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// First-run setup flow: on first launch with nothing configured, opens a 3-step setup flow styled
// like the Add game wizard (each step skippable with Escape): 1) dictionaries, 2) game folders,
// and 3) optional Anki setup. Reuses the wizard container (Wizard::welcome) for input and
// transitions, replacing the shared layer's legacy first-start prompts (ReaderController::FirstStart).
// Can be reopened from Settings › About › Setup.
// Included by home_window.cpp after wizard_page.inc, inside namespace Home.

void HomeWindow::OpenWelcome() {
    OpenWelcomeAt(0);
}

void HomeWindow::OpenWelcomeAt(int step) {
    if (!shelf_on) {
        SetShelf(true, false);
    }
    OpenWizard();
    Wizard& w = *wizard;
    w.welcome = true;
    w.welcome_step = std::clamp(step, 0, 2);
    w.welcome_add = false;
    w.welcome_dict_started = false;
    w.row = 0;
    // "shown" is written when the last step is left (WelcomeNext). Until then the step is kept, so
    // that the next start can go on from it (WelcomeIfFirst).
    QSettings().setValue(QStringLiteral("welcome/step"), w.welcome_step);
    update();
}

void HomeWindow::WelcomeIfFirst() {
    // A first start: never shown before, and nothing here yet (no game, no dictionary).
    QSettings settings;
    if (settings.value(QStringLiteral("welcome/shown")).toBool() || wizard_on || dry_welcome_off) {
        return;
    }
    const bool dictionaries = setting_value && !setting_value(QStringLiteral("Dictionaries")).startsWith(QStringLiteral("NONE"));
    // Left half way with something set up: asked about once. With nothing set up it just opens.
    // A dictionary installed means the first step is done, whichever step it was closed at.
    const int step = std::max(settings.value(QStringLiteral("welcome/step"), -1).toInt(), 0);
    if (settings.contains(QStringLiteral("welcome/step")) && (step > 0 || dictionaries || !library.games.isEmpty())) {
        settings.setValue(QStringLiteral("welcome/shown"), true);
        settings.remove(QStringLiteral("welcome/step"));
        OpenChoices(QStringLiteral("SETUP IS NOT FINISHED"), {QStringLiteral("Continue setup"), QStringLiteral("Skip")}, 0,
                    [this, next = std::max(step, dictionaries ? 1 : 0)](int index) {
                        if (index == 0) {
                            QSettings().remove(QStringLiteral("welcome/shown")); // closed half way again, it asks again
                            OpenWelcomeAt(next);
                        }
                    });
        return;
    }
    if (!library.games.isEmpty() || dictionaries) {
        settings.setValue(QStringLiteral("welcome/shown"), true); // set up before this was asked
        return;
    }
    OpenWelcome();
}

int HomeWindow::WelcomeRows() const {
    const Wizard& w = *wizard;
    // The dictionary: Jitendex, your own, not now. The games: each console's folder, another
    // way, not now. Anki: set it up, not now.
    return w.welcome_step == 0 ? 3 : w.welcome_step == 1 ? static_cast<int>(consoles.size()) + 2 : 2;
}

void HomeWindow::WelcomeNext() {
    Wizard& w = *wizard;
    if (w.welcome_step < 2) {
        ++w.welcome_step;
        QSettings().setValue(QStringLiteral("welcome/step"), w.welcome_step);
        w.row = 0;
        wizard_seen_step = -1; // the next step comes in as a step does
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
        OpenWizard(); // "Add game another way", asked for at the second step
    } else {
        Say(QStringLiteral("Setup is done. To run it again: Settings › About › Setup."));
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
        if (!setting_step) {
            sounds.Play(Sound::Refuse);
            Say(QStringLiteral("Dictionaries aren't available here yet."));
            return;
        }
        if (dictionaries == nullptr) {
            // No page of its own for them: the reader's windows.
            setting_step(w.row == 0 ? QStringLiteral("Download Jitendex") : QStringLiteral("Dictionaries"), 0);
            if (setting_value && !setting_value(QStringLiteral("Dictionaries")).startsWith(QStringLiteral("NONE"))) {
                WelcomeNext();
            }
            update();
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
    if (w.welcome_step == 1) {
        if (w.row < consoles.size()) {
            // The Consoles page's own picker: a folder of that console's games.
            if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
                Say(QStringLiteral("Couldn't open the folder chooser: there is no display."));
                return;
            }
            console_layer = w.row + 1;
            console_game = 0;
            // Stay on step 2 after adding a folder so a user with more than one console can add
            // another folder before continuing.
            ConsoleHeadAction(2, false);
            update();
            return;
        }
        w.welcome_add = true;
        WelcomeNext();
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

bool HomeWindow::WelcomeKey(int key) {
    Wizard& w = *wizard;
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        WelcomeAccept();
    } else if (key == Qt::Key_Escape) {
        WelcomeNext(); // each step can be skipped
    } else if (key == Qt::Key_Backspace || key == Qt::Key_Left) {
        if (w.welcome_step > 0) {
            --w.welcome_step;
            QSettings().setValue(QStringLiteral("welcome/step"), w.welcome_step);
            w.row = 0;
            wizard_seen_step = -1;
            sounds.Play(Sound::Back);
            update();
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

    // The head: the way out, which of the three steps this is.
    double x = ShelfLeft;
    x += Put(p, small, x, 49, QStringLiteral("‹  LIBRARY"), Mix(l.muted, l.ink, Ease(20, 0, ShelfHovered(20, 0))));
    x += Put(p, small, x, 49, QStringLiteral(" · "), l.muted);
    Put(p, small, x, 49, QStringLiteral("SETUP"), l.ink);
    static const char* const names[] = {"DICTIONARIES", "GAME SOURCES", "ANKI"};
    double right = ShelfRight;
    right -= Put(p, small, right, 49, shelf_minute, l.ink, 1);
    right -= Put(p, small, right, 49, QStringLiteral("STEP %1 OF 3 · ").arg(w.welcome_step + 1), l.muted, 1);
    Put(p, small, right, 49, QLatin1String(names[w.welcome_step]) + QStringLiteral(" · "), l.muted, 1);
    p.fillRect(QRectF(ShelfLeft, 64, ShelfRight - ShelfLeft, 1), l.rule);
    shelf_hits.append({QRectF(ShelfLeft, 30, 140, 30), 20, 0});

    // Step header, option rows, and status facts. Uses direct imperative headings rather than
    // questions or extra explanatory copy; only the Anki step includes a brief required note.
    QString question, note, key_label;
    QList<QPair<QString, QString>> list, facts;
    QPair<QString, QString> working;
    const QString dictionaries = setting_value ? setting_value(QStringLiteral("Dictionaries")) : QString();
    const QString anki = setting_value ? setting_value(QStringLiteral("Anki")) : QString();
    const bool has_dict = !dictionaries.isEmpty() && !dictionaries.startsWith(QStringLiteral("NONE"));
    if (w.welcome_step == 0) {
        question = QStringLiteral("ADD DICTIONARIES");
        list = {{QStringLiteral("Download recommended dictionaries"), QStringLiteral("FREE · 40 MB")},
                {QStringLiteral("Choose your own…"), QStringLiteral("YOMITAN .ZIP FILES")},
                {has_dict ? QStringLiteral("Continue") : QStringLiteral("Not now"), QString()}};
        facts = {{QStringLiteral("DICTIONARIES"), dictionaries.isEmpty() ? QStringLiteral("NONE INSTALLED") : dictionaries}};
    }
    // Dictionary downloads/imports started in step 1 continue in the background while completing
    // later steps, displaying a progress bar next to the status label (-1 when total is unknown).
    const DictionaryWork work = this->dictionaries != nullptr ? this->dictionaries->Work() : DictionaryWork{};
    double working_share = -1;
    if (work.busy) {
        working = {work.doing.isEmpty() ? QStringLiteral("WORKING") : work.doing, QString()};
        if (work.total > 0) {
            working_share = std::clamp(static_cast<double>(work.done) / work.total, 0.0, 1.0);
        }
    }
    if (w.welcome_step == 0) {
        key_label = w.row == 0 ? QStringLiteral("DOWNLOAD") : w.row == 1 ? QStringLiteral("CHOOSE FILES…") : has_dict ? QStringLiteral("NEXT") : QStringLiteral("SKIP");
    } else if (w.welcome_step == 1) {
        question = QStringLiteral("GAME SOURCES");
        bool any_folder = !library.games.isEmpty();
        for (const PlayConsole& console : consoles) {
            const int folders = play != nullptr ? static_cast<int>(play->Folders(console.key).size()) : 0;
            any_folder = any_folder || folders > 0;
            list.append({ConsoleFull(console.key, console.name), folders == 0 ? QStringLiteral("CHOOSE A FOLDER…") : folders == 1 ? QStringLiteral("1 FOLDER") : QStringLiteral("%1 FOLDERS").arg(folders)});
        }
        list.append({QStringLiteral("Add game another way"), QStringLiteral("ONE GAME · A WINDOW · A TEXTHOOKER")});
        list.append({any_folder ? QStringLiteral("Continue") : QStringLiteral("Not now"), QString()});
        facts = {{QStringLiteral("GAMES IN THE LIBRARY"), QString::number(library.games.size())}};
        key_label = w.row < consoles.size() ? QStringLiteral("CHOOSE A FOLDER…") : w.row == rows - 1 ? (any_folder ? QStringLiteral("NEXT") : QStringLiteral("SKIP")) : QStringLiteral("ADD GAME AFTER SETUP");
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
    } else if (w.welcome_dict_started && w.welcome_step > 0) {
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
    Put(p, ShelfFont(l.display, 27, 0.02), ShelfLeft, ShelfTop + 44, question, l.ink);

    const QRectF key(WizardSide, bottom - 44, ShelfRight - WizardSide, 44);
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
    const QString foot = w.welcome_step == 0 ? QStringLiteral("↑ ↓ CHOOSE   ENTER SELECT   ESC SKIP")
                         : w.welcome_step == 1 ? QStringLiteral("↑ ↓ CHOOSE   ENTER SELECT   ← BACK   ESC SKIP")
                                               : QStringLiteral("↑ ↓ CHOOSE   ENTER SELECT   ← BACK   ESC FINISH");
    PutFoot(p, tiny, foot);
}
