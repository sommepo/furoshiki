// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "companion_window.h"

#include <algorithm>
#include <cmath>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSettings>
#include <QTextLayout>
#include <QUrl>
#include <QWheelEvent>
#include "services.h"
#ifndef READER_NO_SAVE_SYNC
#include "guide_window.h"
#endif

namespace Home {

namespace {
constexpr int Pad = 14;
constexpr int CoverW = 64, CoverH = 88;
constexpr int ButtonSize = 40;
constexpr int TabsHeight = 38;
constexpr int FootHeight = 52;
constexpr int FoldMs = 420;

const QColor Green(0x4a, 0xde, 0x80);
const QColor Amber(0xfb, 0xbf, 0x24);
const QColor Red(0xf8, 0x71, 0x71);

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
    const double size = icon == 0 ? 14 : icon == 1 ? 12 : 18;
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
    default: // the chevron
        path.moveTo(6, 9);
        path.lineTo(12, 15);
        path.lineTo(18, 9);
        break;
    }
    p.drawPath(path);
    p.restore();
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
    const QSettings settings;
    // Unfolded at first, unless the screen is too short to hold it (the Steam Deck's desktop:
    // it covered most of the game, 2026-12-03); the user's own choice is kept after.
    const QScreen* screen = QGuiApplication::primaryScreen();
    const bool fits = screen == nullptr || screen->availableGeometry().height() >= OpenHeight + 24;
    open = settings.value(QStringLiteral("companion/open"), fits).toBool();
    on_top = settings.value(QStringLiteral("companion/pin"), true).toBool();
    tab = static_cast<Tab>(std::clamp(settings.value(QStringLiteral("companion/tab"), 0).toInt(), 0, 3));
    openness = open ? 1 : 0;
    setWindowFlag(Qt::WindowStaysOnTopHint, on_top);
    resize(Width, open ? OpenHeight : BarHeight);
}

void CompanionWindow::SetLook(const Look& look_) {
    look = look_;
    update();
}

void CompanionWindow::Begin(const QString& name_, const QPixmap& read, const QString& source_, const Actions& actions_) {
    // The same reading taken up again while this shows (its title chosen in the library, its
    // script reloaded): what was read, the cards and the time stay.
    const bool same = isVisible() && !actions_.title_id.isEmpty() && actions_.title_id == actions.title_id && source_ == source;
    name = name_;
    source = source_;
    actions = actions_;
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
        scroll = 0;
        guide_slug.clear();
        guide_head.clear();
        guide_said.clear();
        guide_steps.clear();
        since.start();
    }
    if (!Tabs().contains(tab)) {
        tab = Backlog;
    }
    info = actions.info ? actions.info() : Info{};
    if (tab == Guide) {
        AskGuide();
    }
    tick.start();
    update();
}

void CompanionWindow::AddLine(const ReaderApp::PresentedLine& presented) {
    const QString text = presented.line.text;
    if (text.trimmed().isEmpty()) {
        return;
    }
    // A page that grew (a game module sends it again with more text) stands where it stood.
    if (!lines.isEmpty() && lines.first().speaker == presented.line.speaker && text.startsWith(lines.first().text) &&
        lines.first().text.size() < text.size()) {
        characters -= lines.first().characters; // counted once, as the longer page
        lines.first().text = text;
        lines.first().characters = presented.accounting.characters;
    } else {
        lines.prepend({presented.line.speaker, text, presented.accounting.characters});
        while (lines.size() > 300) {
            lines.removeLast();
        }
    }
    characters += presented.accounting.characters;
    update();
}

void CompanionWindow::AddCard(const QString& sentence, const QString& expression, const QString& reading) {
    cards.prepend({expression, reading == expression ? QString() : reading, sentence, since.elapsed()});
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
    fold.setStartValue(openness);
    fold.setEndValue(open ? 1.0 : 0.0);
    fold.setDuration(static_cast<int>(FoldMs * std::max(0.35, std::abs((open ? 1.0 : 0.0) - openness))));
    fold.start();
}

void CompanionWindow::Resize(double openness_) {
    openness = openness_;
    const int height = static_cast<int>(std::lround(BarHeight + (OpenHeight - BarHeight) * openness));
    // The bar stays where it is: the window grows and shrinks below it. Where the screen ends
    // before the unfolded window does (the bar left low, under a game's text), it rises by what
    // is missing, and comes back down to the bar's own place as it folds.
    if (bar_y == INT_MIN) {
        bar_y = y();
    }
    int top = bar_y;
    const QScreen* screen = QGuiApplication::screenAt(QPoint(x() + Width / 2, bar_y + BarHeight / 2));
    if (screen != nullptr) {
        const QRect free = screen->availableGeometry();
        top = std::max(free.top(), std::min(top, free.bottom() + 1 - height));
        top = std::min(top, bar_y);
    }
    setGeometry(x(), top, Width, height);
    update();
}

void CompanionWindow::SetTab(Tab tab_) {
    if (!Tabs().contains(tab_)) {
        return;
    }
    tab = tab_;
    scroll = 0;
    if (tab == Guide) {
        AskGuide();
    }
    Keep();
    update();
}

void CompanionWindow::Place() {
    const QSettings settings;
    const QPoint kept(settings.value(QStringLiteral("companion/x"), INT_MIN).toInt(), settings.value(QStringLiteral("companion/y"), INT_MIN).toInt());
    const int height = static_cast<int>(std::lround(BarHeight + (OpenHeight - BarHeight) * openness));
    if (kept.x() != INT_MIN) {
        // Where it was left, if that is still on a screen (the bar at least).
        for (const QScreen* screen : QGuiApplication::screens()) {
            if (screen->availableGeometry().intersects(QRect(kept, QSize(Width, BarHeight)).adjusted(40, 20, -40, -20))) {
                bar_y = kept.y();
                setGeometry(QRect(kept, QSize(Width, BarHeight)));
                Resize(openness);
                return;
            }
        }
    }
    const QScreen* screen = QGuiApplication::primaryScreen();
    const QRect free = screen != nullptr ? screen->availableGeometry() : QRect(0, 0, 1280, 720);
    bar_y = free.top() + 24;
    setGeometry(QRect(QPoint(free.right() - Width - 24, bar_y), QSize(Width, height)));
}

void CompanionWindow::Keep() {
    QSettings settings;
    settings.setValue(QStringLiteral("companion/x"), x());
    settings.setValue(QStringLiteral("companion/y"), bar_y == INT_MIN ? y() : bar_y);
    settings.setValue(QStringLiteral("companion/open"), open);
    settings.setValue(QStringLiteral("companion/pin"), on_top);
    settings.setValue(QStringLiteral("companion/tab"), static_cast<int>(tab));
}

void CompanionWindow::SetOnTop(bool on) {
    on_top = on;
    const bool shown = isVisible();
    setWindowFlag(Qt::WindowStaysOnTopHint, on);
    if (shown) {
        show(); // a change of flags hides a window
    }
    Keep();
    Say(on ? QStringLiteral("Kept on top") : QStringLiteral("Not kept on top"));
}

QList<CompanionWindow::Tab> CompanionWindow::Tabs() const {
    QList<Tab> tabs{Backlog, Cards, Source};
    if (!actions.guide_service.isEmpty() && !actions.game_id.isEmpty()) {
        tabs.append(Guide);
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
        info = actions.info();
    }
    if (!said.isEmpty() && said_at.elapsed() > 3500) {
        said.clear();
    }
    if (tab == Guide && openness > 0 && guide_asked.isValid() && guide_asked.elapsed() > 30000) {
        AskGuide(); // a tick on the phone or the guide's page is seen here
    }
    update();
}

// ---- The guide (the dev line's) ----

void CompanionWindow::AskGuide() {
#ifndef READER_NO_SAVE_SYNC
    if (actions.guide_service.isEmpty() || actions.game_id.isEmpty() || guide_asking) {
        return;
    }
    guide_asking = true;
    guide_asked.start();
    const QString address = actions.guide_service + QStringLiteral("/api/guide?game_id=") + QString::fromLatin1(QUrl::toPercentEncoding(actions.game_id));
    Services::Ask(this, address, QByteArray(), QString(), 20, [this](const Services::Answer& answer) {
        guide_asking = false;
        const GuidePlace place = answer.Ok() ? GuidePlace::Read(answer.body) : GuidePlace{};
        guide_slug = place.slug;
        guide_steps.clear();
        if (place.slug.isEmpty()) {
            guide_head.clear();
            guide_said = answer.Ok() ? QStringLiteral("No guide for this game") : QStringLiteral("Couldn't reach the guide service");
        } else {
            guide_head = place.sub.isEmpty() ? place.section : place.section + QStringLiteral(" · ") + place.sub;
            guide_said = QStringLiteral("%1 OF %2 DONE").arg(place.done).arg(place.total);
            for (const GuidePlace::Step& step : place.steps) {
                guide_steps.append({step.id, GuidePlace::Line(step), step.done});
            }
        }
        update();
    });
#endif
}

void CompanionWindow::TickStep(int index) {
#ifndef READER_NO_SAVE_SYNC
    if (index < 0 || index >= guide_steps.size() || guide_slug.isEmpty()) {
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
#else
    (void)index;
#endif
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

void CompanionWindow::IconButton(QPainter& p, const QRectF& area, int icon, const QString& name_, std::function<void()> act, bool filled) {
    const bool over = hovered == name_;
    p.setPen(QPen(filled ? look.accent : over ? Faint(look.ink, 0.6) : Edge(look.rule, 1.8), 1));
    p.setBrush(filled ? (over ? look.accent.lighter(112) : look.accent) : over ? Faint(look.ink, 0.06) : Qt::transparent);
    p.drawRect(area.adjusted(0.5, 0.5, -0.5, -0.5));
    Icon(p, area, icon, filled ? look.ground : look.ink, icon == 4 ? 180 * openness : 0);
    hits.push_back({area, name_, std::move(act)});
}

void CompanionWindow::paintEvent(QPaintEvent*) {
    hits.clear();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.fillRect(rect(), look.ground);
    const double shown = std::clamp((openness - 0.25) / 0.75, 0.0, 1.0);
    if (height() > BarHeight) {
        p.save();
        p.setClipRect(QRect(0, BarHeight, width(), height() - BarHeight));
        PaintBody(p, shown);
        p.restore();
    }
    PaintBar(p);
    // The window's edge.
    p.setPen(QPen(Edge(look.rule, 1.45), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
}

void CompanionWindow::PaintBar(QPainter& p) {
    p.fillRect(QRect(0, 0, width(), BarHeight), look.raised);
    p.fillRect(QRect(0, BarHeight - 1, width(), 1), look.rule);

    // The cover, else the title on the accent's dark.
    const QRectF art(Pad, Pad, CoverW, CoverH);
    if (!cover.isNull()) {
        const QSizeF size = QSizeF(cover.size()) / cover.devicePixelRatio();
        p.save();
        p.setClipRect(art);
        p.drawPixmap(QPointF(art.center().x() - size.width() / 2, art.center().y() - size.height() / 2), cover);
        p.restore();
    } else {
        QLinearGradient ground(art.topLeft(), art.bottomRight());
        ground.setColorAt(0, look.accent.darker(260));
        ground.setColorAt(1, look.raised);
        p.fillRect(art, ground);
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
    const QColor state = info.state == Info::Reading ? Green : info.state == Info::Fault ? Red : Amber;
    p.setPen(Qt::NoPen);
    p.setBrush(state);
    p.drawEllipse(QPointF(head.left() + 3.5, head.center().y()), 3.5, 3.5);
    double x = head.left() + 7 + 10;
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
    who.setPixelSize(13);
    const double who_width = speaker.isEmpty() ? 0 : std::min(QFontMetricsF(who).horizontalAdvance(speaker) + 2, 180.0);
    p.setFont(look.font(2, 11, 0.14));
    const QString status = !said.isEmpty() ? said.toUpper()
                           : info.state == Info::Reading ? QStringLiteral("%1 · %2").arg(info.words, Elapsed(since.elapsed()))
                                                         : info.words;
    p.setPen(!said.isEmpty() ? look.accent : look.muted);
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
    const double top = head.bottom() + 6, bottom = BarHeight - Pad;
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
    line.setPixelSize(20);
    p.setFont(line);
    const double text_width = bx - 12 - left;
    const QString text = lines.isEmpty() ? QString() : lines.first().text;
    if (text.isEmpty()) {
        p.setFont(look.font(2, 11, 0.14));
        p.setPen(look.muted);
        p.drawText(QRectF(left, top, text_width, bottom - top), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("NO LINE YET"));
    } else {
        p.setPen(look.ink);
        const QStringList rows = Wrapped(QString(text).replace(QLatin1Char('\n'), QString()), line, text_width, 2);
        const double step = 28;
        double y = top + (bottom - top - step * rows.size()) / 2;
        for (const QString& row : rows) {
            p.drawText(QRectF(left, y, text_width, step), Qt::AlignLeft | Qt::AlignVCenter, row);
            y += step;
        }
    }
}

void CompanionWindow::PaintBody(QPainter& p, double shown) {
    if (shown <= 0) {
        return;
    }
    p.setOpacity(shown);
    p.translate(0, -24 * (1 - shown));
    const QRectF tabs(0, BarHeight, width(), TabsHeight);
    double x = Pad;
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
            p.fillRect(QRectF(area.left(), area.bottom() - 2, area.width(), 2), look.accent);
        }
        hits.push_back({area, hit, [this, one] { SetTab(one); }});
        x += area.width() + 2;
    }
    p.fillRect(QRectF(0, tabs.bottom(), width(), 1), look.rule);

    const QRectF foot(0, OpenHeight - FootHeight, width(), FootHeight);
    const QRectF content(18, tabs.bottom() + 1, width() - 36, foot.top() - tabs.bottom() - 1);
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
    }
    p.restore();

    // The foot: the layer, click to look up, what was read, the library.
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
    if (actions.set_click) {
        const bool on = actions.click_on && actions.click_on();
        const QString label = QStringLiteral("CLICK TO LOOK UP\t") + (on ? QStringLiteral("ON") : QStringLiteral("OFF"));
        const double w = fm.horizontalAdvance(QStringLiteral("CLICK TO LOOK UP OFF")) + 32;
        Button(p, QRectF(fx, by, w, 32), label, QStringLiteral("click"), [this, on] {
            actions.set_click(!on);
            update();
        });
        fx += w + 8;
    }
    const double lw = fm.horizontalAdvance(QStringLiteral("LIBRARY")) + 26;
    const QRectF library(width() - Pad - lw, by, lw, 32);
    Button(p, library, QStringLiteral("LIBRARY"), QStringLiteral("library"), [this] {
        if (actions.library) {
            actions.library();
        }
    });
    p.setFont(small);
    p.setPen(look.muted);
    const QString sums = QStringLiteral("%1 CHARACTERS · %2 %3")
                             .arg(QLocale(QLocale::English).toString(characters))
                             .arg(cards.size())
                             .arg(cards.size() == 1 ? QStringLiteral("CARD") : QStringLiteral("CARDS"));
    p.drawText(QRectF(fx, foot.top(), library.left() - 12 - fx, FootHeight), Qt::AlignRight | Qt::AlignVCenter,
               fm.elidedText(sums, Qt::ElideLeft, library.left() - 12 - fx));
}

void CompanionWindow::PaintBacklog(QPainter& p, const QRectF& area) {
    if (lines.isEmpty()) {
        p.setFont(look.font(2, 11, 0.16));
        p.setPen(look.muted);
        p.drawText(area.adjusted(0, 28, 0, 0), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("NO LINES YET"));
        scroll_max = 0;
        return;
    }
    QFont who = look.line;
    who.setPixelSize(12);
    QFont text = look.line;
    text.setPixelSize(16);
    const QFontMetricsF tm(text);
    const double text_left = area.left() + 92 + 12, text_width = area.right() - text_left;
    const double step = std::ceil(16 * 1.55);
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
    double y = area.top() + 6 - scroll;
    QFont word = look.line;
    word.setPixelSize(18);
    word.setWeight(QFont::Bold);
    QFont reading = look.line;
    reading.setPixelSize(12);
    QFont sentence = look.line;
    sentence.setPixelSize(14);
    const QFont mono = look.font(2, 11, 0.1);
    if (cards.isEmpty()) {
        p.setFont(look.font(2, 11, 0.16));
        p.setPen(look.muted);
        p.drawText(area.adjusted(0, 28, 0, 0), Qt::AlignLeft | Qt::AlignTop, QStringLiteral("NO CARDS YET"));
    }
    const double row = 48;
    for (const Card& card : cards) {
        const QRectF r(area.left(), y, area.width(), row);
        if (r.bottom() >= area.top() && r.top() <= area.bottom()) {
            // The word and its reading; a sentence card has no word.
            double x = r.left();
            const QString head = card.expression.isEmpty() ? QStringLiteral("文") : card.expression;
            p.setFont(word);
            p.setPen(card.expression.isEmpty() ? look.muted : look.ink);
            const double ww = std::min(QFontMetricsF(word).horizontalAdvance(head) + 2, 120.0);
            p.drawText(QRectF(x, r.top(), ww, row), Qt::AlignLeft | Qt::AlignVCenter, QFontMetricsF(word).elidedText(head, Qt::ElideRight, 120));
            x += ww + 8;
            if (!card.reading.isEmpty() && x < r.left() + 120) {
                p.setFont(reading);
                p.setPen(look.muted);
                p.drawText(QRectF(x, r.top() + 3, r.left() + 120 - x, row), Qt::AlignLeft | Qt::AlignVCenter,
                           QFontMetricsF(reading).elidedText(card.reading, Qt::ElideRight, r.left() + 120 - x));
            }
            const QString when = Elapsed(card.at);
            const double tw = QFontMetricsF(mono).horizontalAdvance(when) + 2;
            p.setFont(mono);
            p.setPen(look.muted);
            p.drawText(QRectF(r.right() - tw, r.top(), tw, row), Qt::AlignRight | Qt::AlignVCenter, when);
            const double sx = r.left() + 120 + 14, sw = r.right() - tw - 14 - sx;
            p.setFont(sentence);
            p.setPen(Faint(look.ink, 0.8));
            p.drawText(QRectF(sx, r.top(), sw, row), Qt::AlignLeft | Qt::AlignVCenter,
                       QFontMetricsF(sentence).elidedText(QString(card.sentence).replace(QLatin1Char('\n'), QString()), Qt::ElideRight, sw));
            p.fillRect(QRectF(r.left(), r.bottom() - 1, r.width(), 1), Faint(look.rule, 0.55));
        }
        y += row;
    }
    const QFontMetricsF fm(look.font(2, 11, 0.14));
    const double bw = fm.horizontalAdvance(QStringLiteral("UNDO LAST CARD")) + 28;
    const QRectF undo(area.right() - bw, std::max(y + 14, area.top() + 14), bw, 34);
    if (actions.undo && !cards.isEmpty()) {
        Button(p, undo, QStringLiteral("UNDO LAST CARD"), QStringLiteral("undo"), [this] { actions.undo(); });
    }
    scroll_max = std::max(0.0, undo.bottom() + 14 + scroll - area.bottom());
}

void CompanionWindow::PaintSource(QPainter& p, const QRectF& area) {
    double y = area.top() + 12 - scroll;
    const QFont body = look.font(2, 13, 0.02);
    const QFontMetricsF fm(body);
    p.setFont(body);
    for (const auto& [label, value] : info.rows) {
        p.setPen(look.muted);
        p.drawText(QRectF(area.left(), y, 120, 22), Qt::AlignLeft | Qt::AlignVCenter, label);
        p.setPen(look.ink);
        p.drawText(QRectF(area.left() + 120, y, area.width() - 120, 22), Qt::AlignLeft | Qt::AlignVCenter,
                   fm.elidedText(value, Qt::ElideMiddle, area.width() - 120));
        y += 32;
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
        Button(p, QRectF(bx, y, w, 34), label, QStringLiteral("stop"), [this] { actions.stop(); }, false, Red);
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

void CompanionWindow::PaintGuide(QPainter& p, const QRectF& area) {
    double y = area.top() + 16 - scroll;
    p.setFont(look.font(2, 11, 0.16));
    p.setPen(look.muted);
    if (guide_steps.isEmpty()) {
        p.drawText(QRectF(area.left(), y, area.width(), 24), Qt::AlignLeft | Qt::AlignVCenter,
                   guide_asking || guide_said.isEmpty() ? QStringLiteral("ASKING THE GUIDE") : guide_said.toUpper());
        scroll_max = 0;
        return;
    }
    p.drawText(QRectF(area.left(), y, area.width(), 20), Qt::AlignRight | Qt::AlignVCenter, guide_said);
    QFont head = look.line;
    head.setPixelSize(15);
    head.setWeight(QFont::Bold);
    p.setFont(head);
    p.setPen(look.ink);
    p.drawText(QRectF(area.left(), y, area.width() - 140, 20), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetricsF(head).elidedText(guide_head, Qt::ElideRight, area.width() - 140));
    y += 32;
    QFont text = look.line;
    text.setPixelSize(15);
    const double step = 23;
    int next = -1;
    for (int i = 0; i < guide_steps.size() && next < 0; ++i) {
        next = guide_steps[i].done ? -1 : i;
    }
    for (int i = 0; i < guide_steps.size(); ++i) {
        const Step& one = guide_steps[i];
        const QStringList rows = Wrapped(one.text, text, area.width() - 34, 3);
        const double h = 10 + step * std::max<qsizetype>(1, rows.size()) + 10;
        const QRectF r(area.left(), y, area.width(), h);
        if (r.bottom() >= area.top() && r.top() <= area.bottom()) {
            const QString hit = QStringLiteral("step:%1").arg(i);
            if (i == next) {
                p.fillRect(QRectF(r.left() - 18, r.top(), 3, r.height()), look.accent);
            }
            const QRectF box(r.left(), r.top() + 10 + (step - 14) / 2, 14, 14);
            p.setPen(QPen(one.done ? look.accent : hovered == hit ? look.ink : Edge(look.rule, 2.2), 1.2));
            p.setBrush(one.done ? look.accent : Qt::transparent);
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
            if (one.done) {
                QPen tick(look.ground, 1.8);
                tick.setCapStyle(Qt::RoundCap);
                p.setPen(tick);
                p.drawPolyline(QList<QPointF>{box.topLeft() + QPointF(3.2, 7.2), box.topLeft() + QPointF(6, 10), box.topLeft() + QPointF(11, 4.2)});
            }
            p.setFont(text);
            p.setPen(one.done ? look.muted : look.ink);
            double ry = r.top() + 10;
            for (const QString& row : rows) {
                p.drawText(QRectF(r.left() + 34, ry, r.width() - 34, step), Qt::AlignLeft | Qt::AlignVCenter, row);
                ry += step;
            }
            p.fillRect(QRectF(r.left(), r.bottom() - 1, r.width(), 1), Faint(look.rule, 0.55));
            // Only the part in the tab: a row scrolled under the tabs or the bar is not theirs to take.
            hits.push_back({r.intersected(area), hit, [this, i] { TickStep(i); }});
        }
        y += h;
    }
    scroll_max = std::max(0.0, y + 12 + scroll - area.bottom());
}

// ---- The pointer ----

void CompanionWindow::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF at = event->position();
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (it->area.contains(at)) {
            if (it->act) {
                auto act = it->act; // the hits are made again by the next paint
                act();
            }
            return;
        }
    }
    // Anywhere else on the bar moves the window.
    if (at.y() < BarHeight) {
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
}

void CompanionWindow::mouseReleaseEvent(QMouseEvent*) {
    if (dragging) {
        dragging = false;
        // The bar is where it was let go; an unfolded window that now ends below the screen rises.
        bar_y = y();
        Resize(openness);
        Keep();
    }
}

void CompanionWindow::wheelEvent(QWheelEvent* event) {
    if (openness < 1 || event->position().y() < BarHeight + TabsHeight) {
        return;
    }
    scroll = std::clamp(scroll - event->angleDelta().y() / 120.0 * 48, 0.0, scroll_max);
    update();
}

void CompanionWindow::leaveEvent(QEvent*) {
    if (!hovered.isEmpty()) {
        hovered.clear();
        update();
    }
}

void CompanionWindow::closeEvent(QCloseEvent* event) {
    // Closed by the system (Alt+F4, the task bar): the reading ends and the library comes back.
    event->ignore();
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
    return QStringLiteral("%1, %2x%3, tab %4 of %5; \"%6\" %7; %8 lines, %9 cards, %10 characters; state %11 \"%12\"; layer %13, click %14; on top %15%16")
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
        .arg(actions.set_click ? (actions.click_on && actions.click_on() ? QStringLiteral("on") : QStringLiteral("off")) : QStringLiteral("none"))
        .arg(on_top ? QStringLiteral("yes") : QStringLiteral("no"))
        .arg(actions.explain ? QStringLiteral(", explain") : QString());
}

bool CompanionWindow::Press(const QString& wanted) {
    const QString key = wanted.toLower();
    const bool in_body = key.startsWith(QStringLiteral("tab:")) || key == QStringLiteral("undo") || key == QStringLiteral("layer") ||
                         key == QStringLiteral("click") || key == QStringLiteral("library") || key == QStringLiteral("stop") ||
                         key == QStringLiteral("restart") || key.startsWith(QStringLiteral("step:"));
    if (in_body && !open) {
        SetOpen(true, false);
    }
    if (key == QStringLiteral("undo")) {
        SetTab(Cards);
    } else if (key == QStringLiteral("stop") || key == QStringLiteral("restart")) {
        SetTab(Source);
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
