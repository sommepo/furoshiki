// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// What a settings row is, and what a click, an arrow, a typed number and Reset do with it; the
// signs at the rows' right; the search for a setting. Included by home_window.cpp.

namespace {

/// Above this many steps from end to end, a number is typed rather than stepped to.
constexpr int StepsWorthPressing = 200;

/// The shelf's settings that a Reset can put back (the switches turn back with one press).
constexpr const char* DefaultTheme = "kon";
constexpr const char* DefaultBackground = "dots";
constexpr const char* DefaultSort = "0-";
constexpr int DefaultLayout = 3;

} // namespace

HomeWindow::Sign HomeWindow::SignOf(int index) const {
    const SettingRow& row = SettingRows[index];
    if (row.host == 4 || qstrcmp(row.section, "Keys") == 0) {
        return Sign::None; // a group has its own arrow; the keys are only said
    }
    const QString name = QString::fromLatin1(row.name);
    Sign sign = Sign::Opens;
    if (row.key != nullptr) {
        sign = row.step == 0 ? Sign::Switch : Sign::Number;
    } else if (row.host != 0) {
        sign = setting_kind ? setting_kind(name) : row.host == 2 ? Sign::Opens : Sign::None;
    } else {
        static const QHash<QString, Sign> own{
            {QStringLiteral("Reduce motion"), Sign::Switch},
            {QStringLiteral("Translucent overlays"), Sign::Switch},
            {QStringLiteral("Menu sounds"), Sign::Switch},
            {QStringLiteral("Full screen"), Sign::Switch},
            {QStringLiteral("Fit window to game"), Sign::Switch},
            {QStringLiteral("Show statistics tab"), Sign::Switch},
            {QStringLiteral("Reading mode"), Sign::Switch},
            {QStringLiteral("Find game folders"), Sign::Switch},
            {QStringLiteral("Box art from VNDB"), Sign::Switch},
            {QStringLiteral("Box art from public collections"), Sign::Switch},
            {QStringLiteral("Box art from ScreenScraper"), Sign::Switch},
            {QStringLiteral("Import several dictionaries at once"), Sign::Switch},
            {QStringLiteral("Look"), Sign::List},
            {QStringLiteral("Background"), Sign::List},
            {QStringLiteral("Menu text size"), Sign::List},
            {QStringLiteral("Icon"), Sign::List},
            {QStringLiteral("Library layout"), Sign::List},
            {QStringLiteral("Sort by"), Sign::List},
            {QStringLiteral("Game titles"), Sign::List},
            {QStringLiteral("Show games"), Sign::List},
            {QStringLiteral("Show supported games not in the library"), Sign::Switch},
            {QStringLiteral("Window size"), Sign::List},
            {QStringLiteral("Daily goal"), Sign::Number},
            {QStringLiteral("Lines address"), Sign::Typed},
            {QStringLiteral("Version"), Sign::None},
            {QStringLiteral("More"), Sign::None},
            {QStringLiteral("Read again what the reader apps say"), Sign::None}};
        sign = own.value(name, Sign::Opens);
    }
    if (sign == Sign::Number) {
        const std::optional<NumberRow> number = NumberOf(index);
        if (number && (number->high - number->low) / std::max(1, number->step) > StepsWorthPressing) {
            return Sign::Typed;
        }
    }
    return sign;
}

HomeWindow::Sign HomeWindow::SignOf(const PlaySetting& setting) {
    switch (setting.kind) {
    case PlaySetting::Switch:
        return Sign::Switch;
    case PlaySetting::Number:
        return setting.step > 0 && (setting.high - setting.low) / setting.step > StepsWorthPressing ? Sign::Typed : Sign::Number;
    case PlaySetting::Choice:
        return Sign::List;
    case PlaySetting::Text:
        return setting.key == QStringLiteral("anki.deck") ? Sign::List : Sign::Typed;
    case PlaySetting::Folder:
        return Sign::Opens;
    default:
        return Sign::None;
    }
}

std::optional<HomeWindow::NumberRow> HomeWindow::NumberOf(int index) const {
    const SettingRow& row = SettingRows[index];
    if (row.key != nullptr && row.step != 0) {
        // Kept as a share, said and typed in per cent.
        const double now = shared.value(QStringLiteral("steam")).toObject().value(QLatin1String(row.key)).toDouble(row.normal);
        const auto cent = [](double share) { return static_cast<int>(std::lround(share * 100)); };
        return NumberRow{cent(now), cent(row.low), cent(row.high), cent(row.step), 0, QStringLiteral(" per cent")};
    }
    if (IsSetting(index, "Daily goal")) {
        return NumberRow{DailyGoal(), 0, GoalMost, GoalStep, 0, QStringLiteral(" characters, 0 for off")};
    }
    return row.host != 0 && setting_number ? setting_number(QString::fromLatin1(row.name)) : std::nullopt;
}

bool HomeWindow::OpenNumber(int index) {
    const std::optional<NumberRow> number = NumberOf(index);
    if (!number) {
        return false;
    }
    const SettingRow& row = SettingRows[index];
    sounds.Play(Sound::Select);
    AskCard::Number(this, Labelled(QString::fromLatin1(row.section), QString::fromLatin1(row.name)), number->now, number->low, number->high, number->step,
                    [this, index](int typed) {
                        const SettingRow& row = SettingRows[index];
                        if (row.key != nullptr) {
                            SetSlide(index, typed / 100.0);
                        } else if (IsSetting(index, "Daily goal")) {
                            SetDailyGoal(typed);
                        } else if (setting_number_take) {
                            setting_number_take(QString::fromLatin1(row.name), typed);
                        }
                        Changed();
                    },
                    number->more);
    return true;
}

bool HomeWindow::RowChanged(int index) const {
    const SettingRow& row = SettingRows[index];
    const QString name = QString::fromLatin1(row.name);
    if (row.key != nullptr) {
        const QJsonValue kept = shared.value(QStringLiteral("steam")).toObject().value(QLatin1String(row.key));
        return std::abs((row.step == 0 ? static_cast<double>(kept.toBool(row.normal != 0)) : kept.toDouble(row.normal)) - row.normal) > 1e-6;
    }
    if (row.host != 0) {
        return row.host != 4 && setting_is_set && setting_is_set(name);
    }
    if (name == QStringLiteral("Look")) {
        return shelf_look && shelf_look->key != QLatin1String(DefaultTheme);
    }
    if (name == QStringLiteral("Background")) {
        return BackgroundShown() != QLatin1String(DefaultBackground);
    }
    if (name == QStringLiteral("Menu text size")) {
        return MenuText::chosen != 0;
    }
    if (name == QStringLiteral("Library layout")) {
        return shelf_layout != DefaultLayout;
    }
    if (name == QStringLiteral("Icon")) {
        return ChosenIcon() != DefaultIcon();
    }
    if (name == QStringLiteral("Sort by")) {
        return QSettings().value(QStringLiteral("shelf/sort"), QLatin1String(DefaultSort)).toString() != QLatin1String(DefaultSort);
    }
    if (name == QStringLiteral("Game titles")) {
        return JapaneseTitles();
    }
    if (name == QStringLiteral("Show games")) {
        return !all_games;
    }
    if (name == QStringLiteral("Show supported games not in the library")) {
        return missing_on;
    }
    if (name == QStringLiteral("Window size")) {
        return sizing.Remember();
    }
    if (name == QStringLiteral("Daily goal")) {
        return DailyGoal() != 0;
    }
    if (name == QStringLiteral("Lines address")) {
        return Lines::Load(SharedFolder()).address != Lines::DefaultAddress;
    }
    return false;
}

bool HomeWindow::ResetRow(int index) {
    if (!RowChanged(index)) {
        return false;
    }
    const SettingRow& row = SettingRows[index];
    const QString name = QString::fromLatin1(row.name);
    if (row.key != nullptr) {
        SetSlide(index, row.normal);
    } else if (row.host != 0) {
        setting_reset(name);
    } else if (name == QStringLiteral("Look")) {
        SetShelfTheme(QLatin1String(DefaultTheme), true);
    } else if (name == QStringLiteral("Background")) {
        SetBackground(QLatin1String(DefaultBackground), true);
    } else if (name == QStringLiteral("Menu text size")) {
        SetMenuText(0, true);
    } else if (name == QStringLiteral("Library layout")) {
        SetLayout(DefaultLayout);
    } else if (name == QStringLiteral("Icon")) {
        ChooseIcon(DefaultIcon());
    } else if (name == QStringLiteral("Sort by")) {
        QSettings().remove(QStringLiteral("shelf/sort"));
        SortLoad();
        shelf_stale = true;
    } else if (name == QStringLiteral("Game titles")) {
        ShowJapaneseTitles(false);
    } else if (name == QStringLiteral("Show games")) {
        ShowAllGames(true);
    } else if (name == QStringLiteral("Show supported games not in the library")) {
        ShowMissingGames(false);
    } else if (name == QStringLiteral("Window size")) {
        sizing.SetRemember(false);
    } else if (name == QStringLiteral("Daily goal")) {
        SetDailyGoal(0);
    } else if (name == QStringLiteral("Lines address")) {
        SetLinesAddress(Lines::DefaultAddress);
    }
    return true;
}

QString HomeWindow::ShelfThemeKey() const {
    return shelf_look ? shelf_look->key : QString();
}

QString HomeWindow::ShelfThemeName() const {
    return shelf_look ? shelf_look->name : QString();
}

void HomeWindow::SetLayout(int layout) {
    shelf_layout = layout;
    QSettings().setValue(QStringLiteral("shelf/layout"), shelf_layout);
}

void HomeWindow::ShowJapaneseTitles(bool japanese) {
    // English or Japanese first on the shelf (ShelfTitleOf); the order by name follows.
    SetJapaneseTitles(japanese);
    QSettings().setValue(QStringLiteral("library/titles"), japanese ? QStringLiteral("japanese") : QStringLiteral("english"));
    shelf_stale = true;
}

void HomeWindow::ShowAllGames(bool all) {
    // Every game on the shelf, or only those something reads (ShelfShows). The console in hand
    // stays by its name; one with no game left to show gives way to all.
    const QString section = shelf_section > 0 ? ShelfSections().value(shelf_section - 1) : QString();
    all_games = all;
    QSettings().setValue(QStringLiteral("library/all_games"), all_games);
    shelf_section = section.isEmpty() ? 0 : static_cast<int>(ShelfSections().indexOf(section)) + 1;
    shelf_stale = true;
}

void HomeWindow::ShowMissingGames(bool on) {
    // The console in hand stays by its name; one with only missing games gives way to all.
    const QString section = shelf_section > 0 ? ShelfSections().value(shelf_section - 1) : QString();
    missing_on = on;
    QSettings().setValue(QStringLiteral("library/missing_games"), on);
    missing_games.reset();
    shelf_section = section.isEmpty() ? 0 : static_cast<int>(ShelfSections().indexOf(section)) + 1;
    shelf_stale = true;
    if (on) {
        FetchMissingLists();
        if (missing_art_timer != nullptr) {
            missing_art_timer->start(); // their boxes, once the lists are here
        }
    }
}

// ---- Holding an arrow ----

void HomeWindow::HoldArrow(int key) {
    hold_key = key;
    hold_times = 0;
    if (!hold_timer) {
        hold_timer = std::make_unique<QTimer>();
        connect(hold_timer.get(), &QTimer::timeout, this, [this] {
            if (!shelf_pages || AskCard::Current() != nullptr || picker != nullptr) {
                LetArrowGo();
                return;
            }
            const auto said = [this] {
                const Item item = Items().value(axis_choice);
                return Rows(item).value(RowChoice(item)).value;
            };
            const QString before = said();
            ShelfKey(hold_key);
            if (said() == before) {
                LetArrowGo(); // at its end
                return;
            }
            // Slowly at first, so that one step more is easy to stop at; then quicker.
            ++hold_times;
            hold_timer->start(hold_times < 8 ? 110 : hold_times < 24 ? 55 : 28);
        });
    }
    hold_timer->start(420);
}

void HomeWindow::LetArrowGo() {
    if (hold_timer) {
        hold_timer->stop();
    }
}

// ---- The search for a setting ----

QList<HomeWindow::FoundSetting> HomeWindow::FoundSettings(const QString& text) {
    QList<FoundSetting> best, others;
    const auto keep = [&](const FoundSetting& one, const QString& label, const QString& page, const QString& more) {
        const int match = SettingSearch::Match(text, label, page, more);
        if (match > 0) {
            (match == 2 ? best : others).append(one);
        }
    };
    if (text.trimmed().isEmpty()) {
        return {};
    }
    const QList<Item> items = Items();
    // A page by the name it has in the column (its rows may know it by another).
    const auto page_name = [&](const QString& page) {
        const auto item = std::find_if(items.cbegin(), items.cend(), [&](const Item& one) { return one.kind == Item::Settings && one.system == page; });
        return Labelled(QStringLiteral("Page"), item == items.cend() ? page : item->label);
    };
    // The pages themselves.
    for (int i = 0; i < items.size(); ++i) {
        if (items[i].kind != Item::System && !HiddenItem(items[i])) {
            FoundSetting one;
            one.page = i;
            one.name = Labelled(QStringLiteral("Page"), items[i].label);
            keep(one, one.name, {}, {});
        }
    }
    for (int i = 0; i < SettingCount; ++i) {
        const SettingRow& row = SettingRows[i];
        const QString name = QString::fromLatin1(row.name);
        if (name == QStringLiteral("More") || RowUnused(row) ||
            (qstrcmp(row.section, "Saves") == 0 && SaveFolderConsoles().isEmpty()) || (row.host == 4 && !GroupShown(i)) ||
            (deleted_chars <= 0 && name == QStringLiteral("Restore deleted statistics"))) {
            continue;
        }
        FoundSetting one;
        one.setting = i;
        const QString section = QString::fromLatin1(row.section);
        const int group = GroupOfSetting(i);
        const QString in = group < 0 ? QString() : Labelled(section, QString::fromLatin1(SettingRows[group].name));
        const QString label = Labelled(section, name);
        one.name = in.isEmpty() ? label : in + QStringLiteral(" › ") + label;
        one.place = page_name(section);
        // The table's own name for a row is asked too, as its label may be another.
        keep(one, label, one.place + QLatin1Char(' ') + in, QString::fromUtf8(row.about) + QLatin1Char(' ') + name);
    }
    // The cores' options: one that every core understands once, on the default settings; the rest
    // on the core's page.
    QSet<QString> common;
    for (const PlayConsole& console : std::as_const(consoles)) {
        for (const PlaySetting& setting : console.settings) {
            if (setting.Hidden() || (setting.Common() && common.contains(setting.key))) {
                continue;
            }
            FoundSetting one;
            one.core_key = setting.key;
            one.name = setting.label.isEmpty() ? CommonLabel(setting.key) : setting.label;
            if (setting.Common()) {
                common.insert(setting.key);
                one.place = QStringLiteral("Default settings");
            } else {
                one.console = console.key;
                one.place = IsPcEngine(console.key) ? PcEngineSystem(console.key) : ConsoleFull(console.key, console.name);
            }
            keep(one, one.name, one.place, QStringLiteral("cores ") + setting.group);
        }
    }
    return best + others;
}

void HomeWindow::GoToFound(const FoundSetting& found) {
    CloseSearch();
    if (found.setting >= 0) {
        GoToSetting(found.setting);
    } else if (found.page >= 0) {
        axis_choice = found.page;
        pages_rows = true;
        Changed();
    } else if (ShowCoreOptions(found.console)) {
        if (console_layer > 0) {
            for (const PlaySetting& setting : ConsoleSettings()) {
                console_group = setting.key == found.core_key ? setting.group : console_group;
            }
        }
        const QList<PlaySetting> settings = LayerSettings();
        for (int i = 0; i < settings.size(); ++i) {
            if (settings[i].kind != PlaySetting::Group && settings[i].key == found.core_key) {
                row_choice.insert(Items().value(axis_choice).label, ConsoleHeadRows() - ConsoleRowsHidden() + i);
            }
        }
        Changed();
    }
}

void HomeWindow::OpenSearch() {
    find_text = QLatin1String("");
    find_choice = 0;
    find_first = 0;
    find_in_hand = false;
    sounds.Play(Sound::Select);
    update();
}

bool HomeWindow::SearchText(int key, const QString& text) {
    const bool field = find_in_hand && !pages_rows;
    if (!shelf_pages || wizard_on || history.open || (find_text.isNull() && !field)) {
        return false;
    }
    if (text.isEmpty() || !text.at(0).isPrint() || (find_text.isNull() && (key == Qt::Key_Space || key == Qt::Key_Slash))) {
        return false;
    }
    if (find_text.isNull()) {
        OpenSearch();
    }
    find_text += text.simplified().isEmpty() ? QStringLiteral(" ") : text;
    find_choice = 0;
    find_first = 0;
    update();
    return true;
}

void HomeWindow::CloseSearch() {
    find_text = QString();
    find_in_hand = false;
}

void HomeWindow::PaintSearchField(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const QFont font = ShelfFont(l.text, 14);
    const bool typing = !find_text.isNull();
    const double lit = Ease(SearchHit, 0, typing || find_in_hand || ShelfHovered(SearchHit, 0));
    const double right = 350, base = 88;
    const QColor ink = Mix(QuietInk(l), l.ink, lit);
    // The glass.
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(find_in_hand ? SmallAccent(ColoursOf(l)) : ink, 1.6, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(ShelfLeft + 5, base - 6), 4.2, 4.2);
    p.drawLine(QPointF(ShelfLeft + 8.2, base - 2.8), QPointF(ShelfLeft + 11.5, base + 0.5));
    p.restore();
    const double left = ShelfLeft + 22;
    if (typing && !find_text.isEmpty()) {
        const QString shown = QFontMetricsF(font).elidedText(find_text, Qt::ElideLeft, right - left - 10);
        const double wide = Put(p, font, left, base, shown, l.ink);
        p.fillRect(QRectF(left + wide + 2, base - 12, 1.4, 15), l.ink);
    } else {
        if (typing) {
            p.fillRect(QRectF(left - 4, base - 12, 1.4, 15), l.ink);
        }
        if (find_in_hand) {
            PutHalo(p, font, left, base, QStringLiteral("Search settings"), l.ink, l.accent, dots_time, l.ground.lightness() > 140);
        } else {
            Put(p, font, left, base, QStringLiteral("Search settings"), ink);
        }
    }
    p.fillRect(QRectF(ShelfLeft, 97, right - ShelfLeft, 1), Mix(l.rule, l.ink, lit * 0.6));
    shelf_hits.append({QRectF(ShelfLeft - 6, 68, right - ShelfLeft + 12, 30), SearchHit, 0});
}

void HomeWindow::PaintFound(QPainter& p, double left, double right) {
    const ShelfLook& l = *shelf_look;
    const QFont name = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 15.5);
    const QFont value = ShelfFont(l.mono, 11.5, 0.05);
    const bool light_ground = l.ground.lightness() > 140;
    const double top = ShelfTop + 8, row_height = 34;
    const QList<FoundSetting> found = FoundSettings(find_text);
    const int count = static_cast<int>(found.size());
    if (count == 0) {
        if (!find_text.trimmed().isEmpty()) {
            Put(p, name, left + 16, top + 22, QStringLiteral("No results"), QuietInk(l));
        }
        return;
    }
    const RowsRoom room = RoomFor(count, top, row_height);
    find_choice = std::clamp(find_choice, 0, count - 1);
    if (find_seen != find_choice) {
        find_seen = find_choice; // the keys bring it into sight, the wheel does not take it back
        find_first = std::clamp(find_first, find_choice - room.whole + 1, find_choice);
    }
    find_first = std::clamp(find_first, 0, std::max(0, count - room.whole));
    p.fillRect(QRectF(left, top, right - left, 1), l.rule);
    p.save();
    p.setClipRect(QRectF(left - 2, top, right - left + 4, room.tall + 1));
    for (int i = find_first; i < std::min(count, find_first + room.whole + 1); ++i) {
        const bool on = i == find_choice;
        const double lit = Ease(19, i, ShelfHovered(19, i));
        const double base = top + 22 + (i - find_first) * row_height;
        const double opacity = p.opacity();
        p.setOpacity(opacity * RowShare(base - 21, row_height, top + room.tall));
        if (on) {
            QLinearGradient wash(left, 0, right, 0);
            wash.setColorAt(0.0, Faded(l.accent, 0.11));
            wash.setColorAt(1.0, Faded(l.accent, 0.0));
            p.fillRect(QRectF(left, base - 21, right - left, row_height - 1), wash);
        }
        const double said = Put(p, value, right - 16, base - 1, Capitals(found[i].place), on ? l.ink : QuietInk(l), 1);
        const QString label = Paint::Fit(found[i].name, name, right - left - 32 - said - 24);
        if (on) {
            PutHalo(p, name, left + 16, base, label, l.ink, l.accent, dots_time, light_ground);
        } else {
            Put(p, name, left + 16, base, label, Mix(RowInk(l), l.ink, lit));
        }
        p.fillRect(QRectF(left, base + row_height - 22, right - left, 1), Faded(l.rule, 0.65));
        shelf_hits.append({QRectF(left, base - 22, right - left, row_height).intersected(QRectF(left, top, right - left, room.tall)), 19, i});
        p.setOpacity(opacity);
    }
    p.restore();
}

// ---- Drawing the rows ----

double HomeWindow::RowShare(double top, double row_height, double end) {
    const double share = std::clamp((end - top) / row_height, 0.0, 1.0);
    return share > 0.97 ? 1 : 0.2 + 0.6 * share;
}

HomeWindow::RowsRoom HomeWindow::RoomFor(int count, double top, double row_height) {
    // As many whole rows as there is room for; with more below, the last place shows a part of
    // the next one, faint, so that the list is seen to go on.
    const double tall = ShelfBottom + 14 - top;
    const int fit = static_cast<int>(std::floor(tall / row_height));
    if (count <= fit) {
        return {count, count * row_height};
    }
    const int whole = std::max(1, static_cast<int>(std::floor(tall / row_height - 0.45)));
    return {whole, tall};
}

void HomeWindow::PaintSign(QPainter& p, const Row& row, int index, double middle, double right, const QColor& ink, bool in_hand) {
    const ShelfLook& l = *shelf_look;
    const double centre = right - 23;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath line;
    const auto draw = [&](const QColor& colour, double wide = 1.6) {
        p.setPen(QPen(colour, wide, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(line);
    };
    switch (row.sign) {
    case Sign::Switch: {
        const double wide = U(SwitchWide), tall = U(SwitchTall);
        const QRectF pill(centre - wide / 2, middle - tall / 2, wide, tall);
        if (in_hand) {
            // The glow that marks the row in hand, round its switch too.
            for (int ring = 3; ring > 0; --ring) {
                p.setPen(Qt::NoPen);
                p.setBrush(Faded(l.accent, 0.10));
                const double by = ring * 1.8;
                p.drawRoundedRect(pill.adjusted(-by, -by, by, by), pill.height() / 2 + by, pill.height() / 2 + by);
            }
        }
        PaintSwitch(p, pill, row.on, ColoursOf(l));
        break;
    }
    case Sign::List:
        line.moveTo(centre - 4, middle - 2);
        line.lineTo(centre, middle + 2);
        line.lineTo(centre + 4, middle - 2);
        draw(ink);
        break;
    case Sign::Opens:
        line.moveTo(centre - 2, middle - 4);
        line.lineTo(centre + 2, middle);
        line.lineTo(centre - 2, middle + 4);
        draw(ink);
        break;
    case Sign::Number: {
        const double before = Ease(15, index, ShelfHovered(15, index)), after = Ease(16, index, ShelfHovered(16, index));
        line.moveTo(right - 30, middle - 4);
        line.lineTo(right - 34, middle);
        line.lineTo(right - 30, middle + 4);
        draw(Mix(ink, l.ink, before), 1.6 + 0.6 * before);
        line.clear();
        line.moveTo(right - 18, middle - 4);
        line.lineTo(right - 14, middle);
        line.lineTo(right - 18, middle + 4);
        draw(Mix(ink, l.ink, after), 1.6 + 0.6 * after);
        break;
    }
    case Sign::Typed: {
        // A pencil, its point at the lower left.
        const QPointF tip(centre - 5, middle + 5);
        line.moveTo(tip);
        line.lineTo(tip + QPointF(0.8, -3.2));
        line.lineTo(tip + QPointF(7.4, -9.8));
        line.lineTo(tip + QPointF(9.8, -7.4));
        line.lineTo(tip + QPointF(3.2, -0.8));
        line.closeSubpath();
        line.moveTo(tip + QPointF(5.7, -8.1));
        line.lineTo(tip + QPointF(8.1, -5.7));
        draw(ink, 1.3);
        break;
    }
    case Sign::None:
        break;
    }
    p.restore();
}
