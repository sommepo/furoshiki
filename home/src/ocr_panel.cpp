// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QUrl>
#include <QWheelEvent>
#include "ask_card.h"
#include "library.h"
#include "ocr_engines.h"
#include "ocr_service.h"
#include "ocr_local.h"
#include "ocr_panel.h"
#include "paint_util.h"
#include "panel_paint.h"

namespace Home {
namespace {

// In the sheet's units, as the Saves page's (saves_panel.cpp).
constexpr double ToolbarTall = 30;
constexpr double ChipsTop = 40;   ///< The tabs
constexpr double FiltersTop = 70; ///< The games' filters, or a download running
constexpr double HeadTop = 98;
constexpr double ListTop = 116;
constexpr double RowTall = 30;
constexpr double Bar = 10;
constexpr double TitleLeft = 34;
constexpr double DetailTall = 62; ///< The row in hand's name and two lines of what it is
constexpr double FootPart = 54;

/// Text in at most two lines of `room`, the second cut short where it does not fit.
void PutLines(QPainter& p, const QFont& font, double x, double y, double room, const QString& text, const QColor& colour) {
    const QFontMetricsF metrics(font);
    QString first_line, rest = text;
    for (const QString& word : text.split(QLatin1Char(' '))) {
        const QString tried = first_line.isEmpty() ? word : first_line + QLatin1Char(' ') + word;
        if (metrics.horizontalAdvance(tried) > room && !first_line.isEmpty()) {
            break;
        }
        first_line = tried;
    }
    rest = text.mid(first_line.size()).trimmed();
    Put(p, font, x, y, first_line, colour);
    if (!rest.isEmpty()) {
        Put(p, font, x, y + 18, metrics.elidedText(rest, Qt::ElideRight, room), colour);
    }
}

QString Size(qint64 bytes) {
    if (bytes <= 0) {
        return {};
    }
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    return mb < 10 ? QStringLiteral("%1 MB").arg(mb, 0, 'f', 1) : QStringLiteral("%1 MB").arg(qRound(mb));
}

/// The text areas drawn as the list says them: none drawn is the lower third.
bool LowerThird(const QRectF& area, const QList<Lines::Box>& more) {
    if (!area.isValid()) {
        return more.isEmpty();
    }
    const QRectF third = Lines::LowerThird;
    return more.isEmpty() && std::abs(area.x() - third.x()) < 0.002 && std::abs(area.y() - third.y()) < 0.002 &&
           std::abs(area.width() - third.width()) < 0.002 && std::abs(area.height() - third.height()) < 0.002;
}

QString AreasSaid(const QRectF& area, const QList<Lines::Box>& more) {
    if (LowerThird(area, more)) {
        return QStringLiteral("LOWER THIRD");
    }
    const int count = (area.isValid() ? 1 : 0) + static_cast<int>(more.size());
    const int asked = static_cast<int>(std::count_if(more.begin(), more.end(), [](const Lines::Box& box) { return box.ask; }));
    QString said = count == 1 ? QStringLiteral("1 AREA") : QStringLiteral("%1 AREAS").arg(count);
    if (asked > 0) {
        said += QStringLiteral(" · %1 ON REQUEST").arg(asked);
    }
    return said;
}

/// "http://192.168.1.5:8794" as the list says it: "192.168.1.5:8794".
QString HostOf(const QString& address) {
    QString host = address;
    host.remove(QStringLiteral("https://")).remove(QStringLiteral("http://"));
    return host;
}

} // namespace

OcrPanel::OcrPanel(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
    search = new QLineEdit(this);
    search->setPlaceholderText(QStringLiteral("Search games"));
    search->setClearButtonEnabled(true);
    search->setFrame(false);
    search->installEventFilter(this);
    connect(search, &QLineEdit::textChanged, this, [this] {
        first = 0;
        FilterGames();
        update();
    });
    tool_tick.setInterval(100);
    connect(&tool_tick, &QTimer::timeout, this, [this] { update(); });
}

OcrPanel::~OcrPanel() {
    if (download) {
        download->disconnect(this); // the page that says how it ended is going too
        download->Cancel();
    }
}

void OcrPanel::SetStyle(const DictionaryPanel::Style& style_) {
    style = style_;
    QFont font = style.row;
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(style.row.pixelSize() * style.scale))));
    search->setFont(font);
    search->setStyleSheet(QStringLiteral("QLineEdit { background: %1; color: %2; border: 1px solid %3; padding: 0 %4px; "
                                         "selection-background-color: %5; selection-color: %6; }")
                              .arg(style.raised.alpha() > 0 ? style.raised.name(QColor::HexArgb) : style.ground.name(QColor::HexArgb),
                                   style.ink.name(), style.rule.name(), QString::number(std::lround(8 * style.scale)),
                                   style.accent.name(), style.ground.name()));
    QPalette palette = search->palette();
    palette.setColor(QPalette::PlaceholderText, style.muted);
    search->setPalette(palette);
    PlaceSearch();
    update();
}

void OcrPanel::SetActive(bool on) {
    if (active != on) {
        active = on;
        update();
    }
}

double OcrPanel::Width() const {
    return width() / std::max(0.01, style.scale);
}

double OcrPanel::Height() const {
    return height() / std::max(0.01, style.scale);
}

void OcrPanel::resizeEvent(QResizeEvent*) {
    PlaceSearch();
}

void OcrPanel::PlaceSearch() {
    search->setGeometry(QRectF(0, 0, 300 * style.scale, ToolbarTall * style.scale).toRect());
    search->setVisible(tab == Games);
}

QPointF OcrPanel::Sheet(const QPointF& at) const {
    return at / std::max(0.01, style.scale);
}

void OcrPanel::Play(int which) const {
    if (sound) {
        sound(which);
    }
}

void OcrPanel::Reload() {
    sources = Lines::Load(SharedFolder());
    covers.clear();
    games.clear();
    for (const Lines::CoreGame& game : sources.games) {
        GameRow row;
        row.id = game.id;
        row.title = name_of ? name_of(game.id, game.title) : game.title;
        row.console = game.console;
        row.area = game.area;
        row.more = game.more;
        row.on = game.on;
        games.append(row);
    }
    for (const Lines::Title& title : sources.titles) {
        if (title.by != QStringLiteral("ocr")) {
            continue;
        }
        GameRow row;
        row.id = title.id;
        row.title = name_of ? name_of(title.id, title.title) : title.title;
        row.console = Lines::ConsoleOf(title);
        row.window = true;
        row.window_title = title.window;
        row.area = title.area;
        row.more = title.more;
        games.append(row);
    }
    std::stable_sort(games.begin(), games.end(), [](const GameRow& a, const GameRow& b) { return a.title.localeAwareCompare(b.title) < 0; });

    const QList<OcrEngines::Engine> engines = OcrEngines::List();
    auto read = [&engines](const QString& id) {
        Downloadable one;
        const OcrEngines::Engine* listed = OcrEngines::Find(engines, id);
        one.listed = listed != nullptr;
        one.size = listed != nullptr ? listed->Size() : 0;
        one.installed = OcrEngines::Installed(id);
        one.version = OcrEngines::InstalledVersion(id);
        return one;
    };
    builtin = read(OcrEngines::MeikiOcr);
    vocr = read(OcrEngines::Vocr);
    screen_ai = read(OcrEngines::ScreenAi);
    one_ocr_installed = OcrEngines::Installed(OcrEngines::OneOcr);
    engine_at = std::clamp(engine_at, 0, std::max(0, static_cast<int>(EnginesShown().size()) - 1));
    tools.clear();
    const QStringList there = Hooks::Downloaded(SharedFolder());
    for (const QString& key : {QStringLiteral("luna"), QStringLiteral("textractor"), QStringLiteral("scripts"), QStringLiteral("frida")}) {
        const bool have = there.contains(key);
        if (!have && !Hooks::CanFetch(key)) {
            continue;
        }
        const Hooks::Kit kit = Hooks::KitOf(key);
        tools.append({key, kit.plain, kit.does + QStringLiteral(". ") + kit.name + QStringLiteral(", by ") + kit.whose + u'.',
                      have ? QStringLiteral("DOWNLOADED · %1").arg(kit.size) : QStringLiteral("NOT DOWNLOADED"), have});
    }
    tool_at = std::clamp(tool_at, 0, std::max(0, static_cast<int>(tools.size()) - 1));
    FilterGames();
    update();
}

void OcrPanel::FilterGames() {
    shown.clear();
    const QString wanted = search->text().trimmed();
    for (int i = 0; i < games.size(); ++i) {
        const GameRow& row = games[i];
        if ((filter == CoreGames && row.window) || (filter == WindowGames && !row.window) || (filter == Off && (row.window || row.on))) {
            continue;
        }
        if (!wanted.isEmpty()) {
            const QString said = row.title + QLatin1Char(' ') + row.id + QLatin1Char(' ') + row.window_title + QLatin1Char(' ') +
                                 (system_of ? system_of(row.console) : row.console);
            bool every = true;
            for (const QString& word : wanted.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                every = every && said.contains(word, Qt::CaseInsensitive);
            }
            if (!every) {
                continue;
            }
        }
        shown.append(i);
    }
    const bool still = std::any_of(shown.begin(), shown.end(), [this](int i) { return games[i].id == current; });
    if (!still) {
        current = shown.isEmpty() ? QString() : games[shown.first()].id;
    }
    first = std::clamp(first, 0, std::max(0, static_cast<int>(shown.size()) - ListRows()));
}

QList<OcrPanel::Engine> OcrPanel::EnginesShown() const {
    QList<Engine> out;
    if (builtin.listed || builtin.installed) {
        out.append(BuiltIn);
    }
    if (vocr.listed || vocr.installed) {
        out.append(Vocr);
    }
    if (screen_ai.listed || screen_ai.installed) {
        out.append(ScreenAi);
    }
    if (OcrEngines::Offered(OcrEngines::OneOcr) || sources.ocr.builtin_engine == Lines::BuiltInOneOcr) {
        out.append(OneOcr);
    }
    out.append(Lens);
#ifdef HOME_PUBLIC
    // A published build offers no OCR service; one chosen before is still shown.
    if (OcrWhere(sources.ocr) == Lines::OcrOnService) {
        out.append(Service);
    }
#else
    out.append(Service);
#endif
    return out;
}

const OcrPanel::GameRow* OcrPanel::Current() const {
    for (const GameRow& row : games) {
        if (row.id == current) {
            return &row;
        }
    }
    return nullptr;
}

double OcrPanel::FootTall() const {
    return FootPart + DetailTall;
}

int OcrPanel::ListRows() const {
    return std::max(1, static_cast<int>((Height() - FootTall() - ListTop) / RowTall));
}

int OcrPanel::Rows() const {
    return static_cast<int>(tab == Games ? shown.size() : tab == Engines ? EnginesShown().size() : tools.size());
}

int OcrPanel::RowAt(double y) const {
    if (y < ListTop) {
        return -1;
    }
    const int row = (tab == Games ? first : 0) + static_cast<int>((y - ListTop) / RowTall);
    const int count = Rows();
    return row < count && row < (tab == Games ? first : 0) + ListRows() ? row : -1;
}

void OcrPanel::Keep() {
    int at = -1;
    for (int i = 0; i < shown.size(); ++i) {
        at = games[shown[i]].id == current ? i : at;
    }
    if (at >= 0) {
        first = std::clamp(first, at - ListRows() + 1, at);
    }
    first = std::clamp(first, 0, std::max(0, static_cast<int>(shown.size()) - ListRows()));
}

void OcrPanel::SetCurrent(int index) {
    if (shown.isEmpty()) {
        return;
    }
    index = std::clamp(index, 0, static_cast<int>(shown.size()) - 1);
    current = games[shown[index]].id;
    Keep();
    update();
}

void OcrPanel::ChooseTab(int which) {
    which = std::clamp(which, 0, 2);
    if (which != tab) {
        tab = which;
        hover_row = -1;
        hover_hit = -1;
        if (tab != Games && search->hasFocus() && parentWidget() != nullptr) {
            parentWidget()->setFocus();
        }
    }
    PlaceSearch();
    update();
}

void OcrPanel::Search(const QString& text) {
    ChooseTab(Games);
    search->setText(text);
}

bool OcrPanel::Save(const Lines::Sources& changed_sources, bool titles) {
    if (!Lines::Save(SharedFolder(), changed_sources)) {
        Play(3);
        if (say) {
            say(QStringLiteral("Couldn't save the change. Check that Furoshiki's data folder can be written"));
        }
        return false;
    }
    Reload();
    if (changed) {
        changed(titles);
    }
    return true;
}

// The games.

QList<OcrPanel::Do> OcrPanel::GameDoes(const GameRow& row) {
    QList<Do> out;
    const QString id = row.id;
    if (!row.window) {
        out.append({row.on ? QStringLiteral("Turn off") : QStringLiteral("Turn on"), false, true, [this, id, on = row.on] { SetOn(id, !on); }});
    }
    out.append({QStringLiteral("Clear text areas"), false, !LowerThird(row.area, row.more), [this, id] { ClearAreas(id); }});
    out.append({QStringLiteral("Remove from OCR…"), false, true, [this, id] { QTimer::singleShot(0, this, [this, id] { AskRemove(id); }); }});
    return out;
}

void OcrPanel::GameActions() {
    const GameRow* row = Current();
    if (row == nullptr || !ask) {
        Play(3);
        return;
    }
    QStringList said;
    QList<std::function<void()>> does;
    for (const Do& one : GameDoes(*row)) {
        if (one.enabled) {
            said.append(one.label);
            does.append(one.act);
        }
    }
    Play(1);
    ask(row->title.toUpper(), said, -1,
        [does](int index) {
            if (index >= 0 && index < does.size()) {
                does[index]();
            }
        },
        {});
}

void OcrPanel::SetOn(const QString& id, bool on) {
    Lines::Sources now = Lines::Load(SharedFolder());
    for (Lines::CoreGame& game : now.games) {
        if (game.id == id) {
            game.on = on;
            if (Save(now, false)) {
                Play(1);
                if (say) {
                    say(on ? QStringLiteral("OCR enabled for %1").arg(name_of ? name_of(id, game.title) : game.title)
                           : QStringLiteral("OCR disabled for %1").arg(name_of ? name_of(id, game.title) : game.title));
                }
            }
            return;
        }
    }
    Play(3);
}

void OcrPanel::ClearAreas(const QString& id) {
    Lines::Sources now = Lines::Load(SharedFolder());
    QString title;
    for (Lines::CoreGame& game : now.games) {
        if (game.id == id) {
            game.area = QRectF();
            game.more.clear();
            title = game.title;
        }
    }
    for (Lines::Title& window : now.titles) {
        if (window.id == id && window.by == QStringLiteral("ocr")) {
            // A window always has an area: back to the same lower third a core's game reads.
            window.area = Lines::LowerThird;
            window.more.clear();
            title = window.title;
        }
    }
    if (title.isEmpty()) {
        Play(3);
        return;
    }
    if (Save(now, false)) {
        Play(1);
        if (say) {
            say(QStringLiteral("Reset text area for %1 to the lower third").arg(name_of ? name_of(id, title) : title));
        }
    }
}

void OcrPanel::AskRemove(const QString& id) {
    const GameRow* row = nullptr;
    for (const GameRow& one : games) {
        row = one.id == id ? &one : row;
    }
    if (row == nullptr) {
        Play(3);
        return;
    }
    Play(1);
    const bool window = row->window;
    const QString name = row->title;
    AskCard::Question question;
    question.careful = true;
    question.title = QStringLiteral("Remove %1 from OCR?").arg(QuotedName(name));
    question.body = window ? QStringLiteral("It will also be removed from the library. Reading statistics will be kept.")
                           : QStringLiteral("Its text areas will be cleared. The game will stay in the library.");
    question.accept = QStringLiteral("Remove");
    question.page = this;
    AskCard::Open(parentWidget(), question, [this, id, window, name](const QString&) {
        Lines::Sources now = Lines::Load(SharedFolder());
        const bool gone = window ? Lines::Remove(now, id) : Lines::RemoveGame(now, id);
        if (!gone) {
            Play(3);
            return;
        }
        if (Save(now, window) && say) {
            say(QStringLiteral("Removed %1 from OCR").arg(name));
        }
    });
}

void OcrPanel::SetAuto(bool on) {
    Lines::Sources now = Lines::Load(SharedFolder());
    now.ocr.auto_games = on;
    if (Save(now, false)) {
        Play(1);
    }
}

// The engines.

QString OcrPanel::IdOf(Engine engine) {
    switch (engine) {
    case BuiltIn:
        return OcrEngines::MeikiOcr;
    case Vocr:
        return OcrEngines::Vocr;
    case ScreenAi:
        return OcrEngines::ScreenAi;
    case OneOcr:
        return OcrEngines::OneOcr;
    case Lens:
        return OcrEngines::GoogleLens;
    case Service:
        break;
    }
    return {};
}

bool OcrPanel::InUse(Engine engine) const {
    const QString where = OcrWhere(sources.ocr);
    if (engine == Service) {
        return where == Lines::OcrOnService;
    }
    return where == Lines::OcrBuiltIn && OcrEngines::Chosen(sources.ocr.builtin_engine) == IdOf(engine);
}

bool OcrPanel::Ready(Engine engine) const {
    switch (engine) {
    case BuiltIn:
        return builtin.installed;
    case Vocr:
        return vocr.installed;
    case ScreenAi:
        return screen_ai.installed;
    case OneOcr:
        return one_ocr_installed;
    case Lens:
        return true;
    case Service:
        return !ServiceAddress().isEmpty();
    }
    return false;
}

QString OcrPanel::EngineName(Engine engine) const {
    switch (engine) {
    case BuiltIn:
        return QStringLiteral("meikiocr");
    case Vocr:
        return QStringLiteral("VOCR6");
    case ScreenAi:
        return QStringLiteral("Screen AI");
    case OneOcr:
        return QStringLiteral("OneOCR");
    case Lens:
        return QStringLiteral("Google Lens");
    case Service:
        return QStringLiteral("OCR service");
    }
    return {};
}

QString OcrPanel::ServiceAddress() const {
    return !sources.ocr.service_address.isEmpty() ? sources.ocr.service_address : KnownOcrService();
}

QString OcrPanel::EngineState(Engine engine) const {
    const QString id = IdOf(engine);
    if (!id.isEmpty() && download_id == id) {
        return download_total > 0 ? QStringLiteral("DOWNLOADING · %1%").arg(qRound(100.0 * download_done / download_total))
                                  : QStringLiteral("DOWNLOADING");
    }
    auto downloaded = [](const Downloadable& one) {
        return one.size > 0 ? QStringLiteral("DOWNLOADED · %1").arg(Size(one.size)) : QStringLiteral("DOWNLOADED");
    };
    switch (engine) {
    case BuiltIn:
        return builtin.installed ? downloaded(builtin) : QStringLiteral("NOT DOWNLOADED");
    case Vocr:
        return vocr.installed ? downloaded(vocr) : QStringLiteral("NOT DOWNLOADED");
    case ScreenAi:
        return screen_ai.installed ? downloaded(screen_ai) : QStringLiteral("NOT DOWNLOADED");
    case OneOcr:
        if (!OcrEngines::Offered(OcrEngines::OneOcr)) {
            return QStringLiteral("WINDOWS ONLY");
        }
        return one_ocr_installed ? QStringLiteral("SET UP") : QStringLiteral("NOT SET UP");
    case Lens:
        return QStringLiteral("ONLINE");
    case Service:
        return ServiceAddress().isEmpty() ? QStringLiteral("NOT SET UP") : QStringLiteral("SET UP");
    }
    return {};
}

QList<OcrPanel::Do> OcrPanel::EngineDoes(Engine engine) {
    QList<Do> out;
    const bool here = InUse(engine);
    if (engine == BuiltIn || engine == Vocr || engine == ScreenAi) {
        if (download) {
            out.append({QStringLiteral("Cancel"), false, true, [this] { CancelDownload(); }});
            return out;
        }
        const Downloadable& own = engine == Vocr ? vocr : engine == ScreenAi ? screen_ai : builtin;
        if (!Ready(engine) && own.listed) {
            const QString size = Size(own.size);
            const QString id = IdOf(engine);
            out.append({size.isEmpty() ? QStringLiteral("Download") : QStringLiteral("Download · %1").arg(size), true, true,
                        [this, id] { Download(id); }});
        }
        if (own.installed) {
            out.append({QStringLiteral("Remove…"), false, true, [this, engine] { QTimer::singleShot(0, this, [this, engine] { AskRemoveEngine(engine); }); }});
        }
        if (!here) {
            out.append({QStringLiteral("Use"), Ready(engine), true, [this, engine] { Use(engine); }});
        }
        return out;
    }
    if (engine == OneOcr) {
        if (OcrEngines::Offered(OcrEngines::OneOcr)) {
            out.append({one_ocr_installed ? QStringLiteral("Copy again") : QStringLiteral("Set up"), !one_ocr_installed, true, [this] { CopyOneOcr(); }});
        }
        if (one_ocr_installed) {
            out.append({QStringLiteral("Remove…"), false, true, [this] { QTimer::singleShot(0, this, [this] { AskRemoveEngine(OneOcr); }); }});
        }
        if (!here) {
            out.append({QStringLiteral("Use"), one_ocr_installed, true, [this] { Use(OneOcr); }});
        }
        return out;
    }
    if (engine == Lens) {
        if (!here) {
            out.append({QStringLiteral("Use"), true, true, [this] { Use(Lens); }});
        }
        return out;
    }
    if (!here) {
        out.append({QStringLiteral("Use"), true, true, [this, engine] { Use(engine); }});
    }
    out.append({QStringLiteral("Engine…"), false, true, [this] { QTimer::singleShot(0, this, [this] { ChooseServiceEngine(); }); }});
    out.append({QStringLiteral("Address…"), false, static_cast<bool>(open_settings), [this] {
                    Play(1);
                    open_settings(2);
                }});
    return out;
}

void OcrPanel::EngineActions() {
    const QList<Engine> engines = EnginesShown();
    if (engine_at < 0 || engine_at >= engines.size() || !ask) {
        Play(3);
        return;
    }
    QStringList said;
    QList<std::function<void()>> does;
    for (const Do& one : EngineDoes(engines[engine_at])) {
        if (one.enabled) {
            said.append(one.label);
            does.append(one.act);
        }
    }
    if (said.isEmpty()) {
        Play(3);
        return;
    }
    Play(1);
    ask(EngineName(engines[engine_at]).toUpper(), said, -1,
        [does](int index) {
            if (index >= 0 && index < does.size()) {
                does[index]();
            }
        },
        {});
}

void OcrPanel::Use(Engine engine) {
    Lines::Sources now = Lines::Load(SharedFolder());
    bool settings = false;
    if (engine == Service) {
        now.ocr.where = Lines::OcrOnService;
        settings = now.ocr.service_address.isEmpty() && KnownOcrService().isEmpty();
    } else {
        now.ocr.where = Lines::OcrBuiltIn;
        now.ocr.builtin_engine = IdOf(engine);
        LocalOcr::UseReader(now.ocr.builtin_engine);
    }
    if (!Save(now, false)) {
        return;
    }
    Play(1);
    const QString name = EngineName(engine);
    if ((engine == BuiltIn || engine == Vocr || engine == ScreenAi) && !Ready(engine)) {
        Download(IdOf(engine));
        if (say) {
            say(QStringLiteral("OCR will use %1 once downloaded").arg(name));
        }
    } else if (engine == OneOcr && !one_ocr_installed) {
        CopyOneOcr();
    } else if (say) {
        say(engine == Lens      ? QStringLiteral("OCR set to Google Lens (sends text areas to Google)")
            : engine == Service ? QStringLiteral("OCR set to remote OCR service")
                                : QStringLiteral("OCR set to %1").arg(name));
    }
    if (settings && open_settings) {
        open_settings(2);
    }
}

void OcrPanel::CopyOneOcr() {
    QString error;
    const bool ok = OcrEngines::CopyOneOcr(&error);
    LocalOcr::Reset();
    Reload();
    Play(ok ? 1 : 3);
    if (say) {
        say(ok ? QStringLiteral("OneOCR is set up") : error);
    }
    if (changed) {
        changed(false);
    }
}

void OcrPanel::Download(const QString& id) {
    if (download) {
        return;
    }
    const QList<OcrEngines::Engine> engines = OcrEngines::List();
    const OcrEngines::Engine* engine = OcrEngines::Find(engines, id);
    const QString name = engine != nullptr ? engine->name : id;
    if (engine == nullptr) {
        Play(3);
        download_next.clear();
        if (say) {
            say(QStringLiteral("%1 can't be downloaded for this computer").arg(name));
        }
        return;
    }
    // An engine that reads with another comes after it.
    if (!engine->needs.isEmpty() && !OcrEngines::Installed(engine->needs)) {
        if (!download_next.contains(id)) {
            download_next.prepend(id);
        }
        Download(engine->needs);
        return;
    }
    download_next.removeAll(id);
    Play(1);
    download_done = 0;
    download_total = engine->Size();
    download_id = id;
    auto* made = new OcrEngines::Download(*engine, this);
    download = made;
    connect(made, &OcrEngines::Download::Progress, this, [this](qint64 done, qint64 total) {
        download_done = done;
        download_total = total;
        update();
    });
    connect(made, &OcrEngines::Download::Finished, this, [this, made, name](bool ok, const QString& error) {
        made->deleteLater();
        download = nullptr;
        download_id.clear();
        LocalOcr::Reset();
        Reload();
        if (ok && !download_next.isEmpty()) {
            Download(download_next.takeFirst());
            return;
        }
        download_next.clear();
        if (say) {
            say(ok ? QStringLiteral("%1 downloaded").arg(name)
                   : !error.isEmpty() ? error
                                      : QStringLiteral("Cancelled"));
        }
        if (changed) {
            changed(false);
        }
    });
    made->Start();
    update();
}

void OcrPanel::CancelDownload() {
    if (download) {
        Play(2);
        download_next.clear();
        download->Cancel();
        update();
    }
}

void OcrPanel::AskRemoveEngine(Engine engine) {
    const bool there = engine == Vocr ? vocr.installed : engine == ScreenAi ? screen_ai.installed : engine == OneOcr ? one_ocr_installed
                                                                           : engine == BuiltIn ? builtin.installed : false;
    if (!there || download) {
        Play(3);
        return;
    }
    Play(1);
    const QString name = EngineName(engine);
    const QString id = IdOf(engine);
    QString note;
    if (engine == BuiltIn && InUse(BuiltIn) && vocr.installed && sources.ocr.builtin_engine.isEmpty()) {
        note = QStringLiteral("Furoshiki will use VOCR6 until meikiocr is downloaded again.");
    } else if (InUse(engine)) {
        note = engine == OneOcr ? QStringLiteral("OCR will stop working until OneOCR is set up again.") : QStringLiteral("OCR will stop working until it is downloaded again.");
    }
    AskCard::Question question;
    question.careful = true;
    question.title = QStringLiteral("Remove %1?").arg(name);
    question.body = note;
    question.accept = QStringLiteral("Remove");
    question.page = this;
    AskCard::Open(parentWidget(), question, [this, id, name](const QString&) {
        QString error;
        const bool removed = OcrEngines::Remove(id, &error);
        LocalOcr::Reset();
        Reload();
        if (say) {
            say(removed ? QStringLiteral("Removed %1").arg(name) : error);
        }
        if (changed) {
            changed(false);
        }
    });
}

void OcrPanel::ChooseServiceEngine() {
    if (!ask) {
        return;
    }
    const QStringList engines = QStringList{QString()} + Lines::OcrEngines;
    QStringList said;
    for (const QString& engine : engines) {
        said.append(engine == QStringLiteral("glens") ? QStringLiteral("Google Lens · sends each text area to Google")
                                                       : Lines::OcrEngineName(engine));
    }
    Play(1);
    ask(QStringLiteral("ENGINE"), said, static_cast<int>(engines.indexOf(sources.ocr.engine)),
        [this, engines](int index) {
            if (index < 0 || index >= engines.size()) {
                return;
            }
            Lines::Sources now = Lines::Load(SharedFolder());
            now.ocr.engine = engines[index];
            if (Save(now, false) && say) {
                say(now.ocr.engine == QStringLiteral("glens") ? QStringLiteral("OCR set to Google Lens (sends text areas to Google)")
                                                              : QStringLiteral("OCR set to %1").arg(Lines::OcrEngineName(now.ocr.engine)));
            }
        },
        {});
}

// Keys and the mouse.

bool OcrPanel::Key(int key) {
    switch (key) {
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        ChooseTab((tab + (key == Qt::Key_Tab ? 1 : 2)) % 3);
        Play(0);
        return true;
    case Qt::Key_1:
    case Qt::Key_2:
    case Qt::Key_3:
        ChooseTab(key - Qt::Key_1);
        Play(0);
        return true;
    default:
        break;
    }
    if (tab == TextHooks) {
        switch (key) {
        case Qt::Key_Up:
        case Qt::Key_Down: {
            const int to = std::clamp(tool_at + (key == Qt::Key_Up ? -1 : 1), 0, std::max(0, Rows() - 1));
            if (to != tool_at) {
                tool_at = to;
                Play(0);
                update();
            }
            return true;
        }
        case Qt::Key_Return:
        case Qt::Key_Enter:
            ToolActions();
            return true;
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            if (tool_at < tools.size()) {
                AskRemoveTool(tools[tool_at]);
            }
            return true;
        default:
            return false;
        }
    }
    if (tab == Engines) {
        const int count = static_cast<int>(EnginesShown().size());
        switch (key) {
        case Qt::Key_Up:
        case Qt::Key_Down: {
            const int to = std::clamp(engine_at + (key == Qt::Key_Up ? -1 : 1), 0, count - 1);
            if (to != engine_at) {
                engine_at = to;
                Play(0);
                update();
            }
            return true;
        }
        case Qt::Key_Return:
        case Qt::Key_Enter:
            EngineActions();
            return true;
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            if (const Engine engine = EnginesShown().value(engine_at, Lens); engine != Lens && engine != Service) {
                AskRemoveEngine(engine);
            } else {
                Play(3);
            }
            return true;
        case Qt::Key_Escape:
            if (download) {
                CancelDownload();
                return true;
            }
            return false;
        default:
            return false;
        }
    }
    int at = -1;
    for (int i = 0; i < shown.size(); ++i) {
        at = games[shown[i]].id == current ? i : at;
    }
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down:
        if ((key == Qt::Key_Up && at <= 0) || (key == Qt::Key_Down && at >= shown.size() - 1)) {
            return true;
        }
        SetCurrent(at + (key == Qt::Key_Up ? -1 : 1));
        Play(0);
        return true;
    case Qt::Key_Home:
    case Qt::Key_End:
        if (!shown.isEmpty()) {
            SetCurrent(key == Qt::Key_Home ? 0 : static_cast<int>(shown.size()) - 1);
            Play(0);
        }
        return true;
    case Qt::Key_Space:
        if (const GameRow* row = Current(); row != nullptr && !row->window) {
            SetOn(row->id, !row->on);
        } else {
            Play(3);
        }
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        GameActions();
        return true;
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        if (!current.isEmpty()) {
            AskRemove(current);
        }
        return true;
    case Qt::Key_Slash:
    case Qt::Key_F:
        search->setFocus();
        search->selectAll();
        Play(1);
        return true;
    default:
        return false;
    }
}

QList<QPair<QString, int>> OcrPanel::KeyHints() const {
    if (tab == TextHooks) {
        return {{QStringLiteral("↑"), Qt::Key_Up},
                {QStringLiteral("↓ ROW"), Qt::Key_Down},
                {QStringLiteral("TAB GAMES"), Qt::Key_Tab},
                {QStringLiteral("ENTER ACTIONS"), Qt::Key_Return},
                {QStringLiteral("ESC SECTIONS"), Qt::Key_Escape}};
    }
    if (tab == Engines) {
        return {{QStringLiteral("↑"), Qt::Key_Up},
                {QStringLiteral("↓ ROW"), Qt::Key_Down},
                {QStringLiteral("TAB TEXT HOOKS"), Qt::Key_Tab},
                {QStringLiteral("ENTER ACTIONS"), Qt::Key_Return},
                {download ? QStringLiteral("ESC CANCEL") : QStringLiteral("ESC SECTIONS"), Qt::Key_Escape}};
    }
    return {{QStringLiteral("↑"), Qt::Key_Up},
            {QStringLiteral("↓ ROW"), Qt::Key_Down},
            {QStringLiteral("TAB ENGINES"), Qt::Key_Tab},
            {QStringLiteral("SPACE ON/OFF"), Qt::Key_Space},
            {QStringLiteral("ENTER ACTIONS"), Qt::Key_Return},
            {QStringLiteral("/ SEARCH"), Qt::Key_Slash},
            {QStringLiteral("ESC SECTIONS"), Qt::Key_Escape}};
}

void OcrPanel::ClickAt(const QPointF& sheet) {
    const QPointF at = sheet * style.scale;
    QMouseEvent press(QEvent::MouseButtonPress, at, mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    mousePressEvent(&press);
}

bool OcrPanel::eventFilter(QObject* watched, QEvent* event) {
    if (watched == search && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            if (!search->text().isEmpty()) {
                search->clear();
            } else {
                parentWidget()->setFocus();
            }
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter || key->key() == Qt::Key_Down || key->key() == Qt::Key_Tab) {
            parentWidget()->setFocus();
            if (entered) {
                entered();
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

QPixmap OcrPanel::CoverOf(const QString& id) const {
    auto found = covers.constFind(id);
    if (found == covers.constEnd()) {
        found = covers.insert(id, cover ? cover(id) : QPixmap());
    }
    return *found;
}

// Drawing.

void OcrPanel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.scale(style.scale, style.scale);
    const double W = Width(), H = Height();
    const double right = W - Bar;
    hits.clear();
    const auto button = [&](double x_right, double y, const QString& text, bool strong, bool enabled, std::function<void()> act) {
        const double wide = QFontMetricsF(style.mono).horizontalAdvance(text) + 20;
        const QRectF box(x_right - wide, y, wide, 24);
        const bool over = enabled && hover_hit == hits.size();
        if (strong && enabled) {
            p.fillRect(box, over ? style.ink : style.accent);
        } else {
            p.setPen(QPen(enabled ? (over ? style.ink : style.rule) : Faded(style.rule, 0.5), 1));
            p.setBrush(over ? QBrush(Faded(style.ink, 0.08)) : QBrush(Qt::NoBrush));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        Put(p, style.mono, box.center().x(), y + 16, text, strong && enabled ? (over ? style.ground : OnAccent(style)) : enabled ? style.ink : Faded(style.muted, 0.6), 2);
        hits.append({box, enabled ? std::move(act) : std::function<void()>()});
        return box.left();
    };
    const auto chip = [&](double x, double y, const QString& text, bool on, std::function<void()> act) {
        const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(text);
        const bool over = hover_hit == hits.size();
        Put(p, style.mono_small, x, y, text, on || over ? style.ink : style.muted);
        if (on) {
            p.fillRect(QRectF(x, y + 5, wide, 2), style.accent);
        }
        hits.append({QRectF(x - 6, y - 14, wide + 12, 24), std::move(act)});
        return wide + 16;
    };
    // The toolbar: on the Games tab, whether a game with no game script is read by OCR.
    if (tab == Games) {
        const QString said = QStringLiteral("AUTO-OCR UNSCRIPTED GAMES");
        const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(said);
        const bool over = hover_hit == hits.size();
        const QRectF pill(right - SwitchWide, 15 - SwitchTall / 2, SwitchWide, SwitchTall);
        PaintSwitch(p, pill, sources.ocr.auto_games, style);
        Put(p, style.mono_small, pill.left() - 8, 19, said, over || sources.ocr.auto_games ? style.ink : style.muted, 1);
        hits.append({QRectF(pill.left() - wide - 14, 2, wide + SwitchWide + 18, 26), [this] { SetAuto(!sources.ocr.auto_games); }});
    }

    // The tabs, a strip of boxes as the Saves page's.
    {
        double cx = 0;
        const auto segment = [&](const QString& text, bool on, std::function<void()> act) {
            const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(text) + 16;
            const QRectF box(cx, ChipsTop, wide, 22);
            const bool over = hover_hit == hits.size();
            if (on) {
                p.fillRect(box, style.ink);
            } else if (over) {
                p.fillRect(box, Faded(style.ink, 0.08));
            }
            p.setPen(QPen(style.rule, 1));
            p.setBrush(QBrush(Qt::NoBrush));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
            Put(p, style.mono_small, box.center().x(), ChipsTop + 15, text, on ? style.ground : over ? style.ink : style.muted, 2);
            hits.append({box, std::move(act)});
            cx += wide - 1;
        };
        segment(QStringLiteral("GAMES %1").arg(games.size()), tab == Games, [this] { ChooseTab(Games); Play(0); });
        segment(QStringLiteral("ENGINES"), tab == Engines, [this] { ChooseTab(Engines); Play(0); });
        segment(QStringLiteral("TEXT HOOKS"), tab == TextHooks, [this] { ChooseTab(TextHooks); Play(0); });
    }

    if (tab == Games) {
        PaintGames(p, button, chip);
    } else if (tab == TextHooks) {
        PaintTools(p, button);
    } else {
        PaintEngines(p, button);
    }
}

void OcrPanel::PaintGames(QPainter& p, const Button& button, const Chip& chip) {
    const double W = Width(), H = Height();
    const double right = W - Bar;
    int cores = 0, windows = 0, off = 0;
    for (const GameRow& row : games) {
        cores += row.window ? 0 : 1;
        windows += row.window ? 1 : 0;
        off += !row.window && !row.on ? 1 : 0;
    }
    {
        const auto set = [this](Filter to) {
            return [this, to] {
                filter = to;
                first = 0;
                FilterGames();
                Play(0);
                update();
            };
        };
        double sx = 0;
        sx += chip(sx, FiltersTop + 12, QStringLiteral("ALL %1").arg(games.size()), filter == AllGames, set(AllGames));
        sx += chip(sx, FiltersTop + 12, QStringLiteral("EMULATED %1").arg(cores), filter == CoreGames, set(CoreGames));
        sx += chip(sx, FiltersTop + 12, QStringLiteral("WINDOWS %1").arg(windows), filter == WindowGames, set(WindowGames));
        if (off > 0 || filter == Off) {
            chip(sx, FiltersTop + 12, QStringLiteral("OFF %1").arg(off), filter == Off, set(Off));
        }
    }

    const double ocr_right = right, area_left = right - 260, from_left = right - 340, system_left = right - 410;
    Put(p, style.head, TitleLeft, HeadTop + 13, QStringLiteral("GAME"), style.muted);
    Put(p, style.head, system_left, HeadTop + 13, QStringLiteral("SYSTEM"), style.muted);
    Put(p, style.head, from_left, HeadTop + 13, QStringLiteral("SOURCE"), style.muted);
    Put(p, style.head, area_left, HeadTop + 13, QStringLiteral("TEXT AREA"), style.muted);
    Put(p, style.head, ocr_right, HeadTop + 13, QStringLiteral("OCR"), style.muted, 1);
    p.fillRect(QRectF(0, ListTop - 1, right, 1), style.rule);

    const int rows = ListRows();
    p.save();
    p.setClipRect(QRectF(0, ListTop, W, rows * RowTall));
    for (int i = first; i < std::min<int>(shown.size(), first + rows); ++i) {
        const GameRow& row = games[shown[i]];
        const double top = ListTop + (i - first) * RowTall, base = top + 19;
        const bool here = row.id == current;
        if (i == hover_row) {
            p.fillRect(QRectF(0, top, right, RowTall - 1), Faded(style.ink, 0.05));
        }
        if (here) {
            PaintRowBar(p, top, RowTall - 1, active, style);
        }
        // The front of its box, small, where the library has one.
        const QRectF thumb(9, top + 3, 18, RowTall - 7);
        if (const QPixmap picture = CoverOf(row.id); !picture.isNull()) {
            const QSizeF fitted = QSizeF(picture.size()).scaled(thumb.size(), Qt::KeepAspectRatio);
            p.drawPixmap(QRectF(thumb.center().x() - fitted.width() / 2, thumb.center().y() - fitted.height() / 2, fitted.width(), fitted.height()),
                         picture, QRectF(picture.rect()));
        } else {
            p.fillRect(thumb, style.raised.alpha() > 0 ? style.raised : Faded(style.ink, 0.06));
        }
        const bool dim = !row.window && !row.on;
        Put(p, style.row, TitleLeft, base, Fit(row.title, style.row, system_left - TitleLeft - 14), dim ? Faded(style.ink, 0.55) : style.ink);
        Put(p, style.mono_small, system_left, base, Fit(system_of ? system_of(row.console) : row.console.toUpper(), style.mono_small, from_left - system_left - 8),
            style.ink);
        Put(p, style.mono_small, from_left, base, row.window ? QStringLiteral("WINDOW") : QStringLiteral("EMULATOR"), style.muted);
        const bool lower = LowerThird(row.area, row.more);
        Put(p, style.mono_small, area_left, base, AreasSaid(row.area, row.more), lower ? style.muted : style.ink);
        if (!row.window) {
            // The game's switch: a click flips it.
            const QRectF pill(ocr_right - SwitchWide, top + (RowTall - 1 - SwitchTall) / 2, SwitchWide, SwitchTall);
            PaintSwitch(p, pill, row.on, style);
            hits.append({QRectF(pill.left() - 10, top, SwitchWide + 14, RowTall - 1), [this, id = row.id, on = row.on] {
                             current = id;
                             SetOn(id, !on);
                         }});
        }
        p.fillRect(QRectF(0, top + RowTall - 1, right, 1), Faded(style.rule, 0.45));
    }
    p.restore();
    if (shown.isEmpty()) {
        const QString none = games.isEmpty() ? QStringLiteral("No games use OCR yet") : QStringLiteral("No matching games");
        Put(p, style.row, TitleLeft, ListTop + 30, none, style.muted);
        if (games.isEmpty() && sources.ocr.auto_games) {
            Put(p, style.row, TitleLeft, ListTop + 54, QStringLiteral("Unscripted games automatically use OCR on the lower third of the screen."),
                style.muted);
        }
    }
    if (shown.size() > rows) {
        const QRectF track(W - 3, ListTop, 2, rows * RowTall);
        p.fillRect(track, Faded(style.rule, 0.6));
        p.fillRect(QRectF(track.left() - 0.5, track.top() + track.height() * first / shown.size(), 3, track.height() * rows / shown.size()),
                   style.muted);
    }

    // The game in hand: where its text is read from.
    const double detail = H - FootTall() + 6;
    const double foot = H - FootPart + 10;
    p.fillRect(QRectF(0, detail - 6, right, 1), style.rule);
    const GameRow* row = Current();
    if (row != nullptr) {
        Put(p, style.row, 0, detail + 14, Fit(row->title, style.row, right), style.ink);
        QString line = row->window ? QStringLiteral("Window: “%1”. ").arg(row->window_title) : QString();
        if (!row->window && !row->on) {
            line += QStringLiteral("OCR is off for this game. ");
        }
        if (!row->area.isValid()) {
            line += QStringLiteral("Using the lower third of the screen. Use Game menu › Reading › Set OCR text area while playing to draw a custom area.");
        } else if (LowerThird(row->area, row->more)) {
            line += QStringLiteral("Using the lower third of the screen.");
        } else {
            line += QStringLiteral("Use Game menu › Reading › Set OCR text area while playing to edit text areas.");
        }
        PutLines(p, style.row, 0, detail + 32, right, line, style.muted);
    }

    // The foot: what is done to the game in hand, and the counts.
    p.fillRect(QRectF(0, foot - 6, right, 1), Faded(style.rule, 0.55));
    QString counts = QStringLiteral("%1 GAMES").arg(games.size());
    if (off > 0) {
        counts += QStringLiteral(" · %1 OFF").arg(off);
    }
    counts += QStringLiteral(" · %1 SHOWN").arg(shown.size());
    Put(p, style.mono_small, right, foot + 36, counts, style.muted, 1);
    double bx = right;
    if (row != nullptr) {
        QList<Do> does = GameDoes(*row);
        for (int i = static_cast<int>(does.size()) - 1; i >= 0; --i) {
            bx = button(bx, foot, does[i].label.toUpper(), does[i].strong, does[i].enabled, does[i].act) - 6;
        }
    }
    // OCR that cannot read yet: said where it matters, under the games it reads.
    QString why;
    if (OcrWhere(sources.ocr) == Lines::OcrBuiltIn && !LocalOcr::Ready(&why, sources.ocr.builtin_engine)) {
        // The engine's own words point at this page; here a click opens its Engines tab.
        const QString id = OcrEngines::Chosen(sources.ocr.builtin_engine);
        const bool offered = OcrEngines::Offered(id);
        const QString name = LocalOcr::EngineName(id);
        const QString missing = id == OcrEngines::OneOcr ? QStringLiteral("%1 isn't set up yet: games can't be read").arg(name)
                                                         : QStringLiteral("%1 isn't downloaded yet: games can't be read").arg(name);
        const QString said = Fit((offered ? missing : why).toUpper(), style.mono_small, bx - 12);
        const bool over = offered && hover_hit == hits.size();
        const double wide = Put(p, style.mono_small, 0, foot + 16, said, over ? style.ink : SmallAccent(style));
        if (offered) {
            hits.append({QRectF(-4, foot, wide + 8, 24), [this] {
                             ChooseTab(Engines);
                             engine_at = 0;
                             Play(1);
                         }});
        }
    }
}

void OcrPanel::PaintEngines(QPainter& p, const Button& button) {
    const double W = Width(), H = Height();
    const double right = W - Bar;

    // A download running: how far, and Cancel.
    if (download) {
        const double head = FiltersTop - 4;
        const QRectF band(0, head, right, 26);
        p.fillRect(band, style.raised.alpha() > 0 ? style.raised : Faded(style.ink, 0.06));
        QString said = QStringLiteral("DOWNLOADING %1").arg(LocalOcr::EngineName(download_id).toUpper());
        if (download_total > 0 && download_done > 0) {
            said += QStringLiteral(" · %1 OF %2").arg(Size(download_done).chopped(3), Size(download_total));
        }
        Put(p, style.mono_small, 10, head + 12, said, style.ink);
        const double bar_right = right - 90;
        p.fillRect(QRectF(10, head + 18, bar_right - 10, 3), Faded(style.ink, 0.16));
        if (download_total > 0) {
            const double part = std::clamp(static_cast<double>(download_done) / static_cast<double>(download_total), 0.0, 1.0);
            p.fillRect(QRectF(10, head + 18, (bar_right - 10) * part, 3), style.accent);
        }
        button(right - 6, head + 1, QStringLiteral("CANCEL"), false, true, [this] { CancelDownload(); });
    }

    const double state_left = right - 220, where_left = right - 420;
    Put(p, style.head, TitleLeft, HeadTop + 13, QStringLiteral("ENGINE"), style.muted);
    Put(p, style.head, where_left, HeadTop + 13, QStringLiteral("RUNS"), style.muted);
    Put(p, style.head, state_left, HeadTop + 13, QStringLiteral("STATUS"), style.muted);
    p.fillRect(QRectF(0, ListTop - 1, right, 1), style.rule);

    const QList<Engine> engines = EnginesShown();
    engine_at = std::clamp(engine_at, 0, std::max(0, static_cast<int>(engines.size()) - 1));
    for (int i = 0; i < engines.size(); ++i) {
        const Engine engine = engines[i];
        const double top = ListTop + i * RowTall, base = top + 19;
        const bool here = i == engine_at, used = InUse(engine);
        if (i == hover_row) {
            p.fillRect(QRectF(0, top, right, RowTall - 1), Faded(style.ink, 0.05));
        }
        if (here) {
            PaintRowBar(p, top, RowTall - 1, active, style);
        }
        // Which one OCR reads with: one of them, as a choice of one.
        {
            const QPointF middle(15, top + RowTall / 2 - 0.5);
            const bool over = hover_hit == hits.size();
            p.setPen(QPen(used ? style.accent : over ? style.ink : Faded(style.muted, 0.8), 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(middle, 6, 6);
            if (used) {
                p.setPen(Qt::NoPen);
                p.setBrush(style.accent);
                p.drawEllipse(middle, 3, 3);
            }
            hits.append({QRectF(2, top, 26, RowTall - 1), [this, engine, used] {
                             engine_at = static_cast<int>(EnginesShown().indexOf(engine));
                             if (!used) {
                                 Use(engine);
                             }
                         }});
        }
        Put(p, style.row, TitleLeft, base, EngineName(engine), style.ink);
        const QString where = engine == Lens      ? QStringLiteral("GOOGLE")
                              : engine == Service ? (ServiceAddress().isEmpty() ? QStringLiteral("-") : HostOf(ServiceAddress()))
                                                  : QStringLiteral("LOCAL");
        Put(p, style.mono_small, where_left, base, Fit(where, style.mono_small, state_left - where_left - 12), style.muted);
        // A state that keeps OCR from reading is the accent's; the rest are plain.
        const QString state = EngineState(engine);
        const bool blocked = used && !Ready(engine);
        Put(p, style.mono_small, state_left, base, Fit(state, style.mono_small, right - state_left), blocked ? SmallAccent(style) : style.ink);
        p.fillRect(QRectF(0, top + RowTall - 1, right, 1), Faded(style.rule, 0.45));
    }

    // The engine in hand: what it is, and what it needs.
    const double detail = H - FootTall() + 6;
    const double foot = H - FootPart + 10;
    p.fillRect(QRectF(0, detail - 6, right, 1), style.rule);
    if (engine_at >= 0 && engine_at < engines.size()) {
        const Engine engine = engines[engine_at];
        QString title = EngineName(engine);
        QString line;
        switch (engine) {
        case BuiltIn:
            line = builtin.installed ? QStringLiteral("Built for horizontal and vertical game text. Runs locally. Version %1.").arg(builtin.version)
                                     : QStringLiteral("Built for horizontal and vertical game text. Runs locally after download (%1).").arg(Size(builtin.size));
            break;
        case Vocr:
            line = vocr.installed ? QStringLiteral("Fast local OCR for horizontal visual novel dialogue.")
                                  : QStringLiteral("Fast local OCR for horizontal visual novel dialogue (%1 download).").arg(Size(vocr.size));
            break;
        case ScreenAi:
            line = screen_ai.installed ? QStringLiteral("Chrome's local text recognition engine. Runs locally.")
                                       : QStringLiteral("Chrome's local text recognition engine (%1 download from Google).").arg(Size(screen_ai.size));
            break;
        case OneOcr:
            line = !OcrEngines::Offered(OcrEngines::OneOcr)
                       ? QStringLiteral("Windows 11 Snipping Tool OCR engine. Windows only.")
                   : one_ocr_installed ? QStringLiteral("Copied from Windows 11's Snipping Tool. Runs locally. Copy again after a Snipping Tool update.")
                                       : QStringLiteral("Uses Windows 11's Snipping Tool OCR. Set up copies it locally with no download.");
            break;
        case Lens:
            line = QStringLiteral("Sends each text area to Google for recognition. Requires an internet connection; no download needed.");
            break;
        case Service:
            line = ServiceAddress().isEmpty() ? QStringLiteral("Runs OCR on another device over the network. No address set yet.")
                                              : QStringLiteral("Sends text areas to %1 using %2.")
                                                    .arg(ServiceAddress(), Lines::OcrEngineName(sources.ocr.engine));
            if (sources.ocr.engine == QStringLiteral("glens")) {
                line += QStringLiteral(" Google Lens sends each text area to Google.");
            }
            break;
        }
        if (InUse(engine)) {
            title += QStringLiteral(" · in use");
        }
        Put(p, style.row, 0, detail + 14, Fit(title, style.row, right), style.ink);
        PutLines(p, style.row, 0, detail + 32, right, line, style.muted);

        p.fillRect(QRectF(0, foot - 6, right, 1), Faded(style.rule, 0.55));
        double bx = right;
        // While an engine downloads, its Cancel stands beside the bar above.
        QList<Do> does = (engine == BuiltIn || engine == Vocr || engine == ScreenAi) && download ? QList<Do>() : EngineDoes(engine);
        for (int i = static_cast<int>(does.size()) - 1; i >= 0; --i) {
            bx = button(bx, foot, does[i].label.toUpper(), does[i].strong, does[i].enabled, does[i].act) - 6;
        }
        const QString id = IdOf(engine);
        if (!id.isEmpty() && engine != Lens && OcrEngines::Installed(id)) {
            Put(p, style.mono_small, 0, foot + 16, Fit(QDir::toNativeSeparators(OcrEngines::Folder(id)), style.mono_small, bx - 12), style.muted);
        }
    }
}

QList<OcrPanel::Do> OcrPanel::ToolDoes(const Tool& tool) {
    if (tool_fetch) {
        return tool_fetch->Key() == tool.key ? QList<Do>{{QStringLiteral("Cancel"), false, true, [this] {
                                                               Play(2);
                                                               tool_tick.stop();
                                                               QTimer::singleShot(0, this, [this] {
                                                                   tool_fetch.reset();
                                                                   Reload();
                                                               });
                                                           }}}
                                             : QList<Do>();
    }
    if (tool.there) {
        return {{QStringLiteral("Remove…"), false, true, [this, tool] { QTimer::singleShot(0, this, [this, tool] { AskRemoveTool(tool); }); }}};
    }
    return {{QStringLiteral("Download · %1").arg(Hooks::KitOf(tool.key).size), true, true, [this, key = tool.key] { FetchTool(key); }}};
}

void OcrPanel::ToolActions() {
    const QList<Do> does = tool_at < tools.size() ? ToolDoes(tools[tool_at]) : QList<Do>();
    if (does.isEmpty() || !ask) {
        Play(3);
        return;
    }
    Play(1);
    ask(tools[tool_at].name.toUpper(), {does.first().label}, -1, [act = does.first().act](int index) {
        if (index == 0) {
            act();
        }
    }, {});
}

void OcrPanel::FetchTool(const QString& key) {
    tool_fetch = std::make_unique<Hooks::Fetch>();
    connect(tool_fetch.get(), &Hooks::Fetch::Done, this, [this, key](const QString&, bool ok, const QString& said) {
        tool_tick.stop();
        // Out of the signal of the object that goes.
        QTimer::singleShot(0, this, [this, key, ok, said] {
            tool_fetch.reset();
            Reload();
            if (say) {
                say(ok ? QStringLiteral("%1 downloaded").arg(Hooks::KitOf(key).plain) : said);
            }
        });
    });
    if (!tool_fetch->Start(key, SharedFolder())) {
        tool_fetch.reset();
        Play(3);
        return;
    }
    Play(1);
    tool_tick.start();
    update();
}

void OcrPanel::AskRemoveTool(const Tool& tool) {
    if (!tool.there || tool_fetch) {
        Play(3);
        return;
    }
    Play(1);
    const Lines::Sources now = Lines::Load(SharedFolder());
    const bool agent = tool.key == QStringLiteral("scripts") || tool.key == QStringLiteral("frida");
    const auto count = std::count_if(now.titles.cbegin(), now.titles.cend(), [&](const Lines::Title& title) {
        return title.by == QStringLiteral("hook") && title.engine == (agent ? QStringLiteral("agent") : tool.key);
    });
    AskCard::Question question;
    question.careful = true;
    question.title = QStringLiteral("Remove %1?").arg(tool.name);
    question.body = count == 0   ? QString()
                    : count == 1 ? QStringLiteral("1 game uses it and can't be read until it is downloaded again.")
                                 : QStringLiteral("%1 games use it and can't be read until it is downloaded again.").arg(count);
    question.accept = QStringLiteral("Remove");
    question.page = this;
    AskCard::Open(parentWidget(), question, [this, tool](const QString&) {
        QString error;
        const bool removed = Hooks::RemoveKit(tool.key, SharedFolder(), error);
        Reload();
        if (say) {
            say(removed ? QStringLiteral("Removed %1").arg(tool.name) : error);
        }
    });
}

void OcrPanel::PaintTools(QPainter& p, const Button& button) {
    const double right = Width() - Bar, state_left = right - 220;
    Put(p, style.head, TitleLeft, HeadTop + 13, QStringLiteral("TOOL"), style.muted);
    Put(p, style.head, state_left, HeadTop + 13, QStringLiteral("STATUS"), style.muted);
    p.fillRect(QRectF(0, ListTop - 1, right, 1), style.rule);
    for (int i = 0; i < tools.size(); ++i) {
        const Tool& tool = tools[i];
        const double top = ListTop + i * RowTall, base = top + 19;
        if (i == hover_row) {
            p.fillRect(QRectF(0, top, right, RowTall - 1), Faded(style.ink, 0.05));
        }
        if (i == tool_at) {
            PaintRowBar(p, top, RowTall - 1, active, style);
        }
        Put(p, style.row, TitleLeft, base, tool.name, style.ink);
        const bool now = tool_fetch && tool_fetch->Key() == tool.key;
        Put(p, style.mono_small, state_left, base,
            now ? QStringLiteral("DOWNLOADING · %1 OF %2").arg(tool_fetch->Bytes() / 1000000).arg(Hooks::KitOf(tool.key).size) : tool.state,
            tool.there || now ? style.ink : style.muted);
        p.fillRect(QRectF(0, top + RowTall - 1, right, 1), Faded(style.rule, 0.45));
    }
    if (tool_at >= tools.size()) {
        return;
    }
    const Tool tool = tools[tool_at];
    const double detail = Height() - FootTall() + 6, foot = Height() - FootPart + 10;
    p.fillRect(QRectF(0, detail - 6, right, 1), style.rule);
    Put(p, style.row, 0, detail + 14, tool.name, style.ink);
    PutLines(p, style.row, 0, detail + 32, right, tool.line, style.muted);
    p.fillRect(QRectF(0, foot - 6, right, 1), Faded(style.rule, 0.55));
    double bx = right;
    for (const Do& one : ToolDoes(tool)) {
        bx = button(bx, foot, one.label.toUpper(), one.strong, one.enabled, one.act) - 6;
    }
    if (tool.there) {
        Put(p, style.mono_small, 0, foot + 16, Fit(QDir::toNativeSeparators(Hooks::KitFolder(tool.key, SharedFolder())), style.mono_small, bx - 12), style.muted);
    }
}

void OcrPanel::mousePressEvent(QMouseEvent* event) {
    if (search->hasFocus() && parentWidget() != nullptr) {
        parentWidget()->setFocus();
    }
    if (entered) {
        entered();
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF at = Sheet(event->position());
    for (const Hit& hit : hits) {
        if (hit.area.contains(at) && hit.act) {
            hit.act();
            update();
            return;
        }
    }
    const int index = RowAt(at.y());
    if (index < 0) {
        return;
    }
    if (tab == Games) {
        current = games[shown[index]].id;
    } else if (tab == TextHooks) {
        tool_at = index;
    } else {
        engine_at = index;
    }
    Play(0);
    update();
}

void OcrPanel::mouseMoveEvent(QMouseEvent* event) {
    const QPointF at = Sheet(event->position());
    int over = -1;
    for (int i = 0; i < hits.size(); ++i) {
        over = hits[i].act && hits[i].area.contains(at) ? i : over;
    }
    const int row = RowAt(at.y());
    if (over != hover_hit || row != hover_row) {
        hover_hit = over;
        hover_row = row;
        setCursor(over >= 0 || row >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
}

void OcrPanel::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF at = Sheet(event->position());
    if (RowAt(at.y()) >= 0 && at.x() >= TitleLeft) {
        if (tab == Games) {
            GameActions();
        } else if (tab == TextHooks) {
            ToolActions();
        } else {
            EngineActions();
        }
    }
}

void OcrPanel::leaveEvent(QEvent*) {
    hover_hit = -1;
    hover_row = -1;
    update();
}

void OcrPanel::wheelEvent(QWheelEvent* event) {
    if (tab != Games) {
        return;
    }
    const int steps = -event->angleDelta().y() / 40;
    first = std::clamp(first + (steps == 0 ? (event->angleDelta().y() < 0 ? 1 : -1) : steps), 0,
                       std::max(0, static_cast<int>(shown.size()) - ListRows()));
    hover_row = RowAt(Sheet(event->position()).y());
    update();
}

} // namespace Home
