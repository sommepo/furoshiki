// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "companion_window.h"

#include <algorithm>
#include <cmath>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSettings>
#include <QShortcut>
#include <QTextLayout>
#include <QUrl>
#include <QWheelEvent>
#include "reader/desktop/text_line.h"
#include "reader/qt/host.h"
#include "reader/qt/lookup_flow.h"
#include "reader/qt/reader_session.h"
#include "reader/qt/reader_word_mark.h"
#include "services.h"
#include "guide_window.h"
#include "vn_guides.h"

namespace Home {

namespace {
constexpr int Pad = 14;
constexpr int CoverW = 64, CoverH = 88;
constexpr int ButtonSize = 40;
constexpr int TabsHeight = 38;
constexpr int FootHeight = 52;
constexpr int FoldMs = 420;
constexpr int CardPictureWidth = 150;

/// Whether a theme's ground is light: the bright amber and red cannot be read on one.
bool Light(const QColor& ground) {
    return ground.lightness() > 140;
}

/// `colour` at `share` of its own strength.
QColor Faint(QColor colour, double share) {
    colour.setAlphaF(std::clamp(colour.alphaF() * share, 0.0, 1.0));
    return colour;
}

/// A line of the rules, stronger: the edge of a button.
QColor Edge(QColor rule, double times) {
    rule.setAlphaF(std::clamp(rule.alphaF() * times, 0.0, 1.0));
    return rule;
}

/// `text` broken into at most `most` lines of `width`, the last cut with an ellipsis where more
/// is left. Japanese breaks anywhere.
QStringList Wrapped(const QString& text, const QFont& font, double width, int most) {
    QStringList out;
    if (text.isEmpty() || width <= 0) {
        return out;
    }
    QTextLayout layout(text, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    for (;;) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) {
            break;
        }
        line.setLineWidth(width);
        if (out.size() == most - 1) {
            const QString rest = text.mid(line.textStart());
            out.append(QFontMetricsF(font).elidedText(rest, Qt::ElideRight, width));
            break;
        }
        out.append(text.mid(line.textStart(), line.textLength()));
    }
    layout.endLayout();
    return out;
}

/// A 24-unit icon drawn into `area` as the design's strokes.
void Icon(QPainter& p, const QRectF& area, int icon, const QColor& ink, double turn = 0) {
    p.save();
    const double size = icon == 0 ? 14 : icon == 1 ? 12 : icon >= 5 ? 16 : 18;
    p.translate(area.center());
    p.rotate(turn);
    p.scale(size / 24.0, size / 24.0);
    p.translate(-12, -12);
    QPen pen(ink, 1.7 * 24.0 / size); // about 1.7 pixels at any size
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    QPainterPath path;
    switch (icon) {
    case 0: // pin
        path.moveTo(12, 17);
        path.lineTo(12, 22);
        path.moveTo(5, 17);
        path.lineTo(19, 17);
        path.lineTo(17, 13);
        path.lineTo(17, 4);
        path.lineTo(7, 4);
        path.lineTo(7, 13);
        path.closeSubpath();
        break;
    case 1: // close
        path.moveTo(6, 6);
        path.lineTo(18, 18);
        path.moveTo(18, 6);
        path.lineTo(6, 18);
        break;
    case 2: // explain: a question in a ring
        path.addEllipse(QPointF(12, 12), 9, 9);
        path.moveTo(9.5, 9.5);
        path.arcTo(QRectF(9.5, 7, 5, 5), 180, -250);
        path.cubicTo(12.4, 12.6, 12, 13.1, 12, 13.6);
        path.lineTo(12, 14);
        path.moveTo(12, 16.8);
        path.lineTo(12, 17);
        break;
    case 3: // a card with a plus
        path.addRect(4, 5, 16, 14);
        path.moveTo(12, 9);
        path.lineTo(12, 15);
        path.moveTo(9, 12);
        path.lineTo(15, 12);
        break;
    case 5: // pause: two bars
        path.moveTo(9, 6);
        path.lineTo(9, 18);
        path.moveTo(15, 6);
        path.lineTo(15, 18);
        break;
    case 6: // play: a triangle
        path.moveTo(8, 5.5);
        path.lineTo(18.5, 12);
        path.lineTo(8, 18.5);
        path.closeSubpath();
        break;
    default: // the chevron
        path.moveTo(6, 9);
        path.lineTo(12, 15);
        path.lineTo(18, 9);
        break;
    }
    p.drawPath(path);
    p.restore();
}
/// Time read as the statistics say it: "<1M", "23M", "1H 05M".
QString ReadTime(qint64 ms) {
    const qint64 minutes = std::max<qint64>(0, ms) / 60000;
    if (minutes < 1) {
        return QStringLiteral("<1M");
    }
    if (minutes < 60) {
        return QStringLiteral("%1M").arg(minutes);
    }
    return QStringLiteral("%1H %2M").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0'));
}

QString Count(qint64 n) {
    return QLocale(QLocale::English).toString(n);
}

/// Characters per hour to the nearest ten, as the game's statistics line has it.
QString Speed(double per_hour) {
    return per_hour < 0 ? QStringLiteral("-") : Count(static_cast<qint64>(std::llround(per_hour / 10.0)) * 10);
}
} // namespace

CompanionWindow::CompanionWindow(QWidget* parent)
    : QWidget(parent, Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus) {
    // The game keeps the keyboard and stays the window in use: a full-screen game minimizes
    // when another window takes it.
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    setMouseTracking(true);
    setWindowTitle(QStringLiteral("Furoshiki"));
    // The system's own pointer over its backlog and popup: a window beside a game of this
    // computer, used with the mouse.
    setProperty("readerSystemPointer", true);
    look.ground = QColor(0, 0, 0);
    look.raised = QColor(0x0c, 0x12, 0x22);
    look.ink = QColor(255, 255, 255);
    look.muted = QColor(0x88, 0x9b, 0xc0);
    look.accent = QColor(0x60, 0xa5, 0xfa);
    look.rule = QColor(130, 178, 255, 56);
    look.font = [this](int, double px, double spacing) {
        QFont f = font();
        f.setPixelSize(static_cast<int>(std::lround(px)));
        f.setLetterSpacing(QFont::PercentageSpacing, 100 + spacing * 100);
        return f;
    };
    look.line = font();
    fold.setDuration(FoldMs);
    fold.setEasingCurve(QEasingCurve::OutCubic);
    connect(&fold, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) { Resize(value.toDouble()); });
    connect(&fold, &QVariantAnimation::finished, this, [this] { Keep(); });
    tick.setInterval(1000);
    connect(&tick, &QTimer::timeout, this, [this] { Tick(); });
    connect(&fold, &QVariantAnimation::finished, this, [this] { PlaceBacklog(); });
    clock.start();
    frames.setInterval(16);
    connect(&frames, &QTimer::timeout, this, [this] {
        if (clock.elapsed() >= frames_until) {
            frames.stop();
        }
        update();
    });
    const QSettings settings;
    open_width = std::max(MinWidth, settings.value(QStringLiteral("companion/width"), Width).toInt());
    text = std::clamp(settings.value(QStringLiteral("companion/text"), 1.0).toDouble(), TextSizes[0], TextSizes[std::size(TextSizes) - 1]);
    open_height = std::max(MinOpenHeight(), settings.value(QStringLiteral("companion/height"), OpenHeight).toInt());
    // Start expanded unless the screen is too short to fit the expanded panel cleanly (such as on
    // Steam Deck); once toggled, persist the chosen state.
    const QScreen* screen = QGuiApplication::primaryScreen();
    const bool fits = screen == nullptr || screen->availableGeometry().height() >= open_height + 24;
    open = settings.value(QStringLiteral("companion/open"), fits).toBool();
    on_top = settings.value(QStringLiteral("companion/pin"), true).toBool();
    tab = static_cast<Tab>(std::clamp(settings.value(QStringLiteral("companion/tab"), 0).toInt(), 0, 4));
    openness = open ? 1 : 0;
    setWindowFlag(Qt::WindowStaysOnTopHint, on_top);
    resize(open_width, open ? open_height : Head());

    // The line in the bar is read as the game's text is: a word under the pointer is looked up.
    lookups = std::make_unique<ReaderUi::LookupFlow>(this);
    lookups->SetHome(this);
    lookups->mark = [this](qint64 backlog_id, int first, int last) {
        if (first < 0 || backlog_id == shown_line.backlog_id) {
            mark_first = first;
            mark_last = last;
            update();
        }
    };
    lookups->notify = [this](const QString& text) { Say(text); };
    lookups->open_dictionaries = [] {};
    connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_C), this), &QShortcut::activated, this,
            [] { ReaderUi::LookupFlow::CopyFromOpen(); });
    lookups->pointer_inside_now = [this] {
        const QPoint global = ReaderUi::PointerPosition();
        if (const auto* popup = lookups->Popup(); popup != nullptr && popup->Covers(global)) {
            return true;
        }
        const int offset = OffsetAt(QPointF(mapFromGlobal(global)));
        return offset >= 0 && offset >= mark_first && offset <= mark_last;
    };
}

CompanionWindow::~CompanionWindow() = default;

void CompanionWindow::SetLook(const Look& look_) {
    look = look_;
    update();
}

void CompanionWindow::Begin(const QString& name_, const QPixmap& read, const QString& source_, const Actions& actions_) {
    // The same reading taken up again while this shows (its title chosen in the library, its
    // script reloaded): what was read, the cards and the time stay.
    const bool same = isVisible() && !actions_.title_id.isEmpty() && actions_.title_id == actions.title_id;
    name = name_;
    source = source_;
    actions = actions_;
    changing.clear();
    cover = QPixmap();
    {
        if (!read.isNull()) {
            const qreal ratio = devicePixelRatioF();
            cover = read.scaled(QSize(CoverW, CoverH) * ratio, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            cover.setDevicePixelRatio(ratio);
        }
    }
    said.clear();
    if (!same) {
        lines.clear();
        cards.clear();
        characters = 0;
        count_from = count_to = 0;
        scroll = 0;
        if (backlog_view != nullptr) {
            backlog_view->hide();
            backlog_view->deleteLater();
            backlog_view = nullptr;
        }
        guide_slug.clear();
        guide_head.clear();
        guide_said.clear();
        guide_steps.clear();
        since.start();
        lookups->Close();
        shown_line = {};
        mark_first = mark_last = hovered_offset = -1;
        line_rows = 2;
    }
    if (!Tabs().contains(tab)) {
        tab = Backlog;
    }
    if (backlog_view == nullptr) {
        MakeBacklog();
    }
    TakeInfo();
    count_from = count_to = info.characters;
    if (tab == Guide) {
        AskGuide();
    }
    tick.start();
    PlaceBacklog();
    update();
}

void CompanionWindow::MakeBacklog() {
    if (backlog_view != nullptr) {
        backlog_view->hide();
        backlog_view->deleteLater();
        backlog_view = nullptr;
    }
    if (actions.backlog) {
        backlog_view = actions.backlog(this, text);
        if (backlog_view != nullptr) {
            backlog_view->hide();
        }
    }
    PlaceBacklog();
}

int CompanionWindow::Bar() const {
    // The line's two rows at the text's size, under the head.
    return std::max(BarHeight, static_cast<int>(std::lround(Pad + 24 + 6 + line_rows * 28 * text + Pad + 2)));
}

int CompanionWindow::Head() const {
    return Bar() + (info.notice.isEmpty() ? 0 : NoticeHeight);
}

void CompanionWindow::TakeInfo() {
    const int before = Head();
    info = actions.info ? actions.info() : Info{};
    if (Head() != before) {
        open_height = std::max(open_height, MinOpenHeight());
        Resize(openness);
        update();
    }
}

int CompanionWindow::MinOpenHeight() const {
    return Head() + FiguresHeight + TabsHeight + FootHeight + 160;
}

void CompanionWindow::StepText(int step) {
    const auto* const begin = std::begin(TextSizes);
    const auto* const end = std::end(TextSizes);
    // The size nearest the one now, then the next one along.
    const auto* at = std::min_element(begin, end, [this](double a, double b) { return std::abs(a - text) < std::abs(b - text); });
    const auto index = std::clamp<std::ptrdiff_t>((at - begin) + step, 0, (end - begin) - 1);
    if (begin[index] == text) {
        return;
    }
    text = begin[index];
    line_rows = 2; // the bar is measured again for the line at the new size
    open_height = std::max(open_height, MinOpenHeight());
    Say(QStringLiteral("Text %1%").arg(std::lround(text * 100)));
    MakeBacklog();
    Resize(openness);
    Keep();
}

void CompanionWindow::showEvent(QShowEvent*) {
    PlaceBacklog();
}

QRectF CompanionWindow::ContentArea() const {
    const double top = Head() + FiguresHeight + TabsHeight + 1;
    return QRectF(18, top, width() - 36, open_height - FootHeight - top);
}

void CompanionWindow::PlaceBacklog() {
    if (backlog_view == nullptr) {
        return;
    }
    backlog_view->setGeometry(ContentArea().toAlignedRect());
    const bool shown = isVisible() && open && openness >= 0.999 && tab == Backlog && resizing == 0;
    if (shown != backlog_view->isVisible()) {
        backlog_view->setVisible(shown);
    }
}

void CompanionWindow::Animate(qint64 ms) {
    frames_until = std::max(frames_until, clock.elapsed() + ms);
    if (!frames.isActive()) {
        frames.start();
    }
}

double CompanionWindow::Progress(qint64 at, double ms) const {
    const double t = std::clamp(static_cast<double>(clock.elapsed() - at) / ms, 0.0, 1.0);
    return 1 - std::pow(1 - t, 3);
}

QColor CompanionWindow::PauseInk(const QColor& ground) {
    return Light(ground) ? QColor(0x7d, 0x52, 0x00) : QColor(0xfb, 0xbf, 0x24);
}

QColor CompanionWindow::Red() const {
    return Light(look.ground) ? QColor(0xa8, 0x20, 0x1a) : QColor(0xf8, 0x71, 0x71);
}

void CompanionWindow::AddLine(const ReaderApp::PresentedLine& presented) {
    const QString text = presented.line.text;
    if (text.trimmed().isEmpty()) {
        return;
    }
    // A page that grew (a hook sends it again with more text) stands where it stood.
    if (!lines.isEmpty() && lines.first().speaker == presented.line.speaker && text.startsWith(lines.first().text) &&
        lines.first().text.size() < text.size()) {
        characters -= lines.first().characters; // counted once, as the longer page
        lines.first().text = text;
        lines.first().characters = presented.accounting.characters;
        shown_line = presented;
    } else {
        lookups->Close();
        shown_line = presented;
        mark_first = mark_last = hovered_offset = -1;
        line_before = lines.isEmpty() ? QString() : lines.first().text;
        line_at = clock.elapsed();
        Animate(420);
        lines.prepend({presented.line.speaker, text, presented.accounting.characters});
        while (lines.size() > 300) {
            lines.removeLast();
        }
    }
    characters += presented.accounting.characters;
    // The figures once the statistics have counted the line.
    QTimer::singleShot(400, this, [this] { Tick(); });
    update();
}

void CompanionWindow::AddCard(const QString& sentence, const QString& expression, const QString& reading, int first, int length,
                              const QByteArray& picture) {
    Card card{expression, reading == expression ? QString() : reading, sentence, -1, 0, QPixmap(), since.elapsed()};
    // The line on one row of text: its line breaks go, and the word's place moves with them.
    if (first >= 0 && length > 0 && first + length <= sentence.size()) {
        card.first = first - static_cast<int>(sentence.left(first).count(QLatin1Char('\n')));
        card.length = length - static_cast<int>(sentence.mid(first, length).count(QLatin1Char('\n')));
    }
    card.sentence.remove(QLatin1Char('\n'));
    if (card.first < 0 && !expression.isEmpty()) {
        card.first = static_cast<int>(card.sentence.indexOf(expression));
        card.length = card.first >= 0 ? static_cast<int>(expression.size()) : 0;
    }
    QImage image;
    if (!picture.isEmpty() && image.loadFromData(picture)) {
        const qreal ratio = devicePixelRatioF();
        card.picture = QPixmap::fromImage(image.scaledToWidth(static_cast<int>(std::lround(CardPictureWidth * 1.5 * ratio)), Qt::SmoothTransformation));
        card.picture.setDevicePixelRatio(ratio);
    }
    cards.prepend(card);
    card_at = clock.elapsed();
    Animate(1300);
    update();
}

void CompanionWindow::TakeCard() {
    if (!cards.isEmpty()) {
        cards.removeFirst();
        update();
    }
}

void CompanionWindow::Say(const QString& text) {
    said = text;
    said_at.start();
    update();
}

void CompanionWindow::SetOpen(bool open_, bool animate) {
    if (open_ == open && !fold.state()) {
        return;
    }
    open = open_;
    fold.stop();
    if (!animate || !isVisible()) {
        Resize(open ? 1 : 0);
        Keep();
        return;
    }
    if (backlog_view != nullptr) {
        backlog_view->hide(); // drawn as a picture while the window folds
    }
    fold.setStartValue(openness);
    fold.setEndValue(open ? 1.0 : 0.0);
    fold.setDuration(static_cast<int>(FoldMs * std::max(0.35, std::abs((open ? 1.0 : 0.0) - openness))));
    fold.start();
}

void CompanionWindow::Resize(double openness_) {
    openness = openness_;
    const int height = static_cast<int>(std::lround(Head() + (open_height - Head()) * openness));
    // The bar stays where it is: the window grows and shrinks below it. Where the screen ends
    // before the unfolded window does (the bar left low, under a game's text), it rises by what
    // is missing, and comes back down to the bar's own place as it folds.
    if (bar_y == INT_MIN) {
        bar_y = y();
    }
    int top = bar_y;
    const QScreen* screen = QGuiApplication::screenAt(QPoint(x() + open_width / 2, bar_y + Bar() / 2));
    if (screen != nullptr) {
        const QRect free = screen->availableGeometry();
        top = std::max(free.top(), std::min(top, free.bottom() + 1 - height));
        top = std::min(top, bar_y);
    }
    setGeometry(x(), top, open_width, height);
    PlaceBacklog();
    update();
}

void CompanionWindow::SetTab(Tab tab_) {
    if (!Tabs().contains(tab_)) {
        return;
    }
    if (tab != tab_) {
        changing.clear();
    }
    tab = tab_;
    scroll = 0;
    if (tab == Guide) {
        AskGuide();
    }
    Keep();
    PlaceBacklog();
    update();
}

void CompanionWindow::Place() {
    const QSettings settings;
    const QPoint kept(settings.value(QStringLiteral("companion/x"), INT_MIN).toInt(), settings.value(QStringLiteral("companion/y"), INT_MIN).toInt());
    const int height = static_cast<int>(std::lround(Head() + (open_height - Head()) * openness));
    if (kept.x() != INT_MIN) {
        // Where it was left, if that is still on a screen (the bar at least).
        for (const QScreen* screen : QGuiApplication::screens()) {
            if (screen->availableGeometry().intersects(QRect(kept, QSize(open_width, Head())).adjusted(40, 20, -40, -20))) {
                bar_y = kept.y();
                setGeometry(QRect(kept, QSize(open_width, Head())));
                Resize(openness);
                return;
            }
        }
    }
    const QScreen* screen = QGuiApplication::primaryScreen();
    const QRect free = screen != nullptr ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
    bar_y = free.top() + 24;
    setGeometry(QRect(QPoint(free.right() - open_width - 24, bar_y), QSize(open_width, height)));
}

void CompanionWindow::Keep() {
    QSettings settings;
    settings.setValue(QStringLiteral("companion/x"), x());
    settings.setValue(QStringLiteral("companion/y"), bar_y == INT_MIN ? y() : bar_y);
    settings.setValue(QStringLiteral("companion/open"), open);
    settings.setValue(QStringLiteral("companion/pin"), on_top);
    settings.setValue(QStringLiteral("companion/tab"), static_cast<int>(tab));
    settings.setValue(QStringLiteral("companion/width"), open_width);
    settings.setValue(QStringLiteral("companion/height"), open_height);
    settings.setValue(QStringLiteral("companion/text"), text);
}

void CompanionWindow::SetOnTop(bool on) {
    on_top = on;
    const bool shown = isVisible();
    setWindowFlag(Qt::WindowStaysOnTopHint, on);
    if (shown) {
        show(); // a change of flags hides a window
    }
    Keep();
    Say(on ? QStringLiteral("Always on top") : QStringLiteral("Always on top off"));
}

QList<CompanionWindow::Tab> CompanionWindow::Tabs() const {
    // No source of its own to show (a console's game, whose core reads it): no tab for one.
    QList<Tab> tabs{Backlog, Cards};
    if (!source.isEmpty()) {
        tabs.append(Source);
    }
    if ((!actions.guide_service.isEmpty() && !actions.game_id.isEmpty()) || actions.guide) {
        tabs.append(Guide);
    }
    if (actions.menu) {
        tabs.append(Menu);
    }
    return tabs;
}

QString CompanionWindow::TabLabel(Tab which) const {
    switch (which) {
    case Backlog:
        return QStringLiteral("BACKLOG");
    case Cards:
        return QStringLiteral("CARDS");
    case Source:
        return source.isEmpty() ? QStringLiteral("SOURCE") : source;
    case Guide:
        return QStringLiteral("GUIDE");
    case Menu:
        return QStringLiteral("MENU");
    }
    return {};
}

QString CompanionWindow::Elapsed(qint64 ms) const {
    const qint64 s = ms / 1000;
    if (s >= 3600) {
        return QStringLiteral("%1:%2:%3").arg(s / 3600).arg((s / 60) % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

void CompanionWindow::Tick() {
    if (!isVisible()) {
        return;
    }
    if (actions.info) {
        TakeInfo();
    }
    if (!changing.isEmpty() && tab == Source) {
        AskOptions(); // a window opened or closed meanwhile
    }
    if (info.characters != count_to) {
        const qint64 shown_now = count_from + std::llround((count_to - count_from) * Progress(count_at, 700));
        count_from = shown_now;
        count_to = info.characters;
        count_at = clock.elapsed();
        Animate(720);
    }
    PlaceBacklog();
    if (!said.isEmpty() && said_at.elapsed() > 3500) {
        said.clear();
    }
    if (tab == Guide && openness > 0 && guide_asked.isValid() && guide_asked.elapsed() > 30000) {
        AskGuide(); // a tick on the phone or the guide's page is seen here
    }
    update();
}

// ---- The guide ----

void CompanionWindow::GuideChanged() {
    if (!actions.guide || own_guide == nullptr) {
        return;
    }
    const GuidePlace place = own_guide->Place();
    guide_slug = place.slug;
    guide_head = place.section;
    guide_said = place.slug.isEmpty() ? own_guide->Said() : QStringLiteral("%1 OF %2 DONE").arg(place.done).arg(place.total);
    guide_steps.clear();
    for (const GuidePlace::Step& step : place.steps) {
        guide_steps.append({step.id, step.text, step.note, QString(), QString(), step.done});
    }
    update();
}

void CompanionWindow::AskGuide() {
    if (actions.guide) {
        guide_asked.start();
        own_guide = actions.guide();
        GuideChanged();
        return;
    }
    if (actions.guide_service.isEmpty() || actions.game_id.isEmpty() || guide_asking) {
        return;
    }
    guide_asking = true;
    guide_asked.start();
    // The title goes with the ID: a game read by a hook or OCR may have an ID made from its name
    // alone, which the service cannot know.
    QString address = actions.guide_service + QStringLiteral("/api/guide?game_id=") + QString::fromLatin1(QUrl::toPercentEncoding(actions.game_id));
    if (!actions.game_title.isEmpty()) {
        address += QStringLiteral("&game=") + QString::fromLatin1(QUrl::toPercentEncoding(actions.game_title));
    }
    Services::Ask(this, address, QByteArray(), QString(), 20, [this](const Services::Answer& answer) {
        guide_asking = false;
        const GuidePlace place = answer.Ok() ? GuidePlace::Read(answer.body) : GuidePlace{};
        guide_slug = place.slug;
        guide_steps.clear();
        // curl's --fail says "The requested URL returned error: 404" for a title without a guide.
        const bool none = answer.Ok() || answer.error.contains(QStringLiteral("404"));
        if (!answer.Ok()) {
            qInfo("companion: the guide service said: %s", qUtf8Printable(answer.error));
        }
        if (place.slug.isEmpty()) {
            guide_head.clear();
            guide_said = none ? QStringLiteral("No guide for this game") : QStringLiteral("Couldn't reach the guide service");
        } else {
            guide_head = place.sub.isEmpty() ? place.section : place.section + QStringLiteral(" · ") + place.sub;
            guide_said = QStringLiteral("%1 OF %2 DONE").arg(place.done).arg(place.total);
            for (const GuidePlace::Step& step : place.steps) {
                guide_steps.append({step.id, step.text.simplified(), step.note.simplified(), step.group.simplified(),
                                    step.where.simplified(), step.done});
            }
        }
        update();
    });
}

void CompanionWindow::TickStep(int index) {
    if (index < 0 || index >= guide_steps.size() || guide_slug.isEmpty()) {
        return;
    }
    if (actions.guide && own_guide != nullptr) {
        // The steps of a route are done in order: a step's box is the place in it.
        own_guide->GoTo(guide_steps[index].done ? index : index + 1);
        return;
    }
    Step& step = guide_steps[index];
    step.done = !step.done; // shown at once, then kept by the service and asked again
    update();
    const QByteArray body = QJsonDocument(QJsonObject{{QStringLiteral("id"), step.id}, {QStringLiteral("done"), step.done}}).toJson(QJsonDocument::Compact);
    const QString address = actions.guide_service + QStringLiteral("/api/guide/") + QString::fromLatin1(QUrl::toPercentEncoding(guide_slug)) + QStringLiteral("/tick");
    Services::Ask(this, address, body, QString(), 20, [this](const Services::Answer& answer) {
        if (!answer.Ok()) {
            Say(QStringLiteral("Couldn't save the step: %1").arg(answer.error));
        }
        guide_asking = false;
        AskGuide();
    });
}

void CompanionWindow::GuideTick() {
    for (int i = 0; i < guide_steps.size(); ++i) {
        if (!guide_steps[i].done) {
            TickStep(i);
            return;
        }
    }
}

// ---- Drawing ----

void CompanionWindow::Button(QPainter& p, const QRectF& area, const QString& label, const QString& name_, std::function<void()> act,
                             bool filled, const QColor& ink) {
    const bool over = hovered == name_;
    const QColor colour = ink.isValid() ? ink : look.ink;
    p.setPen(QPen(ink.isValid() ? Faint(ink, 0.55) : over ? Faint(look.ink, 0.6) : Edge(look.rule, 1.8), 1));
    p.setBrush(filled ? look.accent : over ? Faint(look.ink, 0.06) : Qt::transparent);
    p.drawRect(area.adjusted(0.5, 0.5, -0.5, -0.5));
    p.setFont(look.font(2, 11, 0.14));
    // A label of two parts: what it is, muted, then its state.
    const int split = label.indexOf(QLatin1Char('\t'));
    if (split < 0) {
        p.setPen(filled ? look.ground : colour);
        p.drawText(area, Qt::AlignCenter, label);
    } else {
        const QString head = label.left(split), state = label.mid(split + 1);
        const QFontMetricsF metrics(p.font());
        const double whole = metrics.horizontalAdvance(head) + 8 + metrics.horizontalAdvance(state);
        double x = area.center().x() - whole / 2;
        p.setPen(look.muted);
        p.drawText(QRectF(x, area.top(), metrics.horizontalAdvance(head) + 2, area.height()), Qt::AlignVCenter | Qt::AlignLeft, head);
        x += metrics.horizontalAdvance(head) + 8;
        p.setPen(colour);
        p.drawText(QRectF(x, area.top(), metrics.horizontalAdvance(state) + 2, area.height()), Qt::AlignVCenter | Qt::AlignLeft, state);
    }
    hits.push_back({area, name_, std::move(act)});
}

void CompanionWindow::IconButton(QPainter& p, const QRectF& area, int icon, const QString& name_, std::function<void()> act, bool filled,
                                 const QColor& ink) {
    const bool over = hovered == name_;
    p.setPen(QPen(filled ? look.accent : ink.isValid() ? Faint(ink, over ? 1.0 : 0.7) : over ? Faint(look.ink, 0.6) : Edge(look.rule, 1.8), 1));
    p.setBrush(filled ? (over ? look.accent.lighter(112) : look.accent) : over ? Faint(ink.isValid() ? ink : look.ink, 0.08) : Qt::transparent);
    p.drawRect(area.adjusted(0.5, 0.5, -0.5, -0.5));
    Icon(p, area, icon, filled ? look.ground : ink.isValid() ? ink : look.ink, icon == 4 ? 180 * openness : 0);
    hits.push_back({area, name_, std::move(act)});
}

void CompanionWindow::paintEvent(QPaintEvent*) {
    hits.clear();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.fillRect(rect(), look.ground);
    const double shown = std::clamp((openness - 0.25) / 0.75, 0.0, 1.0);
    if (!info.notice.isEmpty()) {
        PaintNotice(p, QRectF(0, Bar(), width(), NoticeHeight));
    }
    if (height() > Head()) {
        p.save();
        p.setClipRect(QRect(0, Head(), width(), height() - Head()));
        PaintBody(p, shown);
        p.restore();
    }
    PaintBar(p);
    // The window's edge, amber with the rest while the reading is paused.
    const bool paused = info.paused && info.active_ms >= 0;
    p.setPen(QPen(paused ? Faint(Amber(), 0.45) : Edge(look.rule, 1.45), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
}

void CompanionWindow::PaintBar(QPainter& p) {
    // Paused, the bar takes the figures' amber, so the whole window says so, folded or not.
    const bool paused = info.paused && info.active_ms >= 0;
    if (paused) {
        p.fillRect(QRect(0, 0, width(), Bar()), look.ground);
        p.fillRect(QRect(0, 0, width(), Bar()), Faint(Amber(), 0.1));
        p.fillRect(QRect(0, Bar() - 1, width(), 1), Faint(Amber(), 0.25));
    } else {
        p.fillRect(QRect(0, 0, width(), Bar()), look.raised);
        p.fillRect(QRect(0, Bar() - 1, width(), 1), look.rule);
    }

    // The cover, else the title in its place.
    const QRectF art(Pad, Pad, CoverW, CoverH);
    if (!cover.isNull()) {
        const QSizeF size = QSizeF(cover.size()) / cover.devicePixelRatio();
        p.save();
        p.setClipRect(art);
        p.drawPixmap(QPointF(art.center().x() - size.width() / 2, art.center().y() - size.height() / 2), cover);
        p.restore();
    } else {
        p.fillRect(art, look.raised);
        QFont small = look.line;
        small.setPixelSize(12);
        small.setWeight(QFont::Bold);
        p.setFont(small);
        p.setPen(look.ink);
        const QStringList rows = Wrapped(name, small, CoverW - 12, 3);
        const double step = QFontMetricsF(small).height();
        double y = art.bottom() - 6 - step * rows.size();
        for (const QString& row : rows) {
            p.drawText(QRectF(art.left() + 6, y, CoverW - 12, step), Qt::AlignLeft | Qt::AlignVCenter, row);
            y += step;
        }
    }
    p.setPen(QPen(look.rule, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(art.adjusted(0.5, 0.5, -0.5, -0.5));

    // The head: how it is read, the title, the time, the speaker, the pin and the cross.
    const double left = Pad + CoverW + Pad, right = width() - Pad;
    const QRectF head(left, Pad, right - left, 24);
    // A dot only when something is wrong: amber while it waits, red after a fault.
    double x = head.left();
    if (info.state != Info::Reading) {
        p.setPen(Qt::NoPen);
        p.setBrush(info.state == Info::Fault ? Red() : Amber());
        p.drawEllipse(QPointF(head.left() + 3.5, head.center().y()), 3.5, 3.5);
        x += 7 + 10;
    }
    p.setFont(look.font(0, 11, 0.06));
    p.setPen(look.ink);
    const QString title = name.toUpper();
    const double title_width = std::min(QFontMetricsF(p.font()).horizontalAdvance(title) + 2, head.width() * 0.42);
    p.drawText(QRectF(x, head.top(), title_width, head.height()), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetricsF(p.font()).elidedText(title, Qt::ElideRight, title_width));
    x += title_width + 10;
    const double buttons = 24 + 24 + 4;
    // The pin (in the accent while the window is kept on top) and the cross: plain icons.
    const QRectF pin(right - 52, head.top(), 24, 24), cross(right - 24, head.top(), 24, 24);
    Icon(p, pin, 0, on_top ? look.accent : hovered == QStringLiteral("pin") ? look.ink : look.muted);
    hits.push_back({pin, QStringLiteral("pin"), [this] { SetOnTop(!on_top); }});
    Icon(p, cross, 1, hovered == QStringLiteral("close") ? look.ink : look.muted);
    hits.push_back({cross, QStringLiteral("close"), [this] {
                        if (actions.stop) {
                            actions.stop();
                        }
                    }});
    const QString speaker = lines.isEmpty() ? QString() : lines.first().speaker;
    QFont who = look.line;
    who.setPixelSize(static_cast<int>(std::lround(13 * std::min(text, 1.3))));
    const double who_width = speaker.isEmpty() ? 0 : std::min(QFontMetricsF(who).horizontalAdvance(speaker) + 2, 180.0);
    p.setFont(look.font(2, 11, 0.14));
    // Folded, the reading's figures stand here; unfolded they have their own row.
    QString status = info.words;
    if (!said.isEmpty()) {
        status = said.toUpper();
    } else if (info.state == Info::Reading && info.paused) {
        status = QStringLiteral("PAUSED");
    } else if (info.state == Info::Reading && openness < 0.5 && info.active_ms >= 0) {
        status = QStringLiteral("%1 · %2 CHARACTERS · %3 / HOUR").arg(ReadTime(info.active_ms), Count(info.characters), Speed(info.per_hour));
    }
    p.setPen(!said.isEmpty() ? look.accent : info.paused && info.state == Info::Reading ? Amber() : look.muted);
    const double status_width = std::max(0.0, right - buttons - who_width - 12 - x);
    p.drawText(QRectF(x, head.top(), status_width, head.height()), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetricsF(p.font()).elidedText(status, Qt::ElideRight, status_width));
    if (!speaker.isEmpty()) {
        p.setFont(who);
        p.setPen(look.muted);
        p.drawText(QRectF(right - buttons - 8 - who_width, head.top(), who_width, head.height()), Qt::AlignRight | Qt::AlignVCenter,
                   QFontMetricsF(who).elidedText(speaker, Qt::ElideRight, who_width));
    }

    // The line, and its buttons.
    const double top = head.bottom() + 6, bottom = Bar() - Pad;
    const double button_top = top + (bottom - top - ButtonSize) / 2;
    double bx = right - ButtonSize;
    IconButton(p, QRectF(bx, button_top, ButtonSize, ButtonSize), 4, QStringLiteral("toggle"), [this] { SetOpen(!open); }, false);
    bx -= ButtonSize + 6;
    IconButton(p, QRectF(bx, button_top, ButtonSize, ButtonSize), 3, QStringLiteral("card"), [this] {
        if (actions.card) {
            actions.card();
        }
    }, true);
    if (actions.explain) {
        bx -= ButtonSize + 6;
        IconButton(p, QRectF(bx, button_top, ButtonSize, ButtonSize), 2, QStringLiteral("explain"), [this] { actions.explain(); }, false);
    }
    QFont line = look.line;
    line.setPixelSize(static_cast<int>(std::lround(20 * text)));
    p.setFont(line);
    const double text_width = bx - 12 - left;
    const QString text = lines.isEmpty() ? QString() : lines.first().text;
    if (text.isEmpty()) {
        p.setFont(look.font(2, 11, 0.14));
        p.setPen(look.muted);
        p.drawText(QRectF(left, top, text_width, bottom - top), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("NO LINE YET"));
    } else {
        const double step = 28 * this->text;
        const double t = Progress(line_at, 380);
        const auto draw = [&](const QString& one, double shift, double opacity) {
            if (opacity <= 0.01 || one.isEmpty()) {
                return;
            }
            const QStringList rows = Wrapped(QString(one).replace(QLatin1Char('\n'), QString()), line, text_width, 2);
            p.save();
            p.setClipRect(QRectF(left, top - 2, text_width, bottom - top + 4));
            p.setOpacity(opacity);
            p.setPen(look.ink);
            double y = top + (bottom - top - step * rows.size()) / 2 + shift;
            for (const QString& row : rows) {
                p.drawText(QRectF(left, y, text_width, step), Qt::AlignLeft | Qt::AlignVCenter, row);
                y += step;
            }
            p.restore();
        };
        if (t < 1) {
            draw(line_before, -10 * t, 1 - t);
        }
        // The line itself whole, its rows as many as the bar has room for (it grows for a long
        // line), where words are looked up as over the game's text.
        const int rows = LayOutLine(text_width);
        if (std::min(rows, MostLineRows) > line_rows) {
            line_rows = std::min(rows, MostLineRows);
            QTimer::singleShot(0, this, [this] { Resize(openness); });
        }
        const int shown_rows = std::min(rows, line_rows);
        line_origin = QPointF(left, top + (bottom - top - step * shown_rows) / 2 + 12 * (1 - t));
        p.save();
        p.setClipRect(QRectF(left, top - 2, text_width, bottom - top + 4));
        p.setOpacity(t);
        {
            const ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
            ReaderUi::WordMark::Draw(p, RowsOf(mark_first, mark_last), settings.WordMark(),
                                     ReaderUi::WordMark::ColourOf(settings.WordMarkColour(), look.accent), false, -3);
        }
        p.setPen(look.ink);
        line_layout->draw(&p, line_origin);
        p.restore();
    }
}

int CompanionWindow::LayOutLine(double width) {
    // The line's breaks become zero-width spaces: its rows wrap as the bar has room, and every
    // character keeps its place in the session's text, which the lookups count in.
    QString shown = lines.isEmpty() ? QString() : lines.first().text;
    shown.replace(QLatin1Char('\n'), QChar(0x200B));
    QFont font = look.line;
    font.setPixelSize(static_cast<int>(std::lround(20 * text)));
    line_layout = std::make_unique<QTextLayout>(shown, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    line_layout->setTextOption(option);
    const double step = 28 * text;
    int rows = 0;
    line_layout->beginLayout();
    for (;;) {
        QTextLine row = line_layout->createLine();
        if (!row.isValid()) {
            break;
        }
        row.setLineWidth(std::max(40.0, width));
        row.setPosition(QPointF(0, rows * step + (step - row.height()) / 2));
        ++rows;
    }
    line_layout->endLayout();
    return rows;
}

int CompanionWindow::OffsetAt(const QPointF& at) const {
    if (!line_layout || shown_line.line.text.isEmpty() || lines.isEmpty() || Progress(line_at, 380) < 1) {
        return -1;
    }
    const QPointF in = at - line_origin;
    const int shown_rows = std::min(line_layout->lineCount(), line_rows);
    for (int i = 0; i < shown_rows; ++i) {
        const QTextLine row = line_layout->lineAt(i);
        if (in.y() < row.y() || in.y() >= row.y() + row.height()) {
            continue;
        }
        if (in.x() < 0 || in.x() >= row.naturalTextWidth()) {
            return -1;
        }
        const int offset = row.xToCursor(in.x(), QTextLine::CursorOnCharacter);
        const bool inside = offset >= row.textStart() && offset < row.textStart() + row.textLength();
        return inside && offset < shown_line.line.text.size() && shown_line.line.text[offset] != QLatin1Char('\n') ? offset : -1;
    }
    return -1;
}

QList<QRectF> CompanionWindow::RowsOf(int first, int last) const {
    QList<QRectF> rows;
    if (!line_layout || first < 0) {
        return rows;
    }
    const int end = std::min<int>(last + 1, line_layout->text().size());
    for (int i = 0; i < line_layout->lineCount(); ++i) {
        const QTextLine row = line_layout->lineAt(i);
        const int from = std::max(first, row.textStart());
        const int to = std::min(end, row.textStart() + row.textLength());
        if (from < to) {
            const qreal x1 = row.cursorToX(from), x2 = row.cursorToX(to);
            rows.append(QRectF(line_origin.x() + x1, line_origin.y() + row.y(), x2 - x1, row.height()));
        }
    }
    return rows;
}

bool CompanionWindow::LookUpAt(int offset, bool quiet) {
    // Not when hidden: a pointer move that was queued while the game stopped arrives after the
    // window is gone, and its popup would have nothing left to close it.
    if (!isVisible() || offset < 0 || offset >= shown_line.line.text.size()) {
        return false;
    }
    const QList<QRectF> rows = RowsOf(offset, offset + ReaderApp::CharCountAt(shown_line.line.text, offset) - 1);
    if (rows.isEmpty()) {
        return false;
    }
    lookups->Lookup(shown_line, offset, ReaderUi::LookupFlow::Anchor::OfWindow(this, QRect(0, 0, width(), Bar()), rows.first().left()), quiet);
    return true;
}

void CompanionWindow::PaintFigures(QPainter& p, const QRectF& area) {
    // Time read, characters and characters per hour as the statistics count them, and the cards
    // made: the characters count up to a new figure, the cards' figure lights as one is made.
    const QRectF pause_area(area.right() - Pad - ButtonSize, area.center().y() - ButtonSize / 2.0, ButtonSize, ButtonSize);
    const double right = actions.pause ? pause_area.left() - 16 : area.right() - Pad;
    const double column = (right - (Pad + 4)) / 4;
    const qint64 shown_count = count_from + std::llround((count_to - count_from) * Progress(count_at, 700));
    struct Figure {
        QString label, value;
        QColor label_ink, value_ink;
    };
    const bool paused = info.paused && info.active_ms >= 0;
    const double lit = 1 - Progress(card_at, 1300);
    QColor cards_ink = look.ink;
    if (lit > 0) {
        cards_ink = QColor::fromRgbF(look.ink.redF() + (look.accent.redF() - look.ink.redF()) * lit,
                                     look.ink.greenF() + (look.accent.greenF() - look.ink.greenF()) * lit,
                                     look.ink.blueF() + (look.accent.blueF() - look.ink.blueF()) * lit);
    }
    // Paused, the whole row is in amber: nothing read now is counted.
    const QColor label_ink = paused ? Faint(Amber(), Light(look.ground) ? 1 : 0.8) : look.muted;
    const QColor value_ink = paused ? Amber() : look.ink;
    if (paused) {
        p.fillRect(QRectF(0, area.top(), width(), area.height() - 1), Faint(Amber(), 0.1));
    }
    const Figure figures[] = {
        {paused ? QStringLiteral("PAUSED") : QStringLiteral("TIME READ"), info.active_ms >= 0 ? ReadTime(info.active_ms) : QStringLiteral("-"),
         paused ? Amber() : look.muted, value_ink},
        {QStringLiteral("CHARACTERS"), Count(shown_count), label_ink, value_ink},
        {QStringLiteral("PER HOUR"), Speed(info.per_hour), label_ink, value_ink},
        {cards.size() == 1 ? QStringLiteral("CARD") : QStringLiteral("CARDS"), Count(cards.size()), paused ? label_ink : lit > 0 ? cards_ink : look.muted,
         paused ? value_ink : cards_ink},
    };
    const QFont label_font = look.font(2, 10, 0.16);
    const QFont value_font = look.font(0, 25, 0.02);
    double x = Pad + 4;
    for (const Figure& one : figures) {
        p.setFont(label_font);
        p.setPen(one.label_ink);
        p.drawText(QRectF(x, area.top() + 12, column - 8, 14), Qt::AlignLeft | Qt::AlignVCenter, one.label);
        p.setFont(value_font);
        p.setPen(one.value_ink);
        p.drawText(QRectF(x, area.top() + 28, column - 8, 30), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetricsF(value_font).elidedText(one.value, Qt::ElideRight, column - 8));
        x += column;
    }
    if (actions.pause) {
        IconButton(p, pause_area, paused ? 6 : 5, QStringLiteral("pause"), [this] {
            actions.pause();
            Tick();
        }, false, paused ? Amber() : QColor());
    }
    p.fillRect(QRectF(0, area.bottom() - 1, width(), 1), look.rule);
}

void CompanionWindow::PaintBody(QPainter& p, double shown) {
    if (shown <= 0) {
        return;
    }
    p.setOpacity(shown);
    p.translate(0, -24 * (1 - shown));
    PaintFigures(p, QRectF(0, Head(), width(), FiguresHeight));
    const QRectF tabs(0, Head() + FiguresHeight, width(), TabsHeight);
    double x = Pad;
    QRectF chosen_tab;
    p.setFont(look.font(2, 11, 0.16));
    const QFontMetricsF metrics(p.font());
    for (const Tab one : Tabs()) {
        const QString label = TabLabel(one);
        const QRectF area(x, tabs.top(), metrics.horizontalAdvance(label) + 28, TabsHeight);
        const bool on = one == tab;
        const QString hit = QStringLiteral("tab:") + label.toLower();
        p.setPen(on || hovered == hit ? look.ink : look.muted);
        p.drawText(area.adjusted(0, 2, 0, 0), Qt::AlignCenter, label);
        if (on) {
            chosen_tab = area;
        }
        hits.push_back({area, hit, [this, one] { SetTab(one); }});
        x += area.width() + 2;
    }
    // The chosen tab's mark slides from the tab before.
    if (chosen_tab.isValid()) {
        if (mark_x < 0) {
            mark_x = mark_from_x = chosen_tab.left();
            mark_w = mark_from_w = chosen_tab.width();
        } else if (std::abs(chosen_tab.left() - mark_x) > 0.5 || std::abs(chosen_tab.width() - mark_w) > 0.5) {
            const double t = Progress(mark_at, 260);
            mark_from_x += (mark_x - mark_from_x) * t;
            mark_from_w += (mark_w - mark_from_w) * t;
            mark_x = chosen_tab.left();
            mark_w = chosen_tab.width();
            mark_at = clock.elapsed();
            Animate(280);
        }
        const double t = Progress(mark_at, 260);
        p.fillRect(QRectF(mark_from_x + (mark_x - mark_from_x) * t, tabs.bottom() - 2, mark_from_w + (mark_w - mark_from_w) * t, 2), look.accent);
    }
    p.fillRect(QRectF(0, tabs.bottom(), width(), 1), look.rule);

    const QRectF foot(0, open_height - FootHeight, width(), FootHeight);
    const QRectF content = ContentArea();
    p.save();
    p.setClipRect(content.adjusted(-18, 0, 18, 0), Qt::IntersectClip);
    switch (tab) {
    case Backlog:
        PaintBacklog(p, content);
        break;
    case Cards:
        PaintCards(p, content);
        break;
    case Source:
        PaintSource(p, content);
        break;
    case Guide:
        PaintGuide(p, content);
        break;
    case Menu:
        PaintMenu(p, content);
        break;
    }
    p.restore();

    // The foot: the layer and the library.
    p.fillRect(foot, look.raised);
    p.fillRect(QRectF(0, foot.top(), width(), 1), look.rule);
    const double by = foot.top() + (FootHeight - 32) / 2;
    QFont small = look.font(2, 11, 0.12);
    const QFontMetricsF fm(small);
    double fx = Pad;
    if (actions.set_layer) {
        const bool on = actions.layer_on && actions.layer_on();
        const QString word = actions.layer_label.isEmpty() ? QStringLiteral("LAYER") : actions.layer_label;
        const QString label = word + QLatin1Char('\t') + (on ? QStringLiteral("ON") : QStringLiteral("OFF"));
        const double w = fm.horizontalAdvance(word + QStringLiteral(" OFF")) + 32;
        Button(p, QRectF(fx, by, w, 32), label, QStringLiteral("layer"), [this, on] {
            actions.set_layer(!on);
            update();
        });
        fx += w + 8;
    }
    // The text's size: smaller, the size now, larger.
    {
        const QString size = QStringLiteral("TEXT\t%1%").arg(std::lround(text * 100));
        const double sw = fm.horizontalAdvance(QStringLiteral("TEXT 175%")) + 26;
        Button(p, QRectF(fx, by, 32, 32), QString(QChar(0x2212)), QStringLiteral("text-smaller"), [this] { StepText(-1); });
        Button(p, QRectF(fx + 32 - 1, by, sw, 32), size, QStringLiteral("text-size"), {});
        Button(p, QRectF(fx + 32 + sw - 2, by, 32, 32), QStringLiteral("+"), QStringLiteral("text-larger"), [this] { StepText(1); });
    }
    // With the library in front, the way back to the game. None beside a console's game, which
    // plays in the program's own window.
    const bool library_shown = actions.library_shown && actions.library_shown() && actions.back_to_game;
    if (library_shown || actions.library) {
        const QString library_label = library_shown ? QStringLiteral("BACK TO GAME") : QStringLiteral("LIBRARY");
        const double lw = fm.horizontalAdvance(library_label) + 26;
        const QRectF library(width() - Pad - lw, by, lw, 32);
        Button(p, library, library_label, QStringLiteral("library"), [this, library_shown] {
            if (library_shown) {
                actions.back_to_game();
            } else if (actions.library) {
                actions.library();
            }
            update();
        }, library_shown);
    }
}

void CompanionWindow::PaintBacklog(QPainter& p, const QRectF& area) {
    if (backlog_view != nullptr) {
        scroll_max = 0;
        if (!backlog_view->isVisible() && backlog_view->width() > 0) {
            p.drawPixmap(area.topLeft(), backlog_view->grab());
        }
        return;
    }
    if (lines.isEmpty()) {
        p.setFont(look.font(2, 11, 0.16));
        p.setPen(look.muted);
        p.drawText(area.adjusted(0, 28, 0, 0), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("NO LINES YET"));
        scroll_max = 0;
        return;
    }
    QFont who = look.line;
    who.setPixelSize(static_cast<int>(std::lround(12 * this->text)));
    QFont text = look.line;
    text.setPixelSize(static_cast<int>(std::lround(16 * this->text)));
    const QFontMetricsF tm(text);
    const double text_left = area.left() + 92 + 12, text_width = area.right() - text_left;
    const double step = std::ceil(16 * this->text * 1.55);
    double y = area.top() + 6 - scroll, total = 6;
    for (const Line& line : lines) {
        const QStringList rows = Wrapped(QString(line.text).replace(QLatin1Char('\n'), QString()), text, text_width, 6);
        const double h = 11 + step * std::max<qsizetype>(1, rows.size()) + 11;
        if (y + h >= area.top() && y <= area.bottom()) {
            p.setFont(who);
            p.setPen(look.muted);
            p.drawText(QRectF(area.left(), y + 11 + 3, 92, step), Qt::AlignLeft | Qt::AlignTop,
                       QFontMetricsF(who).elidedText(line.speaker, Qt::ElideRight, 92));
            p.setFont(text);
            p.setPen(look.ink);
            double ry = y + 11;
            for (const QString& row : rows) {
                p.drawText(QRectF(text_left, ry, text_width, step), Qt::AlignLeft | Qt::AlignVCenter, row);
                ry += step;
            }
            p.fillRect(QRectF(area.left(), y + h - 1, area.width(), 1), Faint(look.rule, 0.55));
        }
        y += h;
        total += h;
    }
    scroll_max = std::max(0.0, total - area.height());
}

void CompanionWindow::PaintCards(QPainter& p, const QRectF& area) {
    // Each card: its picture, its word and reading with the time it was made, and its whole line
    // with the word marked in the accent.
    double y = area.top() + 6 - scroll;
    QFont word = look.line;
    word.setPixelSize(static_cast<int>(std::lround(19 * text)));
    word.setWeight(QFont::Bold);
    QFont reading = look.line;
    reading.setPixelSize(static_cast<int>(std::lround(13 * text)));
    QFont sentence = look.line;
    sentence.setPixelSize(static_cast<int>(std::lround(15 * text)));
    const QFont mono = look.font(2, 11, 0.1);
    if (cards.isEmpty()) {
        p.setFont(look.font(2, 11, 0.16));
        p.setPen(look.muted);
        p.drawText(area.adjusted(0, 28, 0, 0), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("NO CARDS YET"));
    }
    const double pad = 14;
    const double picture_width = CardPictureWidth * std::min(text, 1.3);
    for (const Card& card : cards) {
        const bool pictured = !card.picture.isNull();
        const QSizeF picture_size = pictured ? QSizeF(card.picture.size()) / card.picture.devicePixelRatio() : QSizeF();
        const double picture_height = pictured ? std::min(picture_width * picture_size.height() / std::max(1.0, picture_size.width()), picture_width) : 0;
        const double left = area.left() + (pictured ? picture_width + 16 : 0);
        const double width = area.right() - left;
        // The line, laid out to the width with the word marked.
        QTextLayout layout(card.sentence, sentence);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        if (card.first >= 0 && card.length > 0 && card.first < card.sentence.size()) {
            QTextLayout::FormatRange marked;
            marked.start = card.first;
            marked.length = std::min(card.length, static_cast<int>(card.sentence.size()) - card.first);
            marked.format.setForeground(look.accent);
            marked.format.setBackground(Faint(look.accent, 0.18));
            layout.setFormats({marked});
        }
        const double leading = std::ceil(sentence.pixelSize() * 0.35);
        double line_y = 0;
        layout.beginLayout();
        for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(width);
            line.setPosition(QPointF(0, line_y));
            line_y += line.height() + leading;
        }
        layout.endLayout();
        const double head_height = std::ceil(QFontMetricsF(word).height()) + 6;
        const double h = pad + std::max(picture_height, head_height + line_y) + pad;
        const QRectF r(area.left(), y, area.width(), h);
        if (r.bottom() >= area.top() && r.top() <= area.bottom()) {
            if (pictured) {
                const QRectF frame(area.left(), r.top() + pad, picture_width, picture_height);
                p.save();
                p.setClipRect(frame);
                p.drawPixmap(frame, card.picture, QRectF(QPointF(0, 0), QSizeF(card.picture.size())));
                p.restore();
                p.setPen(QPen(look.rule, 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(frame.adjusted(0.5, 0.5, -0.5, -0.5));
            }
            // The head: the word and its reading (a sentence card says so), the time at the right.
            const QString when = Elapsed(card.at);
            p.setFont(mono);
            const double tw = QFontMetricsF(mono).horizontalAdvance(when) + 2;
            p.setPen(look.muted);
            p.drawText(QRectF(r.right() - tw, r.top() + pad, tw, head_height), Qt::AlignRight | Qt::AlignVCenter, when);
            double x = left;
            const double head_right = r.right() - tw - 12;
            if (card.expression.isEmpty()) {
                p.setFont(look.font(2, 11, 0.16));
                p.setPen(look.muted);
                p.drawText(QRectF(x, r.top() + pad, head_right - x, head_height), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("SENTENCE CARD"));
            } else {
                p.setFont(word);
                p.setPen(look.ink);
                const double ww = std::min(QFontMetricsF(word).horizontalAdvance(card.expression) + 2, head_right - x);
                p.drawText(QRectF(x, r.top() + pad, ww, head_height), Qt::AlignLeft | Qt::AlignVCenter,
                           QFontMetricsF(word).elidedText(card.expression, Qt::ElideRight, ww));
                x += ww + 10;
                if (!card.reading.isEmpty() && x < head_right) {
                    p.setFont(reading);
                    p.setPen(look.muted);
                    p.drawText(QRectF(x, r.top() + pad, head_right - x, head_height), Qt::AlignLeft | Qt::AlignVCenter,
                               QFontMetricsF(reading).elidedText(card.reading, Qt::ElideRight, head_right - x));
                }
            }
            p.setPen(Faint(look.ink, 0.85));
            layout.draw(&p, QPointF(left, r.top() + pad + head_height));
            p.fillRect(QRectF(r.left(), r.bottom() - 1, r.width(), 1), Faint(look.rule, 0.55));
        }
        y += h;
    }
    const QFontMetricsF fm(look.font(2, 11, 0.14));
    const double bw = fm.horizontalAdvance(QStringLiteral("UNDO LAST CARD")) + 28;
    const QRectF undo(area.right() - bw, std::max(y + 14, area.top() + 14), bw, 34);
    if (actions.undo && !cards.isEmpty()) {
        Button(p, undo, QStringLiteral("UNDO LAST CARD"), QStringLiteral("undo"), [this] { actions.undo(); });
    }
    scroll_max = std::max(0.0, undo.bottom() + 14 + scroll - area.bottom());
}

void CompanionWindow::PaintNotice(QPainter& p, const QRectF& area) {
    p.fillRect(area, look.ink);
    p.setFont(look.font(2, 15, 0.03));
    p.setPen(look.ground);
    p.drawText(QRectF(18, area.top() + 12, area.width() - 36, 24), Qt::AlignLeft | Qt::AlignVCenter, info.notice);
    const QFont face = look.font(2, 11, 0.14);
    double x = 18;
    for (const bool yes : {true, false}) {
        const QString& label = yes ? info.notice_yes : info.notice_no;
        const QString hit = yes ? QStringLiteral("notice:yes") : QStringLiteral("notice:no");
        const QRectF button(x, area.top() + 48, QFontMetricsF(face).horizontalAdvance(label) + 32, 36);
        const bool on = hovered == hit;
        if (yes) {
            p.fillRect(button, on ? Faint(look.ground, 0.86) : look.ground);
        } else {
            p.setBrush(on ? QBrush(Faint(look.ground, 0.12)) : QBrush(Qt::NoBrush));
            p.setPen(QPen(look.ground, 1));
            p.drawRect(button.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        p.setFont(face);
        p.setPen(yes ? look.ink : look.ground);
        p.drawText(button, Qt::AlignCenter, label);
        hits.push_back({button, hit, [this, yes] {
                            if (actions.answer) {
                                actions.answer(yes);
                            }
                        }});
        x = button.right() + 10;
    }
}

void CompanionWindow::PaintSource(QPainter& p, const QRectF& area) {
    double y = area.top() + 12 - scroll;
    if (info.way != Info::OneWay && actions.read_by) {
        // OCR or a text hook: two halves of one frame, the one in use filled.
        const QRectF both(area.left(), y, area.width(), 42);
        p.setFont(look.font(2, 12, 0.12));
        for (const bool hook : {false, true}) {
            const QRectF half(both.left() + (hook ? both.width() / 2 : 0), y, both.width() / 2, both.height());
            const bool on = (info.way == Info::ByHook) == hook;
            const QString hit = hook ? QStringLiteral("way:hook") : QStringLiteral("way:ocr");
            if (on || hovered == hit) {
                p.fillRect(half, on ? look.ink : Faint(look.ink, 0.08));
            }
            p.setPen(on ? look.ground : look.ink);
            p.drawText(half, Qt::AlignCenter, hook ? QStringLiteral("TEXT HOOK") : QStringLiteral("OCR"));
            hits.push_back({half.intersected(area), hit, [this, hook, on] {
                                if (!on) {
                                    actions.read_by(hook);
                                }
                            }});
        }
        p.setPen(QPen(look.muted, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(both.adjusted(0.5, 0.5, -0.5, -0.5));
        y += both.height() + 14;
    }
    const QFont body = look.font(2, 13, 0.02);
    const QFontMetricsF fm(body);
    p.setFont(body);
    const QFont button_font = look.font(2, 11, 0.14);
    for (const auto& [label, value] : info.rows) {
        const auto change = std::find_if(actions.changes.cbegin(), actions.changes.cend(), [&](const Actions::Change& one) { return one.row == label; });
        const auto press_now = std::find_if(info.presses.cbegin(), info.presses.cend(), [&](const Info::Press& one) { return one.row == label; });
        const bool can = change != actions.changes.cend();
        if (!can && press_now != info.presses.cend()) {
            const double span = QFontMetricsF(button_font).horizontalAdvance(press_now->button) + 28, left_room = area.width() - 134 - span;
            p.setFont(body);
            p.setPen(look.muted);
            p.drawText(QRectF(area.left(), y, 120, 30), Qt::AlignLeft | Qt::AlignVCenter, value.isEmpty() ? QString() : label);
            p.setPen(look.ink);
            p.drawText(QRectF(area.left() + 120, y, left_room, 30), Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(value, Qt::ElideMiddle, left_room));
            Button(p, QRectF(area.right() - span, y, span, 30), press_now->button, QStringLiteral("press:") + press_now->button.toLower(), press_now->act);
            y += 40;
            continue;
        }
        const double tall = can ? 30 : 22;
        const bool wanted = can && info.state == Info::Waiting && !change->waiting.isEmpty();
        const QString press = !can ? QString() : wanted ? change->waiting : change->button;
        const double button = can ? QFontMetricsF(button_font).horizontalAdvance(press) + 28 : 0;
        const double room = area.width() - 120 - (can ? button + 14 : 0);
        p.setFont(body);
        p.setPen(look.muted);
        p.drawText(QRectF(area.left(), y, 120, tall), Qt::AlignLeft | Qt::AlignVCenter, label);
        p.setPen(look.ink);
        p.drawText(QRectF(area.left() + 120, y, room, tall), Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(value, Qt::ElideMiddle, room));
        if (can) {
            Button(p, QRectF(area.right() - button, y, button, tall), press, QStringLiteral("change:") + label.toLower(), [this, one = *change] {
                if (!one.options) {
                    changing.clear();
                    one.act();
                    return;
                }
                changing = changing == one.row ? QString() : one.row;
                AskOptions();
                update();
            }, wanted && changing != label);
        }
        y += tall + 10;
        if (!can || changing != label) {
            continue;
        }
        // What it can be set to, listed under the row; the one in use is marked.
        constexpr double RowH = 34;
        if (options.isEmpty()) {
            p.setFont(body);
            p.setPen(look.muted);
            p.drawText(QRectF(area.left() + 120, y, area.width() - 120, RowH), Qt::AlignLeft | Qt::AlignVCenter, change->none);
            y += RowH;
        }
        for (int i = 0; i < options.size(); ++i) {
            const Actions::Option& option = options[i];
            const QRectF r(area.left() + 106, y, area.width() - 106, RowH);
            const QString hit = QStringLiteral("option:%1").arg(i);
            if (hovered == hit) {
                p.fillRect(r, Faint(look.ink, 0.06));
            }
            const double inset = option.tick ? 28 : 0;
            if (option.tick) {
                const QRectF box(r.left() + 14.5, r.center().y() - 7.5, 15, 15);
                p.setPen(QPen(option.chosen ? look.ink : look.muted, 1));
                p.setBrush(option.chosen ? QBrush(look.ink) : QBrush(Qt::NoBrush));
                p.drawRect(box);
                if (option.chosen) {
                    p.save();
                    p.setRenderHint(QPainter::Antialiasing);
                    p.setPen(QPen(look.ground, 2));
                    p.setBrush(Qt::NoBrush);
                    p.drawPolyline(QPolygonF{{box.left() + 3.4, box.top() + 7.8}, {box.left() + 6.3, box.top() + 10.7}, {box.left() + 11.6, box.top() + 4.6}});
                    p.restore();
                }
                p.setBrush(Qt::NoBrush);
            } else if (option.chosen) {
                p.fillRect(QRectF(r.left(), r.top() + 6, 3, r.height() - 12), look.accent);
            }
            p.setFont(body);
            const double side = option.side.isEmpty() ? 0 : std::min(fm.horizontalAdvance(option.side) + 2, r.width() * 0.5);
            const double left = r.width() - 28 - inset - (side > 0 ? side + 14 : 0);
            p.setPen(look.muted);
            p.drawText(QRectF(r.right() - 14 - side, r.top(), side, RowH), Qt::AlignRight | Qt::AlignVCenter, fm.elidedText(option.side, Qt::ElideMiddle, side));
            p.setPen(look.ink);
            p.drawText(QRectF(r.left() + 14 + inset, r.top(), left, RowH), Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(option.label, Qt::ElideMiddle, left));
            p.fillRect(QRectF(r.left(), r.bottom() - 1, r.width(), 1), Faint(look.rule, 0.55));
            hits.push_back({r.intersected(area), hit, [this, act = option.act, stays = option.tick] {
                if (!stays) {
                    changing.clear();
                }
                update();
                if (act) {
                    act();
                }
                if (stays) {
                    AskOptions();
                }
            }});
            y += RowH;
        }
        y += 10;
    }
    y += 6;
    // What the source said last, as a log.
    const QFont small = look.font(2, 12, 0);
    const QFontMetricsF sm(small);
    const QStringList said_rows = info.said.mid(std::max<qsizetype>(0, info.said.size() - 9));
    const double box_h = 24 + std::max<qsizetype>(1, said_rows.size()) * 20.4;
    const QRectF box(area.left(), y, area.width(), box_h);
    p.setPen(QPen(look.rule, 1));
    p.setBrush(look.raised);
    p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
    p.setFont(small);
    p.setPen(Faint(look.ink, 0.8));
    double ly = box.top() + 12;
    if (said_rows.isEmpty()) {
        p.setPen(look.muted);
        p.drawText(QRectF(box.left() + 14, ly, box.width() - 28, 20.4), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Nothing said yet"));
    }
    for (const QString& row : said_rows) {
        p.drawText(QRectF(box.left() + 14, ly, box.width() - 28, 20.4), Qt::AlignLeft | Qt::AlignVCenter, sm.elidedText(row, Qt::ElideRight, box.width() - 28));
        ly += 20.4;
    }
    y = box.bottom() + 14;
    const QFontMetricsF bm(look.font(2, 11, 0.14));
    double bx = area.right();
    if (actions.stop) {
        const QString label = actions.stop_label.isEmpty() ? QStringLiteral("STOP") : actions.stop_label;
        const double w = bm.horizontalAdvance(label) + 28;
        bx -= w;
        Button(p, QRectF(bx, y, w, 34), label, QStringLiteral("stop"), [this] { actions.stop(); }, false, Red());
        bx -= 8;
    }
    if (actions.restart) {
        const QString label = actions.restart_label.isEmpty() ? QStringLiteral("RESTART") : actions.restart_label;
        const double w = bm.horizontalAdvance(label) + 28;
        bx -= w;
        Button(p, QRectF(bx, y, w, 34), label, QStringLiteral("restart"), [this] { actions.restart(); });
    }
    scroll_max = std::max(0.0, y + 34 + 14 + scroll - area.bottom());
}

void CompanionWindow::AskOptions() {
    options.clear();
    for (const Actions::Change& one : actions.changes) {
        if (one.row == changing && one.options) {
            options = one.options();
        }
    }
}

void CompanionWindow::PaintGuide(QPainter& p, const QRectF& area) {
    double y = area.top() + 16 - scroll;
    p.setFont(look.font(2, 11, 0.16));
    p.setPen(look.muted);
    if (guide_steps.isEmpty()) {
        p.drawText(QRectF(area.left(), y, area.width(), 24), Qt::AlignLeft | Qt::AlignVCenter,
                   guide_asking || guide_said.isEmpty() ? QStringLiteral("LOADING GUIDE…") : guide_said.toUpper());
        scroll_max = 0;
        return;
    }
    // The section, and how much of it is done at its right.
    const double said_width = QFontMetricsF(p.font()).horizontalAdvance(guide_said) + 4;
    p.drawText(QRectF(area.right() - said_width, y, said_width, 20), Qt::AlignRight | Qt::AlignVCenter, guide_said);
    QFont head = look.line;
    head.setPixelSize(static_cast<int>(std::lround(15 * text)));
    head.setWeight(QFont::Bold);
    p.setFont(head);
    p.setPen(look.ink);
    const double head_width = std::max(0.0, area.width() - said_width - 16);
    p.drawText(QRectF(area.left(), y, head_width, 20), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetricsF(head).elidedText(guide_head, Qt::ElideRight, head_width));
    y += 32;
    // Each step: what to do, then its note, smaller and muted; each wrapped in full.
    QFont body = look.line;
    body.setPixelSize(static_cast<int>(std::lround(15 * text)));
    QFont small = look.line;
    small.setPixelSize(static_cast<int>(std::lround(13 * text)));
    const double body_step = std::ceil(QFontMetricsF(body).height() * 1.3);
    const double small_step = std::ceil(QFontMetricsF(small).height() * 1.3);
    const double text_left = area.left() + 34, text_width = area.width() - 34;
    int next = -1;
    for (int i = 0; i < guide_steps.size() && next < 0; ++i) {
        next = guide_steps[i].done ? -1 : i;
    }
    // Headings as the guide's page has them: each part of the section over its first step, and
    // the place in the game (a room, a shop) over the first step done there.
    QFont group_font = look.line;
    group_font.setPixelSize(static_cast<int>(std::lround(16 * text)));
    group_font.setWeight(QFont::Bold);
    QFont place = look.line;
    place.setPixelSize(static_cast<int>(std::lround(13 * text)));
    place.setWeight(QFont::DemiBold);
    const double group_height = std::ceil(QFontMetricsF(group_font).height()) + 20;
    const double place_height = std::ceil(QFontMetricsF(place).height()) + 14;
    const auto heading = [&](const QString& words, const QFont& font, const QColor& ink, double height) {
        if (y + height >= area.top() && y <= area.bottom()) {
            p.setFont(font);
            p.setPen(ink);
            p.drawText(QRectF(area.left(), y, area.width(), height - 4), Qt::AlignLeft | Qt::AlignBottom,
                       QFontMetricsF(font).elidedText(words, Qt::ElideRight, area.width()));
        }
        y += height;
    };
    for (int i = 0; i < guide_steps.size(); ++i) {
        const Step& one = guide_steps[i];
        const bool new_group = i == 0 || guide_steps[i - 1].group != one.group;
        if (!one.group.isEmpty() && new_group) {
            heading(one.group, group_font, look.ink, group_height);
        }
        if (!one.where.isEmpty() && (new_group || guide_steps[i - 1].where != one.where)) {
            heading(one.where, place, look.accent, place_height);
        }
        const QStringList rows = Wrapped(one.text, body, text_width, 40);
        const QStringList notes = Wrapped(one.note, small, text_width, 40);
        const double h = 10 + body_step * std::max<qsizetype>(1, rows.size()) + (notes.isEmpty() ? 0 : 4 + small_step * notes.size()) + 10;
        const QRectF r(area.left(), y, area.width(), h);
        if (r.bottom() >= area.top() && r.top() <= area.bottom()) {
            const QString hit = QStringLiteral("step:%1").arg(i);
            if (i == next) {
                p.fillRect(QRectF(r.left() - 18, r.top(), 3, r.height()), look.accent);
            }
            const QRectF box(r.left(), r.top() + 10 + (body_step - 14) / 2, 14, 14);
            p.setPen(QPen(one.done ? look.accent : hovered == hit ? look.ink : Edge(look.rule, 2.2), 1.2));
            p.setBrush(one.done ? look.accent : Qt::transparent);
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
            if (one.done) {
                QPen tick(look.ground, 1.8);
                tick.setCapStyle(Qt::RoundCap);
                p.setPen(tick);
                p.drawPolyline(QList<QPointF>{box.topLeft() + QPointF(3.2, 7.2), box.topLeft() + QPointF(6, 10), box.topLeft() + QPointF(11, 4.2)});
            }
            double ry = r.top() + 10;
            p.setFont(body);
            p.setPen(one.done ? look.muted : look.ink);
            for (const QString& row : rows) {
                p.drawText(QRectF(text_left, ry, text_width, body_step), Qt::AlignLeft | Qt::AlignVCenter, row);
                ry += body_step;
            }
            if (!notes.isEmpty()) {
                ry += 4;
                p.setFont(small);
                p.setPen(one.done ? Faint(look.muted, 0.7) : look.muted);
                for (const QString& row : notes) {
                    p.drawText(QRectF(text_left, ry, text_width, small_step), Qt::AlignLeft | Qt::AlignVCenter, row);
                    ry += small_step;
                }
            }
            p.fillRect(QRectF(r.left(), r.bottom() - 1, r.width(), 1), Faint(look.rule, 0.55));
            // Only the part in the tab: a row scrolled under the tabs or the bar is not theirs to take.
            hits.push_back({r.intersected(area), hit, [this, i] { TickStep(i); }});
        }
        y += h;
    }
    scroll_max = std::max(0.0, y + 12 + scroll - area.bottom());
}

void CompanionWindow::PaintMenu(QPainter& p, const QRectF& area) {
    // The Game menu's rows, as its list: the row under the pointer marked in the accent, a row
    // that opens the settings pages with a chevron.
    const QList<Actions::Row> rows = actions.menu ? actions.menu() : QList<Actions::Row>{};
    const double row_h = 50;
    double y = area.top() + 8 - scroll;
    const QFont label_font = look.font(0, 15, 0.08);
    for (int i = 0; i < rows.size(); ++i) {
        const Actions::Row& row = rows[i];
        const QRectF r(area.left(), y, area.width(), row_h);
        const QString hit = QStringLiteral("menu:") + row.label.toLower();
        if (r.bottom() >= area.top() && r.top() <= area.bottom()) {
            const bool over = hovered == hit;
            if (over) {
                p.fillRect(r, Faint(look.ink, 0.05));
                p.fillRect(QRectF(r.left() - 18, r.top() + 8, 3, r.height() - 16), look.accent);
            }
            p.setFont(label_font);
            p.setPen(over ? look.ink : Faint(look.ink, 0.88));
            p.drawText(r.adjusted(14, 0, -48, 0), Qt::AlignLeft | Qt::AlignVCenter, row.label.toUpper());
            if (row.page) {
                QPainterPath chevron;
                const QPointF c(r.right() - 22, r.center().y());
                chevron.moveTo(c + QPointF(-3, -6));
                chevron.lineTo(c + QPointF(3, 0));
                chevron.lineTo(c + QPointF(-3, 6));
                QPen pen(over ? look.accent : look.muted, 1.7);
                pen.setCapStyle(Qt::RoundCap);
                pen.setJoinStyle(Qt::RoundJoin);
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
                p.drawPath(chevron);
            }
            p.fillRect(QRectF(r.left(), r.bottom() - 1, r.width(), 1), Faint(look.rule, 0.55));
            hits.push_back({r.intersected(area), hit, row.act});
        }
        y += row_h;
    }
    scroll_max = std::max(0.0, y + 8 + scroll - area.bottom());
}

// ---- The pointer ----

int CompanionWindow::EdgesAt(const QPointF& at) const {
    constexpr double Grip = 6;
    int edges = 0;
    if (at.x() < Grip) {
        edges |= 1;
    } else if (at.x() >= width() - Grip) {
        edges |= 2;
    }
    if (open && openness >= 1 && at.y() >= height() - Grip) {
        edges |= 4;
    }
    return edges;
}

void CompanionWindow::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF at = event->position();
    // The edges resize it: the sides its width, the foot its height unfolded.
    if (const int edges = EdgesAt(at); edges != 0) {
        resizing = edges;
        drag_from = event->globalPosition().toPoint();
        resize_origin = geometry();
        if (backlog_view != nullptr) {
            backlog_view->hide(); // drawn as a picture while the size changes
        }
        return;
    }
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (it->area.contains(at)) {
            // A step passing under the pointer while the list scrolls is not ticked.
            if (it->name.startsWith(QStringLiteral("step:")) && clock.elapsed() - wheel_at < 450) {
                return;
            }
            if (it->act) {
                auto act = it->act; // the hits are made again by the next paint
                act();
            }
            return;
        }
    }
    // A word of the line is looked up; anywhere else on the bar moves the window.
    if (const int offset = OffsetAt(event->position()); offset >= 0) {
        LookUpAt(offset);
        return;
    }
    if (at.y() < Bar()) {
        lookups->Close();
        dragging = true;
        drag_from = event->globalPosition().toPoint();
        drag_origin = pos();
    }
}

void CompanionWindow::mouseMoveEvent(QMouseEvent* event) {
    if (dragging) {
        move(drag_origin + event->globalPosition().toPoint() - drag_from);
        return;
    }
    if (resizing != 0) {
        const QPoint moved = event->globalPosition().toPoint() - drag_from;
        const QScreen* screen = QGuiApplication::screenAt(resize_origin.center());
        const QRect free = screen != nullptr ? screen->availableGeometry() : QRect(0, 0, 4096, 4096);
        QRect r = resize_origin;
        if ((resizing & 1) != 0) {
            r.setLeft(std::clamp(r.left() + moved.x(), free.left(), r.right() + 1 - MinWidth));
        }
        if ((resizing & 2) != 0) {
            r.setRight(std::clamp(r.right() + moved.x(), r.left() + MinWidth - 1, free.right()));
        }
        if ((resizing & 4) != 0) {
            r.setBottom(std::clamp(r.bottom() + moved.y(), r.top() + MinOpenHeight() - 1, free.bottom()));
            open_height = r.height();
        }
        open_width = r.width();
        setGeometry(r);
        update();
        return;
    }
    if (const int edges = EdgesAt(event->position()); edges != 0) {
        setCursor(edges == 4 ? Qt::SizeVerCursor
                  : (edges & 4) == 0 ? Qt::SizeHorCursor
                  : (edges & 1) != 0 ? Qt::SizeBDiagCursor
                                     : Qt::SizeFDiagCursor);
        if (!hovered.isEmpty()) {
            hovered.clear();
            update();
        }
        return;
    }
    QString over;
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (it->area.contains(event->position())) {
            over = it->name;
            break;
        }
    }
    setCursor(over.isEmpty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
    if (over != hovered) {
        hovered = over;
        update();
    }
    // A word of the line under the pointer is looked up at once, as over a game's text; the open
    // popup's own word is left alone, and so is where the popup just was.
    const int offset = over.isEmpty() ? OffsetAt(event->position()) : -1;
    const bool on_word = offset >= 0 && offset >= mark_first && offset <= mark_last;
    lookups->PointerMoved(on_word);
    if (offset != hovered_offset) {
        hovered_offset = offset;
        const auto* popup = lookups->Popup();
        if (offset >= 0 && !on_word && !lookups->IsAbout(shown_line.backlog_id, offset) &&
            !(popup != nullptr && popup->Covers(ReaderUi::PointerPosition()))) {
            LookUpAt(offset, true);
        }
    }
}

void CompanionWindow::mouseReleaseEvent(QMouseEvent*) {
    if (resizing != 0) {
        resizing = 0;
        bar_y = y();
        PlaceBacklog();
        Keep();
        update();
        return;
    }
    if (dragging) {
        dragging = false;
        // The bar is where it was let go; an unfolded window that now ends below the screen rises.
        bar_y = y();
        Resize(openness);
        Keep();
    }
}

void CompanionWindow::wheelEvent(QWheelEvent* event) {
    // Ctrl and the wheel: the text's size, anywhere over the window.
    if ((event->modifiers() & Qt::ControlModifier) != 0) {
        if (event->angleDelta().y() != 0) {
            StepText(event->angleDelta().y() > 0 ? 1 : -1);
        }
        return;
    }
    if (openness < 1 || event->position().y() < Head() + FiguresHeight + TabsHeight) {
        return;
    }
    wheel_at = clock.elapsed();
    scroll = std::clamp(scroll - event->angleDelta().y() / 120.0 * 48, 0.0, scroll_max);
    update();
}

void CompanionWindow::leaveEvent(QEvent*) {
    hovered_offset = -1;
    lookups->PointerMoved(false);
    if (!hovered.isEmpty()) {
        hovered.clear();
        update();
    }
}

void CompanionWindow::hideEvent(QHideEvent* event) {
    lookups->Close();
    QWidget::hideEvent(event);
}

void CompanionWindow::closeEvent(QCloseEvent* event) {
    // Closed by the system (Alt+F4, the task bar): the reading ends and the library comes back.
    event->ignore();
    lookups->Close();
    if (actions.stop) {
        actions.stop();
    }
}

// ---- For tests ----

QString CompanionWindow::Describe() const {
    QStringList tabs;
    for (const Tab one : Tabs()) {
        tabs.append(TabLabel(one));
    }
    return QStringLiteral("%1, %2x%3, tab %4 of %5; \"%6\" %7; %8 lines, %9 cards, %10 characters; state %11 \"%12\"; layer %13, %14; on top %15%16; text %17%")
        .arg(open ? QStringLiteral("open") : QStringLiteral("bar"))
        .arg(width())
        .arg(height())
        .arg(TabLabel(tab), tabs.join(QLatin1Char('|')), name, source)
        .arg(lines.size())
        .arg(cards.size())
        .arg(characters)
        .arg(info.state)
        .arg(info.words)
        .arg(actions.set_layer ? (actions.layer_on && actions.layer_on() ? QStringLiteral("on") : QStringLiteral("off")) : QStringLiteral("none"))
        .arg(info.active_ms < 0 ? QStringLiteral("no figures")
                                : QStringLiteral("%1 ms read, %2 characters counted, %3 per hour%4")
                                      .arg(info.active_ms)
                                      .arg(info.characters)
                                      .arg(std::llround(info.per_hour))
                                      .arg(info.paused ? QStringLiteral(", paused") : QString()))
        .arg(on_top ? QStringLiteral("yes") : QStringLiteral("no"))
        .arg((actions.explain ? QStringLiteral(", explain") : QString()) + (info.notice.isEmpty() ? QString() : QStringLiteral(", notice \"%1\"").arg(info.notice)))
        .arg(std::lround(text * 100));
}

bool CompanionWindow::LookUpText(const QString& wanted) {
    const int at = wanted.isEmpty() ? -1 : static_cast<int>(shown_line.line.text.indexOf(wanted));
    if (at < 0) {
        return false;
    }
    line_at = -100000; // the line stands where it is drawn at rest
    (void)grab();      // a paint, which lays the line out
    return LookUpAt(at);
}

bool CompanionWindow::Press(const QString& wanted) {
    const QString key = wanted.toLower();
    const bool in_body = key.startsWith(QStringLiteral("tab:")) || key == QStringLiteral("undo") || key == QStringLiteral("layer") ||
                         key == QStringLiteral("pause") || key == QStringLiteral("library") || key == QStringLiteral("stop") ||
                         key == QStringLiteral("restart") || key.startsWith(QStringLiteral("step:")) ||
                         key.startsWith(QStringLiteral("menu:")) || key.startsWith(QStringLiteral("text-")) ||
                         key.startsWith(QStringLiteral("change:")) || key.startsWith(QStringLiteral("option:")) ||
                         key.startsWith(QStringLiteral("press:")) || key.startsWith(QStringLiteral("way:"));
    if (in_body && !open) {
        SetOpen(true, false);
    }
    if (key == QStringLiteral("undo")) {
        SetTab(Cards);
    } else if (key == QStringLiteral("stop") || key == QStringLiteral("restart") || key.startsWith(QStringLiteral("change:")) ||
               key.startsWith(QStringLiteral("press:")) || key.startsWith(QStringLiteral("way:"))) {
        SetTab(Source);
    } else if (key.startsWith(QStringLiteral("menu:"))) {
        SetTab(Menu);
    }
    (void)grab(); // a paint, which places every control
    for (const Hit& hit : hits) {
        if (hit.name == key) {
            auto act = hit.act;
            if (act) {
                act();
            }
            return true;
        }
    }
    return false;
}

} // namespace Home
