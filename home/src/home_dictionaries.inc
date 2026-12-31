// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Included by home_window.cpp: the Dictionaries settings page. Renders an embedded native list
// widget (dictionary_panel.h) supporting bulk edits for large dictionary collections, positioned
// over the settings row area and receiving the page's keyboard input. Data operations live in
// DictionaryShelf.

void HomeWindow::SetDictionaries(DictionaryShelf* shelf) {
    dictionaries = shelf;
    delete dictionary_panel;
    if (dictionaries != nullptr) {
        dictionary_panel = new DictionaryPanel(this, dictionaries);
        dictionary_panel->hide();
        dictionary_panel->ask = [this](const QString& title, const QStringList& said, int now, std::function<void(int)> take) {
            OpenChoices(title, said, now, std::move(take));
        };
        dictionary_panel->sound = [this](int which) {
            static constexpr Sound sounds_of[] = {Sound::Move, Sound::Select, Sound::Back, Sound::Refuse};
            sounds.Play(sounds_of[std::clamp(which, 0, 3)]);
        };
        dictionary_panel->import_ask = [this] { DictionaryImportAsk(); };
        dictionary_panel->setup_file = [this](bool save, std::function<void(const QString&)> take) {
            if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
                Say(QStringLiteral("Couldn't open the file chooser: there is no display"));
                return;
            }
            QSettings settings;
            const QString last = settings.value(QStringLiteral("dictionaries/last_setup"), QDir::homePath()).toString();
            const QString filter = QStringLiteral("Dictionary setup (*.json);;All files (*)");
            const QString path = save ? QFileDialog::getSaveFileName(this, QStringLiteral("Export dictionary setup"),
                                                                     QDir(last).filePath(QStringLiteral("furoshiki-dictionaries.json")), filter)
                                      : QFileDialog::getOpenFileName(this, QStringLiteral("Import dictionary setup"), last, filter);
            if (path.isEmpty()) {
                return;
            }
            settings.setValue(QStringLiteral("dictionaries/last_setup"), QFileInfo(path).absolutePath());
            take(path);
        };
        dictionary_panel->entered = [this] {
            if (!pages_rows) {
                pages_rows = true;
                update();
            }
        };
        dictionary_panel->say = [this](const QString& text) { Say(text); };
        dictionaries->changed = [this] {
            if (dictionary_panel) {
                dictionary_panel->Reload();
            }
            update();
        };
        dictionaries->say = [this](const QString& text) { Say(text); };
    }
    Changed();
}

void HomeWindow::ShowDictionaries() {
    if (!shelf_pages) {
        OpenPages();
    }
    const QList<Item> items = Items();
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].kind == Item::Dictionaries) {
            axis_choice = i;
            pages_rows = true;
        }
    }
    if (dictionaries != nullptr) {
        dictionaries->Refresh(); // a names dictionary a game installed meanwhile
    }
    update();
}

void HomeWindow::ShowSettingsSection(const QString& section) {
    if (!shelf_pages) {
        OpenPages();
    }
    const QList<Item> items = Items();
    for (int i = 0; i < items.size(); ++i) {
        if (((items[i].kind == Item::Settings || items[i].kind == Item::Dictionaries || items[i].kind == Item::Scripts || items[i].kind == Item::Saves || items[i].kind == Item::Ocr) &&
             items[i].system == section) ||
            (items[i].kind == Item::Consoles && section == QStringLiteral("Consoles")) ||
            (items[i].kind == Item::Cores && section == QStringLiteral("Cores"))) {
            axis_choice = i;
            pages_rows = true;
            break;
        }
    }
    update();
}

bool HomeWindow::ShowCoreOptions(const QString& console) {
    if (console.isEmpty()) {
        // Default settings: the layer under every core's own.
        console_layer = 0;
        core_page = 0;
        console_game = 0;
        console_group.clear();
        ShowSettingsSection(QStringLiteral("Consoles"));
        for (const Item& item : Items()) {
            if (item.kind == Item::Consoles) {
                row_choice.insert(item.label, 0);
            }
        }
        Changed();
        return true;
    }
    for (int i = 0; i < consoles.size(); ++i) {
        if (consoles[i].key == console) {
            ShowGameSettings(console, {});
            return true;
        }
    }
    return false;
}

void HomeWindow::BackToCores() {
    const QList<Item> items = Items();
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].kind == Item::Cores) {
            axis_choice = i;
            pages_rows = true;
            sounds.Play(Sound::Back);
            Changed();
            return;
        }
    }
}

void HomeWindow::ShowGameSettings(const QString& console, const QString& game) {
    for (int i = 0; i < consoles.size(); ++i) {
        if (consoles[i].key == console) {
            console_layer = i + 1;
            core_page = i + 1;
            console_game = 0;
            console_group.clear();
            const QList<ConsoleGame> games = console_games.value(console);
            for (int j = 0; j < games.size(); ++j) {
                if (games[j].id == game) {
                    console_game = j + 1;
                }
            }
        }
    }
    ShowSettingsSection(QStringLiteral("Consoles"));
    if (cores_panel != nullptr && cores_panel->RowForConsole(console) == nullptr) {
        cores_panel->Reload();
    }
    for (const Item& item : Items()) {
        if (item.kind == Item::Consoles) {
            row_choice.insert(item.label, 0);
        }
    }
    Changed();
}

namespace {

/// A console's name as the library names it (what Art::VndbPlatform reads), by its key.
QString LibrarySystemOf(const QString& key) {
    static const QHash<QString, QString> names{
        {QStringLiteral("ps1"), QStringLiteral("PlayStation")},          {QStringLiteral("ps2"), QStringLiteral("PlayStation 2")},
        {QStringLiteral("psp"), QStringLiteral("PlayStation Portable")}, {QStringLiteral("psvita"), QStringLiteral("PlayStation Vita")},
        {QStringLiteral("dc"), QStringLiteral("Dreamcast")},             {QStringLiteral("nds"), QStringLiteral("Nintendo DS")},
        {QStringLiteral("3ds"), QStringLiteral("Nintendo 3DS")},         {QStringLiteral("switch"), QStringLiteral("Nintendo Switch")},
        {QStringLiteral("saturn"), QStringLiteral("Sega Saturn")},      {QStringLiteral("pc98"), QStringLiteral("NEC PC-98")},
        {QStringLiteral("lines"), QStringLiteral("PC")},
    };
    // A PC engine core's games are PC games, and their boxes are looked for as PC games.
    return IsPcEngine(key) ? QStringLiteral("PC") : names.value(key);
}

} // namespace

void HomeWindow::SetScripts(ScriptShelf* shelf) {
    scripts = shelf;
    ForgetMissing();
    delete scripts_panel;
    if (scripts == nullptr) {
        Changed();
        return;
    }
    scripts_panel = new ScriptsPanel(this, scripts);
    scripts_panel->hide();
    scripts_panel->ask = [this](const QString& title, const QStringList& said, int now, std::function<void(int)> take) {
        OpenChoices(title, said, now, std::move(take));
    };
    scripts_panel->sound = [this](int which) {
        static constexpr Sound sounds_of[] = {Sound::Move, Sound::Select, Sound::Back, Sound::Refuse};
        sounds.Play(sounds_of[std::clamp(which, 0, 3)]);
    };
    scripts_panel->entered = [this] {
        if (!pages_rows) {
            pages_rows = true;
            update();
        }
    };
    scripts_panel->say = [this](const QString& text) { Say(text); };
    scripts_panel->files_ask = [this] {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
            Say(QStringLiteral("Couldn't open the file chooser: there is no display"));
            return;
        }
        QTimer::singleShot(0, this, [this] {
            const QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("Install game scripts"), QDir::homePath(),
                                                                    QStringLiteral("Game scripts (*.lua);;All files (*)"));
            if (!files.isEmpty()) {
                scripts->InstallFiles(files);
            }
        });
    };
    // Box art: what the build has (tools/titles.py covers and spines) or was found here
    // (program/art), as the shelf draws it.
    scripts_panel->art = [this](const QString& id) {
        const TitleRecord record = RecordOf(id);
        const QString platform = ArtPlatform(id);
        const bool cover = (!record.key.isEmpty() && !platform.isEmpty() && QFileInfo::exists(QStringLiteral(":/covers/%1.%2.jpg").arg(record.key, platform))) ||
                           QFileInfo::exists(Art::CoverFile(SharedFolder(), id)) || QFileInfo::exists(Art::ChosenFile(SharedFolder(), id));
        const bool spine = !SpineOf(record.key, id).isNull() || QFileInfo::exists(Art::SpineFile(SharedFolder(), id));
        return std::make_pair(cover, spine);
    };
    scripts_panel->english = [](const QString& id) { return RecordOf(id).english; };
    scripts_panel->fetch_art = [this](const QList<ScriptGame>& games) {
        if (games.size() == 1) {
            // One game: the box art window, to choose among every source's pictures.
            const ScriptGame& one = games.first();
            Game shelved;
            shelved.id = one.id;
            for (const Game& game : library.games) {
                if (game.id == one.id && shelved.path.isEmpty()) {
                    shelved = game;
                }
            }
            OpenBoxArt(one.id, ShelfName(one.title), LibrarySystemOf(one.console), shelved.path, shelved);
            return;
        }
        FindArtOfAll(games);
    };
    scripts_panel->cancel_art = [this] {
        StopFindingArt();
    };
    scripts_panel->art_work = [this] { return std::make_pair(script_art_done, FindingArt() ? script_art_total : 0); };
    scripts->library = [this] {
        // The shelf's games, with the console the program plays them as.
        QList<ScriptLibraryGame> out;
        for (const Game& game : library.games) {
            const QString key = game.app.startsWith(QStringLiteral("reader-home-")) ? game.app.mid(12) : QString();
            out.append({game.id, ShelfName(game.title), key});
        }
        return out;
    };
    scripts->changed = [this] {
        if (!scripts->Work().busy) {
            ForgetMissing(); // the lists may be new
        }
        if (scripts_panel) {
            scripts_panel->Reload();
        }
        update();
    };
    scripts->say = [this](const QString& text) { Say(text); };
    Changed();
}

void HomeWindow::SetCores(CoreShelf* shelf) {
    cores = shelf;
    ForgetMissing();
    delete cores_panel;
    if (cores == nullptr) {
        Changed();
        return;
    }
    cores_panel = new CoresPanel(this, cores);
    cores_panel->hide();
    cores_panel->ask = [this](const QString& title, const QStringList& said, int now, std::function<void(int)> take, const QString& note) {
        OpenChoices(title, said, now, std::move(take), {}, {}, note);
    };
    cores_panel->sound = [this](int which) { PlayPageSound(which); };
    cores_panel->entered = [this] {
        if (!pages_rows) {
            pages_rows = true;
            update();
        }
    };
    cores_panel->games = [this] { return scripts != nullptr ? scripts->Games() : QList<ScriptGame>(); };
    cores_panel->needed = [this] { return core_hints + ConsolesIn(library); };
    cores_panel->program_licences = [this] { OpenLicences(); };
    cores_panel->from_setup = [this] { return cores_from_welcome; };
    cores_panel->options = [this](const QString& console) { return ShowCoreOptions(console); };
    cores_panel->open_library = [this](const QString& console, const QString& system) { ShowLibraryConsole(console, system); };
    cores_panel->open_scripts = [this](const QString& console) { ShowScripts(console); };
    cores_panel->files_ask = [this] {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
            return; // page scripts give the file with cores-file
        }
        const QString zip = QFileDialog::getOpenFileName(this, QStringLiteral("Install a core from a file"), QDir::homePath(),
                                                         QStringLiteral("Cores (*.zip);;All files (*)"));
        if (!zip.isEmpty() && cores_panel) {
            cores_panel->AskFile(zip);
        }
    };
    cores->changed = [this] {
        if (!cores->Work().busy) {
            ForgetMissing(); // another console's games may be playable here now
        }
        if (cores_panel && cores_panel->isVisible()) {
            cores_panel->Reload();
        }
        update();
    };
    cores->say = [this](const QString& text) { Say(text); };
    Changed();
}

void HomeWindow::ShowCores(const QString& id) {
    if (!shelf_pages) {
        OpenPages();
    }
    const QList<Item> items = Items();
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].kind == Item::Cores) {
            axis_choice = i;
            pages_rows = true;
        }
    }
    if (cores_panel) {
        cores_panel->Reload();
        cores_panel->Open(id);
    }
    update();
}

bool HomeWindow::CoresShown() const {
    if (!shelf_pages || cores == nullptr || !find_text.isNull()) {
        return false;
    }
    const QList<Item> items = Items();
    return axis_choice >= 0 && axis_choice < items.size() && items[axis_choice].kind == Item::Cores;
}

bool HomeWindow::FindingArt() const {
    return !script_art_queue.isEmpty() || (script_art != nullptr && script_art->Busy());
}

void HomeWindow::FindArtOfAll(const QList<ScriptGame>& games) {
    if (!FindingArt()) {
        script_art_done = 0;
        script_art_total = 0;
        script_art_found = 0;
    }
    script_art_quiet = false; // asked for: say how it went
    QSet<QString> pending;
    for (const ScriptGame& q : script_art_queue) {
        pending.insert(q.id);
    }
    if (script_art != nullptr && script_art->Busy()) {
        pending.insert(script_art->GameId());
    }
    for (const ScriptGame& game : games) {
        if (!pending.contains(game.id)) {
            pending.insert(game.id);
            script_art_queue.append(game);
            ++script_art_total;
        }
    }
    ScriptArtNext();
    update();
}

void HomeWindow::StopFindingArt() {
    script_art_queue.clear();
    Say(QStringLiteral("Cancelled remaining box art lookups"));
    if (scripts_panel) {
        scripts_panel->update();
    }
    update();
}

void HomeWindow::ScriptArtNext() {
    if (script_art == nullptr) {
        script_art = new Art::Finder(this);
        connect(script_art, &Art::Finder::Done, this, [this](const QString& id, bool found, const QString&) {
            ++script_art_done;
            script_art_found += found ? 1 : 0;
            covers.remove(Art::CoverFile(SharedFolder(), id));
            covers.remove(Art::SpineFile(SharedFolder(), id));
            art_missing.remove(id);
            ForgetShapes();
            shelf_tints.clear();
            if (scripts_panel) {
                scripts_panel->RefreshArt();
            }
            if (script_art_queue.isEmpty()) {
                if (script_art_quiet) {
                    qInfo("box art: found for %d of %d games without a cover", script_art_found, script_art_total);
                } else if (script_art_total == 1) {
                    Say(script_art_found == 1 ? QStringLiteral("Box art found") : QStringLiteral("No box art found"));
                } else {
                    Say(QStringLiteral("Found box art for %1 of %2 games").arg(script_art_found).arg(script_art_total));
                }
            } else {
                QTimer::singleShot(0, this, [this] { ScriptArtNext(); });
            }
            update();
        });
    }
    while (!script_art->Busy() && !script_art_queue.isEmpty()) {
        const ScriptGame game = script_art_queue.takeFirst();
        Art::Want want;
        want.game_id = game.id;
        want.title = ShelfName(game.title);
        want.english = RecordOf(game.id).english;
        want.system = LibrarySystemOf(game.console);
        want.vndb = RecordOf(game.id).vndb;
        want.gametdb = RecordOf(game.id).gametdb.value(ArtPlatform(game.id));
        // The game's file where the library has it, as the shelf's F gives it: a 3DS product
        // code is read from it, a PSP or Dreamcast disc is known by its file name. A game of
        // several discs: the first of them with a file.
        for (const Game& shelved : library.games) {
            if (shelved.id == game.id && !shelved.path.isEmpty()) {
                want.path = shelved.path;
                break;
            }
        }
        if (!script_art->Start(want, SharedFolder())) {
            ++script_art_done;
        }
    }
}

void HomeWindow::FetchMissingLists() {
    if (scripts != nullptr) {
        scripts->RefreshPublished();
    }
    // Without a catalogue only the installed cores' consoles are known, which may be none.
    if (cores != nullptr && !cores->Fetched()) {
        const QList<CoreRow> rows = cores->Cores();
        if (std::none_of(rows.begin(), rows.end(), [](const CoreRow& row) { return row.listed; })) {
            cores->Refresh();
        }
    }
}

void HomeWindow::FetchMissingArt() {
    if (missing_on) {
        FetchMissingLists();
    }
    const Art::Sources sources = Art::LoadSources();
    if (!sources.vndb && !sources.collections && !sources.ScreenScraperReady()) {
        return;
    }
    QSet<QString> pending;
    for (const ScriptGame& q : script_art_queue) {
        pending.insert(q.id);
    }
    if (script_art != nullptr && script_art->Busy()) {
        pending.insert(script_art->GameId());
    }
    const QString shared_folder = SharedFolder();
    const QDateTime week_ago = QDateTime::currentDateTime().addDays(-7);
    QList<ScriptGame> games;
    for (const Game& game : library.games) {
        // The consoles' games; a PC title looks for its box when it is added (FindArtOf), with
        // what only the wizard knows (its program's path).
        const QString key = game.app.startsWith(QStringLiteral("reader-home-")) ? game.app.mid(12) : QString();
        if (key.isEmpty() || key == QStringLiteral("lines") || LibrarySystemOf(key).isEmpty() || pending.contains(game.id)) {
            continue;
        }
        // A cover as the shelf takes it (TitleCover), by the files alone: built in, found here,
        // or the game's own picture.
        const TitleRecord record = RecordOf(game.id);
        const QString platform = ArtPlatform(game.id);
        if ((!record.key.isEmpty() && !platform.isEmpty() && QFileInfo::exists(QStringLiteral(":/covers/%1.%2.jpg").arg(record.key, platform))) ||
            QFileInfo::exists(Art::CoverFile(shared_folder, game.id)) || QFileInfo::exists(Art::ChosenFile(shared_folder, game.id)) || (!game.cover.isEmpty() && QFileInfo::exists(game.cover))) {
            continue;
        }
        // Looked for in the last week and not found: not again yet.
        const QString tried = Art::TriedFile(shared_folder, game.id);
        const QFileInfo tried_info(tried);
        if (tried.isEmpty() || (tried_info.exists() && tried_info.lastModified() > week_ago)) {
            continue;
        }
        QDir().mkpath(tried_info.absolutePath());
        QFile mark(tried);
        if (mark.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            mark.close();
        }
        pending.insert(game.id);
        games.append({game.id, game.title, key});
    }
    if (games.isEmpty()) {
        return;
    }
    if (script_art_queue.isEmpty() && (script_art == nullptr || !script_art->Busy())) {
        script_art_done = 0;
        script_art_total = 0;
        script_art_found = 0;
        script_art_quiet = true;
    }
    script_art_queue.append(games);
    script_art_total += static_cast<int>(games.size());
    qInfo("box art: looking for the covers of %lld games without one", static_cast<long long>(games.size()));
    ScriptArtNext();
}

void HomeWindow::ShowScripts(const QString& console) {
    if (!shelf_pages) {
        OpenPages();
    }
    const QList<Item> items = Items();
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].kind == Item::Scripts) {
            axis_choice = i;
            pages_rows = true;
        }
    }
    if (scripts_panel) {
        scripts_panel->ChooseConsole(console);
    }
    update();
}

void HomeWindow::ShowLibraryConsole(const QString& console, const QString& system) {
    const QStringList sections = ShelfSections();
    const bool pc = IsPcEngine(console) || console == QStringLiteral("pc");
    int found = -1;
    for (int i = 0; i < sections.size(); ++i) {
        const QString& sec = sections[i];
        if ((pc && sec == QStringLiteral("PC")) || (!system.isEmpty() && sec.compare(system, Qt::CaseInsensitive) == 0) ||
            sec.compare(console, Qt::CaseInsensitive) == 0) {
            found = i;
            break;
        }
    }
    if (found < 0 && !pc) {
        for (int i = 0; i < sections.size(); ++i) {
            for (const Game& game : GamesOf(sections[i])) {
                if (game.app == QStringLiteral("reader-home-") + console) {
                    found = i;
                    break;
                }
            }
            if (found >= 0) {
                break;
            }
        }
    }
    if (found >= 0) {
        ClosePages();
        shelf_stats = false;
        shelf_stage = false;
        shelf_section = found + 1;
        shelf_stale = true;
        shelf_titles.clear();
        spine_lift.clear();
        NeoResetShelf();
        update();
    } else if (scripts != nullptr) {
        ShowScripts(console);
    }
}

SavesPanel* HomeWindow::EnableSaves() {
    if (saves_panel) {
        return saves_panel;
    }
    saves_panel = new SavesPanel(this);
    saves_panel->hide();
    saves_panel->ask = [this](const QString& title, const QStringList& said, int now, std::function<void(int)> take) {
        OpenChoices(title, said, now, std::move(take));
    };
    saves_panel->sound = [this](int which) { PlayPageSound(which); };
    saves_panel->entered = [this] {
        if (!pages_rows) {
            pages_rows = true;
            update();
        }
    };
    saves_panel->say = [this](const QString& text) { Say(text); };
    // A state or save names its game by its ID, or (an older state of a core made from a libretro
    // build) by its file's name: the page matches each to the library's games of its own
    // console, the ones the program itself lists ("reader-home-<console>").
    saves_panel->games = [this] {
        QList<SavesPanel::LibraryGame> out;
        const QString own = QStringLiteral("reader-home-");
        for (const Game& game : library.games) {
            if (game.app.startsWith(own)) {
                out.append({game.app.mid(own.size()), ShelfName(game.title), game.id, game.path, game.app});
            }
        }
        return out;
    };
    saves_panel->title_of = [](const QString& id) {
        const TitleRecord record = RecordOf(id.toUpper());
        return !record.japanese.isEmpty() ? record.japanese : record.english;
    };
    saves_panel->reveal = [](const QString& path) {
        const QFileInfo info(path);
        QDesktopServices::openUrl(QUrl::fromLocalFile(info.isDir() ? info.absoluteFilePath() : info.absolutePath()));
    };
    Changed();
    return saves_panel;
}

void HomeWindow::ShowSaves(int tab) {
    if (!shelf_pages) {
        OpenPages();
    }
    const QList<Item> items = Items();
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].kind == Item::Saves) {
            axis_choice = i;
            pages_rows = true;
        }
    }
    if (saves_panel) {
        saves_panel->ChooseTab(tab);
    }
    update();
}

OcrPanel* HomeWindow::EnableOcr() {
    if (ocr_panel) {
        return ocr_panel;
    }
    ocr_panel = new OcrPanel(this);
    ocr_panel->hide();
    ocr_panel->ask = [this](const QString& title, const QStringList& said, int now, std::function<void(int)> take, const QString& note) {
        OpenChoices(title, said, now, std::move(take), {}, {}, note);
    };
    ocr_panel->sound = [this](int which) { PlayPageSound(which); };
    ocr_panel->entered = [this] {
        if (!pages_rows) {
            pages_rows = true;
            update();
        }
    };
    ocr_panel->say = [this](const QString& text) { Say(text); };
    // A game's box as the shelf draws it: the library's game of that ID, else a window's picture
    // as it was when it was added.
    ocr_panel->cover = [this](const QString& id) {
        for (const Game& game : library.games) {
            if (game.id == id) {
                return TitleCover(game);
            }
        }
        return TitleCoverOf(id, Lines::CoverOf(SharedFolder(), id));
    };
    ocr_panel->system_of = [this](const QString& console) {
        const QString system = LibrarySystemOf(console);
        if (system.isEmpty()) {
            return console == Lines::System ? Lines::System : console.toUpper();
        }
        return ShortSystem(library, system);
    };
    ocr_panel->name_of = [this](const QString& id, const QString& title) { return ShelfNameOf(id, title); };
    // The wizard's step with the engines (1), or the service's address, source and token (2).
    ocr_panel->open_settings = [this](int which) {
        OpenWizard(which == 2 ? 2 : 1);
    };
    ocr_panel->changed = [this](bool titles) {
        const QString folder = SharedFolder();
        const Lines::Sources sources = Lines::Load(folder);
        QSet<QString> ids;
        for (const Lines::CoreGame& game : sources.games) {
            ids.insert(game.id);
        }
        SetOcrGames(ids);
        if (titles) {
            // A window read by OCR left the list: the library's file of those titles follows.
            if (lines_changed) {
                lines_changed();
            } else {
                Lines::WriteApp(folder, sources, QCoreApplication::applicationFilePath(), nullptr);
            }
            ReloadKeepingChoice();
        }
        Changed();
    };
    Changed();
    return ocr_panel;
}

void HomeWindow::ShowOcr(int tab) {
    if (!shelf_pages) {
        OpenPages();
    }
    const QList<Item> items = Items();
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].kind == Item::Ocr) {
            axis_choice = i;
            pages_rows = true;
        }
    }
    if (ocr_panel) {
        ocr_panel->Reload();
        ocr_panel->ChooseTab(tab);
    }
    update();
}

bool HomeWindow::OcrShown() const {
    if (!shelf_pages || !ocr_panel || !find_text.isNull()) {
        return false;
    }
    const QList<Item> items = Items();
    return axis_choice >= 0 && axis_choice < items.size() && items[axis_choice].kind == Item::Ocr;
}

bool HomeWindow::SavesShown() const {
    if (!shelf_pages || !saves_panel || !find_text.isNull()) {
        return false;
    }
    const QList<Item> items = Items();
    return axis_choice >= 0 && axis_choice < items.size() && items[axis_choice].kind == Item::Saves;
}

bool HomeWindow::ScriptsShown() const {
    if (!shelf_pages || scripts == nullptr || !find_text.isNull()) {
        return false;
    }
    const QList<Item> items = Items();
    return axis_choice >= 0 && axis_choice < items.size() && items[axis_choice].kind == Item::Scripts;
}

bool HomeWindow::DictionariesShown() const {
    if (!shelf_pages || dictionaries == nullptr || !find_text.isNull()) {
        return false;
    }
    const QList<Item> items = Items();
    return axis_choice >= 0 && axis_choice < items.size() && items[axis_choice].kind == Item::Dictionaries;
}

void HomeWindow::AnkiClosed() {
    if (anki_from_welcome) {
        anki_from_welcome = false;
        if (wizard_on && setting_value && !setting_value(QStringLiteral("Anki")).startsWith(QStringLiteral("NOT SET"))) {
            WelcomeNext();
        }
    }
    setFocus();
    update();
}

void HomeWindow::PlayPageSound(int which) {
    static constexpr Sound sounds_of[] = {Sound::Move, Sound::Select, Sound::Back, Sound::Refuse};
    sounds.Play(sounds_of[std::clamp(which, 0, 3)]);
}

DictionaryPanel::Style HomeWindow::PageStyle() const {
    DictionaryPanel::Style style;
    if (!shelf_look) {
        return style;
    }
    const ShelfLook& l = *shelf_look;
    static_cast<ThemeColours&>(style) = {l.ground, l.raised, l.ink, l.muted, l.accent,
                                         l.rule.isValid() && l.rule.alpha() > 0 ? l.rule : l.muted};
    style.row = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 13.5);
    // The tables' columns and the row of buttons over them have only so much room.
    style.mono = PlainFont(l.mono, std::min(11.5, MenuText::Px(10.5)), 0.12);
    style.mono_small = ShelfFont(l.mono, 10, 0.08);
    style.head = PlainFont(l.mono, std::min(9.8, MenuText::Px(9)), 0.14);
    style.heading = ShelfFont(l.display, 17, 0.04);
    style.scale = std::min(width() / SheetW, height() / SheetH);
    return style;
}

void HomeWindow::PlaceDictionaries() {
    // Over the page's place for rows, once the page is at rest; dressed in the page's look.
    if (!dictionary_panel && !scripts_panel && !cores_panel && !saves_panel && !ocr_panel) {
        return;
    }
    if (shelf_look) {
        // Both dressed in the page's look, again when the theme or the window's size changes.
        const ShelfLook& l = *shelf_look;
        const double scale = std::min(width() / SheetW, height() / SheetH);
        const QString dressed = QStringLiteral("%1|%2|%3").arg(l.key).arg(scale).arg(MenuText::chosen);
        if (dressed != dictionary_style) {
            dictionary_style = dressed;
            const DictionaryPanel::Style style = PageStyle();
            if (dictionary_panel) {
                dictionary_panel->SetStyle(style);
            }
            if (scripts_panel) {
                scripts_panel->SetStyle(style);
            }
            if (cores_panel) {
                cores_panel->SetStyle(style);
            }
            if (saves_panel) {
                saves_panel->SetStyle(style);
            }
            if (ocr_panel) {
                ocr_panel->SetStyle(style);
            }
            if (box_art) {
                box_art->SetStyle(style);
            }
            if (page_dressed) {
                page_dressed(style);
            }
        }
    }
    {
        // The Game scripts page's list, as the Dictionaries one below.
        const bool scripts_there = scripts_panel && ScriptsShown() && pages_at > 0.98 && !wizard_on;
        if (scripts_panel && !scripts_there && scripts_panel->isVisible()) {
            if (scripts_panel->isAncestorOf(QApplication::focusWidget())) {
                setFocus();
            }
            scripts_panel->hide();
        } else if (scripts_there) {
            const double scale = std::min(width() / SheetW, height() / SheetH);
            const QRectF area(440, 92, ShelfRight + 12 - 440, 552);
            const QRect place = QRectF((width() - SheetW * scale) / 2 + area.x() * scale, (height() - SheetH * scale) / 2 + area.y() * scale,
                                       area.width() * scale, area.height() * scale)
                                    .toRect();
            if (scripts_panel->geometry() != place) {
                scripts_panel->setGeometry(place);
            }
            scripts_panel->SetActive(pages_rows);
            if (!scripts_panel->isVisible()) {
                scripts_panel->Reload();
                scripts_panel->show();
            }
        }
    }
    {
        // The Saves page's list, placed as the others.
        const bool saves_there = saves_panel && SavesShown() && pages_at > 0.98 && !wizard_on;
        if (saves_panel && !saves_there && saves_panel->isVisible()) {
            if (saves_panel->isAncestorOf(QApplication::focusWidget())) {
                setFocus();
            }
            saves_panel->hide();
        } else if (saves_there) {
            const double scale = std::min(width() / SheetW, height() / SheetH);
            const QRectF area(440, 92, ShelfRight + 12 - 440, 552);
            const QRect place = QRectF((width() - SheetW * scale) / 2 + area.x() * scale, (height() - SheetH * scale) / 2 + area.y() * scale,
                                       area.width() * scale, area.height() * scale)
                                    .toRect();
            if (saves_panel->geometry() != place) {
                saves_panel->setGeometry(place);
            }
            saves_panel->SetActive(pages_rows);
            if (!saves_panel->isVisible()) {
                saves_panel->Reload();
                saves_panel->show();
            }
        }
    }
    {
        // The OCR page's list, placed as the others.
        const bool ocr_there = ocr_panel && OcrShown() && pages_at > 0.98 && !wizard_on;
        if (ocr_panel && !ocr_there && ocr_panel->isVisible()) {
            if (ocr_panel->isAncestorOf(QApplication::focusWidget())) {
                setFocus();
            }
            ocr_panel->hide();
        } else if (ocr_there) {
            const double scale = std::min(width() / SheetW, height() / SheetH);
            const QRectF area(440, 92, ShelfRight + 12 - 440, 552);
            const QRect place = QRectF((width() - SheetW * scale) / 2 + area.x() * scale, (height() - SheetH * scale) / 2 + area.y() * scale,
                                       area.width() * scale, area.height() * scale)
                                    .toRect();
            if (ocr_panel->geometry() != place) {
                ocr_panel->setGeometry(place);
            }
            ocr_panel->SetActive(pages_rows);
            if (!ocr_panel->isVisible()) {
                ocr_panel->Reload();
                ocr_panel->show();
            }
        }
    }
    {
        // The Cores page's list, placed as the others.
        const bool cores_there = cores_panel && CoresShown() && pages_at > 0.98 && !wizard_on;
        if (cores_panel && !cores_there && cores_panel->isVisible()) {
            if (cores_panel->isAncestorOf(QApplication::focusWidget())) {
                setFocus();
            }
            cores_panel->hide();
        } else if (cores_there) {
            const double scale = std::min(width() / SheetW, height() / SheetH);
            const QRectF area(440, 92, ShelfRight + 12 - 440, 552);
            const QRect place = QRectF((width() - SheetW * scale) / 2 + area.x() * scale, (height() - SheetH * scale) / 2 + area.y() * scale,
                                       area.width() * scale, area.height() * scale)
                                    .toRect();
            if (cores_panel->geometry() != place) {
                cores_panel->setGeometry(place);
            }
            cores_panel->SetActive(pages_rows);
            if (!cores_panel->isVisible()) {
                cores_panel->Reload();
                cores_panel->show();
            }
        }
    }
    if (!dictionary_panel) {
        return;
    }
    const bool there = DictionariesShown() && pages_at > 0.98 && !wizard_on;
    if (!there) {
        if (dictionary_panel->isVisible()) {
            if (dictionary_panel->isAncestorOf(QApplication::focusWidget())) {
                setFocus();
            }
            dictionary_panel->hide();
        }
        return;
    }
    const double scale = std::min(width() / SheetW, height() / SheetH);
    const QRectF area(440, 92, ShelfRight + 12 - 440, 552);
    const QRect place = QRectF((width() - SheetW * scale) / 2 + area.x() * scale, (height() - SheetH * scale) / 2 + area.y() * scale,
                               area.width() * scale, area.height() * scale)
                            .toRect();
    if (dictionary_panel->geometry() != place) {
        dictionary_panel->setGeometry(place);
    }
    dictionary_panel->SetActive(pages_rows);
    if (!dictionary_panel->isVisible()) {
        dictionary_panel->Reload();
        dictionary_panel->show();
    }
}

void HomeWindow::DictionaryImportAsk() {
    // One action for both: a file picker takes files or a folder, never either.
    OpenChoices(QStringLiteral("IMPORT DICTIONARIES"),
                {QStringLiteral("Files"), QStringLiteral("Folders")}, -1,
                [this](int index) { QTimer::singleShot(0, this, [this, index] { DictionaryImportFrom(index); }); });
}

void HomeWindow::DictionaryImportFrom(int index) {
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
        Say(QStringLiteral("Couldn't open the file chooser: there is no display"));
        return;
    }
    QSettings settings;
    const QString last = settings.value(QStringLiteral("dictionaries/last_folder"), QDir::homePath()).toString();
    QStringList chosen;
    if (index == 0) {
        chosen = QFileDialog::getOpenFileNames(this, QStringLiteral("Import dictionaries"), last,
                                               QStringLiteral("Yomitan dictionaries (*.zip);;All files (*)"));
    } else {
        const QString folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Import a folder of dictionaries"), last);
        if (!folder.isEmpty()) {
            chosen.append(folder);
        }
    }
    if (chosen.isEmpty()) {
        return;
    }
    settings.setValue(QStringLiteral("dictionaries/last_folder"),
                      index == 0 ? QFileInfo(chosen.first()).absolutePath() : chosen.first());
    dictionaries->Import(chosen);
}


void HomeWindow::ScreenScraperAccount() {
    // ScreenScraper requires both an account and a developer ID/password. Neither is bundled;
    // both are entered in this dialog and stored in application settings.
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
        Say(QStringLiteral("Couldn't open the account window: there is no display"));
        return;
    }
    Art::Sources sources = Art::LoadSources();
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("ScreenScraper account"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* about = new QLabel(QStringLiteral("Fetch box art and spines from screenscraper.fr. Enter your ScreenScraper "
                                            "account along with a ScreenScraper developer ID and password (available on "
                                            "request from ScreenScraper)."));
    about->setWordWrap(true);
    layout->addWidget(about);
    auto* form = new QFormLayout;
    auto* user = new QLineEdit(sources.ss_user);
    auto* password = new QLineEdit(sources.ss_password);
    password->setEchoMode(QLineEdit::Password);
    auto* dev_id = new QLineEdit(sources.ss_dev_id);
    auto* dev_password = new QLineEdit(sources.ss_dev_password);
    dev_password->setEchoMode(QLineEdit::Password);
    form->addRow(QStringLiteral("Username"), user);
    form->addRow(QStringLiteral("Password"), password);
    form->addRow(QStringLiteral("Developer ID"), dev_id);
    form->addRow(QStringLiteral("Developer password"), dev_password);
    layout->addLayout(form);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.resize(460, dialog.sizeHint().height());
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    sources.ss_user = user->text().trimmed();
    sources.ss_password = password->text();
    sources.ss_dev_id = dev_id->text().trimmed();
    sources.ss_dev_password = dev_password->text();
    if (!sources.ss_dev_id.isEmpty() && !sources.ss_dev_password.isEmpty()) {
        sources.screenscraper = true;
    } else if (sources.ss_dev_id.isEmpty() && sources.ss_dev_password.isEmpty() && sources.ss_user.isEmpty()) {
        sources.screenscraper = false;
    }
    Art::SaveSources(sources);
    Say(sources.ScreenScraperReady() ? QStringLiteral("ScreenScraper enabled for box art") : QStringLiteral("ScreenScraper account saved"));
    Changed();
}
