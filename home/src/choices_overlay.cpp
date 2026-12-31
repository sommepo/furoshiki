// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "choices_overlay.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <QApplication>
#include <QDateTime>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QThreadPool>
#include <QWheelEvent>
#include "paint_util.h"
#include "reader/desktop/reader_database.h"
#include "reader/qt/reader_overlay.h"
#include "reader/qt/reader_session.h"
#include "reader/qt/reduced_motion.h"

namespace Home {

namespace {

constexpr qint64 OpenTime = 190, CloseTime = 120;
/// A stop's measures: over its first line, that line, an answer, and under the last one.
constexpr double Above = 20, BeforeRow = 28, AnswerRow = 36, Below = 14;
constexpr double LaneGap = 26, LanesWide = 210;

/// The visits as the map takes them, from the rows of the backlog. `state_there` says which states are
/// still on the disk.
std::vector<ChoiceMap::Visit> VisitsOf(const QList<ReaderApp::ChoiceRow>& rows, const std::function<bool(const QString&)>& state_there) {
    std::vector<ChoiceMap::Visit> visits;
    visits.reserve(static_cast<std::size_t>(rows.size()));
    for (const ReaderApp::ChoiceRow& row : rows) {
        ChoiceMap::Visit visit;
        visit.id = row.id;
        visit.source = row.source_id.toStdString();
        visit.answers = ChoiceMap::Answers(row.text.toStdString());
        visit.speaker = row.speaker.toStdString();
        visit.before = row.before_text.toStdString();
        visit.before_line = row.before;
        if (row.known) {
            visit.given = row.answer;
            visit.came = static_cast<ChoiceMap::Came>(std::clamp(row.came, 0, 3));
            visit.origin = row.origin;
        } else {
            // From before answers were kept: read on from the choice before it.
            visit.given = ChoiceMap::AnswerFromNext(visit.answers, row.next.toStdString());
            visit.origin = visits.empty() ? 0 : visits.back().id;
        }
        if (!row.state.isEmpty() && state_there(row.state)) {
            visit.state = row.state.toStdString();
        }
        visits.push_back(std::move(visit));
    }
    return visits;
}

QString OneLine(const std::string& text) {
    QString line = QString::fromStdString(text);
    line.replace(u'\n', u' ');
    return line;
}

} // namespace

ChoicesOverlay* ChoicesOverlay::Open(QWidget* over, const QRectF& card, const ChoicePicker::Colours& colours, const QFont& japanese,
                                     const QPixmap& behind, const QString& game, const QString& title, ChoicesHost host) {
    auto* page = new ChoicesOverlay(over, card, colours, japanese, behind, game, title, std::move(host));
    page->show();
    page->raise();
    page->setFocus(Qt::PopupFocusReason);
    return page;
}

ChoicesOverlay::ChoicesOverlay(QWidget* over, const QRectF& card_, const ChoicePicker::Colours& colours_, const QFont& japanese,
                               const QPixmap& behind_, const QString& game_, const QString& title_, ChoicesHost host_)
    : QWidget(over), card(card_), colours(colours_), behind(behind_), game(game_), title(title_), host(std::move(host_)) {
    const double s = Unit();
    answer_font = japanese;
    answer_font.setPixelSize(std::max(16, static_cast<int>(std::lround(23 * s))));
    before_font = japanese;
    before_font.setPixelSize(std::max(13, static_cast<int>(std::lround(16 * s))));
    speaker_font = before_font;
    speaker_font.setWeight(QFont::DemiBold);
    meta_font = QFont(QStringLiteral("Chakra Petch"), 11, QFont::Medium);
    meta_font.setPixelSize(std::max(10, static_cast<int>(std::lround(12 * s))));
    meta_font.setLetterSpacing(QFont::PercentageSpacing, 112);
    setObjectName(QStringLiteral("choices-overlay"));
    setGeometry(over->rect());
    setMouseTracking(true);
    setCursor(over->cursor());
    setFocusPolicy(Qt::StrongFocus);
    frames.setInterval(16);
    connect(&frames, &QTimer::timeout, this, [this] {
        const qint64 t = clock.elapsed();
        if (leaving && t - left_at >= CloseTime) {
            frames.stop();
            hide();
            if (QWidget* w = parentWidget(); w != nullptr && w->isVisible()) {
                w->setFocus();
            }
            deleteLater();
            return;
        }
        const auto passed = static_cast<double>(std::clamp<qint64>(t - ticked_at, 1, 100));
        ticked_at = t;
        scroll_y = std::fabs(scroll_y - scroll_target) > 0.5 && !ReaderUi::ReducedMotion()
                       ? scroll_y + (scroll_target - scroll_y) * (1 - std::pow(0.72, passed / 16))
                       : scroll_target;
        if (!notice.isEmpty() && t >= notice_until) {
            notice.clear();
        }
        update();
        if (!leaving && t >= OpenTime && scroll_y == scroll_target && notice.isEmpty()) {
            frames.stop(); // nothing moves until Animate
        }
    });
    clock.start();
    frames.start();
    Load();
}

void ChoicesOverlay::Load() {
    ReaderApp::ReaderDatabase* database = &ReaderUi::ReaderSession::Instance().Database();
    QThreadPool::globalInstance()->start([self = QPointer(this), database, of = game, states = host.states, places = host.places] {
        ChoiceMap::Map drawn;
        std::optional<Scenes::Scene> last;
        try {
            drawn = ChoiceMap::Draw(VisitsOf(database->Choices(of), [&states](const QString& id) {
                return !states.isEmpty() && Scenes::Find(states, id).has_value();
            }));
            last = places.isEmpty() ? std::nullopt : Scenes::Newest(places, of);
        } catch (...) {
        }
        QMetaObject::invokeMethod(
            qApp,
            [self, drawn = std::move(drawn), last = std::move(last)]() mutable {
                if (!self) {
                    return;
                }
                self->map = std::move(drawn);
                self->place = std::move(last);
                self->read = true;
                self->chosen = 0;
                for (std::size_t i = 0; i < self->map.stops.size(); ++i) {
                    if (self->map.stops[i].here) {
                        self->chosen = static_cast<int>(i);
                    }
                }
                self->LayoutRows();
                self->Choose(self->chosen);
                self->scroll_y = self->scroll_target;
                self->update();
            },
            Qt::QueuedConnection);
    });
}

void ChoicesOverlay::Place(const QRectF& card_, const QPixmap& behind_) {
    card = card_;
    behind = behind_;
    if (parentWidget() != nullptr) {
        setGeometry(parentWidget()->rect());
    }
    Choose(chosen);
}

QRectF ChoicesOverlay::ListRect() const {
    const double s = Unit();
    return QRectF(card.left() + 20 * s, card.top() + 62 * s, card.width() - 40 * s, card.height() - 118 * s);
}

void ChoicesOverlay::LayoutRows() {
    const double s = Unit();
    tops.assign(1, 0.0);
    for (const ChoiceMap::Stop& stop : map.stops) {
        tops.push_back(tops.back() + (Above + BeforeRow + AnswerRow * static_cast<double>(stop.answers.size()) + Below) * s);
    }
}

double ChoicesOverlay::LaneX(int lane) const {
    const double gap = std::min(LaneGap, LanesWide / std::max(1, map.lanes));
    return ListRect().left() + (24 + gap * lane) * Unit();
}

double ChoicesOverlay::TextLeft() const {
    return LaneX(std::max(0, map.lanes - 1)) + 30 * Unit();
}

int ChoicesOverlay::StopAt(const QPointF& at) const {
    const QRectF list = ListRect();
    if (!list.contains(at) || tops.empty()) {
        return -1;
    }
    const double y = at.y() - list.top() + scroll_y;
    const auto next = std::upper_bound(tops.begin(), tops.end(), y);
    const int index = static_cast<int>(next - tops.begin()) - 1;
    return index >= 0 && index < static_cast<int>(map.stops.size()) ? index : -1;
}

void ChoicesOverlay::Choose(int index) {
    if (map.stops.empty()) {
        return;
    }
    chosen = std::clamp(index, 0, static_cast<int>(map.stops.size()) - 1);
    const double tall = ListRect().height();
    // With part of the stop before and after it in view.
    const double peek = std::min(60 * Unit(), tall * 0.12);
    const double top = tops[static_cast<std::size_t>(chosen)] - peek, bottom = tops[static_cast<std::size_t>(chosen) + 1] + peek;
    if (top < scroll_target) {
        scroll_target = top;
    } else if (bottom > scroll_target + tall) {
        scroll_target = std::min(top, bottom - tall);
    }
    scroll_target = std::clamp(scroll_target, 0.0, std::max(0.0, tops.back() - tall));
    Animate();
    update();
}

void ChoicesOverlay::Animate() {
    if (!frames.isActive()) {
        frames.start();
    }
}

void ChoicesOverlay::Notify(const QString& text) {
    notice = text;
    notice_until = clock.elapsed() + 4000;
    Animate();
    update();
}

void ChoicesOverlay::Leave() {
    if (!leaving) {
        leaving = true;
        left_at = clock.elapsed();
        Animate();
    }
}

bool ChoicesOverlay::CanGoBack() const {
    return host.back && chosen >= 0 && chosen < static_cast<int>(map.stops.size()) && !map.stops[static_cast<std::size_t>(chosen)].state.empty();
}

void ChoicesOverlay::Ask(const QString& text, const QString& note, const QString& accept, std::function<void()> then) {
    question = ChoicePicker::Open(this, text, {QStringLiteral("Cancel"), accept}, 0, colours,
                                  [then = std::move(then)](int index) {
                                      if (index == 1) {
                                          then();
                                      }
                                  },
                                  {}, note);
}

void ChoicesOverlay::AskBack() {
    if (!CanGoBack()) {
        if (host.turn_on && !host.on) {
            Ask(QStringLiteral("Save state at each choice?"), QStringLiteral("From now on, you can go back to any choice you reach."), QStringLiteral("Turn on"), [this] {
                host.turn_on();
                host.on = true;
                update();
            });
        }
        return;
    }
    const ChoiceMap::Stop& stop = map.stops[static_cast<std::size_t>(chosen)];
    Ask(QStringLiteral("Go back to this choice?"), QStringLiteral("Your current place will be saved, so you can return to it from here."), QStringLiteral("Go back"),
        [this, visit = stop.state_visit, state = QString::fromStdString(stop.state)] { host.back(visit, state); });
}

void ChoicesOverlay::AskPlace() {
    if (!place || !host.to_place) {
        return;
    }
    Ask(QStringLiteral("Return to where you were?"),
        QStringLiteral("That was %1. Your current place won't be saved.").arg(QLocale().toString(QDateTime::fromMSecsSinceEpoch(place->made_ms), QLocale::ShortFormat)),
        QStringLiteral("Return"), [this, to = *place] { host.to_place(to); });
}

bool ChoicesOverlay::Key(int key) {
    if (leaving) {
        return true;
    }
    if (question && !question->Leaving()) {
        return question->Key(key);
    }
    switch (key) {
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        Leave();
        return true;
    case Qt::Key_Up:
        Choose(chosen - 1);
        return true;
    case Qt::Key_Down:
        Choose(chosen + 1);
        return true;
    case Qt::Key_PageUp:
        Choose(chosen - 5);
        return true;
    case Qt::Key_PageDown:
        Choose(chosen + 5);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        AskBack();
        return true;
    case Qt::Key_Y:
        AskPlace();
        return true;
    default:
        return true;
    }
}

void ChoicesOverlay::PaintMap(QPainter& p) const {
    const double s = Unit();
    const QRectF list = ListRect();
    const double text_left = TextLeft(), text_wide = list.right() - 16 * s - text_left;
    const QFontMetricsF answer_metrics(answer_font), before_metrics(before_font), speaker_metrics(speaker_font);
    const auto top_of = [&](int stop) { return list.top() + tops[static_cast<std::size_t>(stop)] - scroll_y; };
    const auto question_y = [&](int stop) { return top_of(stop) + (Above + BeforeRow / 2) * s; };
    const auto answer_y = [&](int stop, int answer) { return top_of(stop) + (Above + BeforeRow + AnswerRow * (answer + 0.5)) * s; };
    const QColor other = Faded(colours.txt, 0.42);
    const auto stroke = [&](const QPainterPath& path, bool now) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(now ? colours.accent : other, (now ? 2.6 : 2.0) * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(path);
    };
    /// From one lane into another between two heights.
    const auto bend = [](QPainterPath& path, double x, double y0, double y1) {
        const QPointF from = path.currentPosition();
        path.lineTo(from.x(), y0);
        path.cubicTo(from.x(), (y0 + y1) / 2, x, (y0 + y1) / 2, x, y1);
    };
    const auto in_view = [&](double from, double to) { return to >= list.top() - 8 && from <= list.bottom() + 8; };

    // The ways: what the player is not on first, so that the way they are on is on top.
    for (const bool now : {false, true}) {
        for (std::size_t i = 0; i < map.stops.size(); ++i) {
            const int stop = static_cast<int>(i);
            const ChoiceMap::Stop& at = map.stops[i];
            if (!in_view(top_of(stop), list.top() + tops[i + 1] - scroll_y)) {
                continue;
            }
            for (std::size_t a = 0; a < at.answers.size(); ++a) {
                const ChoiceMap::Answer& answer = at.answers[a];
                if (!answer.given || answer.now != now) {
                    continue;
                }
                QPainterPath path(QPointF(LaneX(at.lane), question_y(stop)));
                if (answer.lane != at.lane) {
                    bend(path, LaneX(answer.lane), question_y(stop) + 4 * s, answer_y(stop, 0) - 4 * s);
                }
                path.lineTo(LaneX(answer.lane), answer_y(stop, static_cast<int>(a)));
                stroke(path, now);
                const bool leads = std::any_of(map.lines.begin(), map.lines.end(), [&](const ChoiceMap::Line& line) {
                    return line.from == stop && line.answer == static_cast<int>(a);
                });
                if (!leads && answer.returns < 0) {
                    // Nothing met after it yet: the line runs out.
                    const double x = LaneX(answer.lane), y = answer_y(stop, static_cast<int>(a)), end = list.top() + tops[i + 1] - scroll_y + 6 * s;
                    QLinearGradient out(x, y, x, end);
                    out.setColorAt(0.25, now ? colours.accent : other);
                    out.setColorAt(1.0, Faded(now ? colours.accent : other, 0));
                    p.setPen(QPen(QBrush(out), (now ? 2.6 : 2.0) * s));
                    p.drawLine(QPointF(x, y), QPointF(x, end));
                }
            }
        }
        for (const ChoiceMap::Line& line : map.lines) {
            if (line.now != now || !in_view(top_of(line.from), question_y(line.to))) {
                continue;
            }
            const double y = line.answer >= 0 ? answer_y(line.from, line.answer) : question_y(line.from);
            const ChoiceMap::Stop& from = map.stops[static_cast<std::size_t>(line.from)];
            const int lane = line.answer >= 0 ? from.answers[static_cast<std::size_t>(line.answer)].lane : from.lane;
            QPainterPath path(QPointF(LaneX(lane), y));
            if (lane != line.lane) {
                bend(path, LaneX(line.lane), y + 4 * s, y + 28 * s);
            }
            if (const int to = map.stops[static_cast<std::size_t>(line.to)].lane; to != line.lane) {
                bend(path, LaneX(to), top_of(line.to) - 6 * s, question_y(line.to) - 5 * s);
            }
            path.lineTo(LaneX(map.stops[static_cast<std::size_t>(line.to)].lane), question_y(line.to));
            stroke(path, now);
        }
    }

    for (std::size_t i = 0; i < map.stops.size(); ++i) {
        const int index = static_cast<int>(i);
        const ChoiceMap::Stop& stop = map.stops[i];
        if (!in_view(top_of(index), list.top() + tops[i + 1] - scroll_y)) {
            continue;
        }
        const bool any_given = std::any_of(stop.answers.begin(), stop.answers.end(), [](const ChoiceMap::Answer& a) { return a.given; });
        const bool on_way = stop.here || std::any_of(stop.answers.begin(), stop.answers.end(), [](const ChoiceMap::Answer& a) { return a.now; });
        // Where the question stands: open, and filled while it waits for its answer.
        p.setPen(QPen(on_way ? colours.accent : other, 2 * s));
        p.setBrush(stop.here && !std::any_of(stop.answers.begin(), stop.answers.end(), [](const ChoiceMap::Answer& a) { return a.now; }) ? colours.accent : colours.card);
        p.drawEllipse(QPointF(LaneX(stop.lane), question_y(index)), 4.5 * s, 4.5 * s);

        double x = text_left;
        const double base = question_y(index) + (before_metrics.ascent() - before_metrics.descent()) / 2;
        if (!stop.speaker.empty()) {
            x += Put(p, speaker_font, x, base, speaker_metrics.elidedText(OneLine(stop.speaker), Qt::ElideRight, text_wide * 0.3), Faded(colours.accent, 0.85)) + 12 * s;
        }
        Put(p, before_font, x, base, before_metrics.elidedText(OneLine(stop.before), Qt::ElideRight, text_left + text_wide - x), colours.dim);

        for (std::size_t a = 0; a < stop.answers.size(); ++a) {
            const ChoiceMap::Answer& answer = stop.answers[a];
            const double y = answer_y(index, static_cast<int>(a));
            if (answer.given) {
                p.setPen(QPen(colours.card, 2 * s));
                p.setBrush(answer.now ? colours.accent : Mix(colours.card, colours.txt, 0.62));
                p.drawEllipse(QPointF(LaneX(answer.lane), y), 7 * s, 7 * s);
            }
            const QColor ink = answer.now ? colours.txt : answer.given ? Faded(colours.txt, 0.8) : any_given ? Faded(colours.txt, 0.42) : Faded(colours.txt, 0.7);
            const double wide = Put(p, answer_font, text_left, y + (answer_metrics.ascent() - answer_metrics.descent()) / 2,
                                    answer_metrics.elidedText(OneLine(answer.text), Qt::ElideRight, text_wide - 40 * s), ink);
            if (answer.returns >= 0) {
                // It led back up: an arrow that turns round.
                const double ax = text_left + wide + 18 * s;
                QPainterPath arrow(QPointF(ax, y + 5 * s));
                arrow.lineTo(ax + 6 * s, y + 5 * s);
                arrow.arcTo(QRectF(ax + 1 * s, y - 5 * s, 10 * s, 10 * s), -90, 180);
                arrow.lineTo(ax - 1 * s, y - 5 * s);
                arrow.moveTo(ax + 3 * s, y - 9 * s);
                arrow.lineTo(ax - 1 * s, y - 5 * s);
                arrow.lineTo(ax + 3 * s, y - 1 * s);
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(colours.dim, 1.6 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.drawPath(arrow);
            }
        }
    }
}

void ChoicesOverlay::paintEvent(QPaintEvent*) {
    const double s = Unit();
    const qint64 elapsed = clock.elapsed();
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    p.setOpacity(ReaderUi::ShownNow(leaving, leaving ? 1.0 - EaseOut(static_cast<double>(elapsed - left_at) / CloseTime)
                                                      : EaseOut(static_cast<double>(elapsed) / OpenTime)));
    hits.clear();
    // The backlog's card, whole: nothing of its lines shows through.
    if (colours.blur && !behind.isNull()) {
        p.drawPixmap(rect(), behind);
    }
    p.fillRect(rect(), QColor(0, 0, 0, colours.blur ? 120 : 155));
    QColor ground = colours.card;
    ground.setAlpha(255);
    p.setPen(QPen(colours.rule, 1));
    p.setBrush(ground);
    p.drawRoundedRect(card.adjusted(0.5, 0.5, -0.5, -0.5), 12 * s, 12 * s);
    p.setBrush(Qt::NoBrush);

    p.setFont(colours.title);
    p.setPen(colours.txt);
    const QString head = title.isEmpty() ? QStringLiteral("CHOICES") : QStringLiteral("CHOICES  ·  ") + title.toUpper();
    const double head_wide = card.width() - 48 * s;
    p.drawText(QRectF(card.left() + 24 * s, card.top() + 14 * s, head_wide, 34 * s), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetricsF(colours.title).elidedText(head, Qt::ElideRight, head_wide));
    p.fillRect(QRectF(card.left() + 20 * s, card.top() + 54 * s, card.width() - 40 * s, 1), colours.rule);

    const QRectF list = ListRect();
    p.save();
    p.setClipRect(list);
    if (map.stops.empty()) {
        if (read) {
            p.setFont(before_font);
            p.setPen(colours.dim);
            p.drawText(list, Qt::AlignCenter, QStringLiteral("No choices yet"));
        }
    } else {
        for (const int i : {hover, chosen}) {
            if (i < 0 || i >= static_cast<int>(map.stops.size()) || (i == hover && hover == chosen)) {
                continue;
            }
            const QRectF row(list.left(), list.top() + tops[static_cast<std::size_t>(i)] - scroll_y + 6 * s, list.width(),
                             tops[static_cast<std::size_t>(i) + 1] - tops[static_cast<std::size_t>(i)] - 6 * s);
            if (i == chosen) {
                QLinearGradient wash(row.left(), 0, row.right(), 0);
                wash.setColorAt(0.0, Faded(colours.accent, 0.16));
                wash.setColorAt(0.7, Faded(colours.accent, 0.05));
                wash.setColorAt(1.0, Faded(colours.accent, 0.0));
                p.fillRect(row, wash);
                p.fillRect(QRectF(row.left(), row.top(), 3 * s, row.height()), colours.accent);
            } else {
                p.fillRect(row, Faded(colours.txt, 0.04));
            }
        }
        if (hover == chosen && chosen >= 0) {
            const QRectF row(list.left(), list.top() + tops[static_cast<std::size_t>(chosen)] - scroll_y + 6 * s, list.width(),
                             tops[static_cast<std::size_t>(chosen) + 1] - tops[static_cast<std::size_t>(chosen)] - 6 * s);
            QLinearGradient wash(row.left(), 0, row.right(), 0);
            wash.setColorAt(0.0, Faded(colours.accent, 0.16));
            wash.setColorAt(0.7, Faded(colours.accent, 0.05));
            wash.setColorAt(1.0, Faded(colours.accent, 0.0));
            p.fillRect(row, wash);
            p.fillRect(QRectF(row.left(), row.top(), 3 * s, row.height()), colours.accent);
        }
        PaintMap(p);
    }
    p.restore();
    if (!tops.empty() && tops.back() > list.height() + 1) {
        const double tall = std::max(24 * s, list.height() * list.height() / tops.back());
        const double y = list.top() + scroll_y / std::max(1.0, tops.back() - list.height()) * (list.height() - tall);
        p.fillRect(QRectF(list.right() + 6 * s, list.top(), 2 * s, list.height()), Faded(colours.rule, 0.6));
        p.fillRect(QRectF(list.right() + 6 * s, y, 2.5 * s, tall), colours.accent);
    }

    // The foot, as the backlog's.
    const QFontMetricsF meta(meta_font);
    const double foot = card.bottom() - 48 * s;
    p.fillRect(QRectF(card.left() + 20 * s, foot, card.width() - 40 * s, 1), colours.rule);
    std::vector<std::pair<QString, int>> buttons;
    if (CanGoBack()) {
        buttons.emplace_back(ChoicePicker::Cap(QStringLiteral("south"), QStringLiteral("ENTER")) + QStringLiteral("  GO BACK TO THIS CHOICE"), Qt::Key_Return);
    } else if (host.turn_on && !host.on) {
        buttons.emplace_back(ChoicePicker::Cap(QStringLiteral("south"), QStringLiteral("ENTER")) + QStringLiteral("  SAVE STATE AT EACH CHOICE"), Qt::Key_Return);
    }
    if (place && host.to_place) {
        buttons.emplace_back(ChoicePicker::Cap(QStringLiteral("north"), QStringLiteral("Y")) + QStringLiteral("  RETURN TO WHERE YOU WERE"), Qt::Key_Y);
    }
    buttons.emplace_back(ChoicePicker::Cap(QStringLiteral("east"), QStringLiteral("ESC")) + QStringLiteral("  BACKLOG"), Qt::Key_Escape);
    p.setFont(meta_font);
    double x = card.right() - 24 * s;
    for (auto button = buttons.rbegin(); button != buttons.rend(); ++button) {
        const double wide = meta.horizontalAdvance(button->first) + 18 * s;
        const QRectF area(x - wide, foot + 10 * s, wide, 28 * s);
        p.setPen(QPen(colours.rule, 1));
        p.setBrush(area.contains(mapFromGlobal(QCursor::pos())) ? Faded(colours.txt, 0.06) : QColor(Qt::transparent));
        p.drawRoundedRect(area, 6 * s, 6 * s);
        p.setBrush(Qt::NoBrush);
        p.setPen(colours.txt);
        p.drawText(area, Qt::AlignCenter, button->first);
        hits.push_back({area, button->second});
        x -= wide + 10 * s;
    }
    const double left_wide = std::max(0.0, x - card.left() - 32 * s);
    p.setPen(notice.isEmpty() ? colours.dim : colours.accent);
    const QString said = !notice.isEmpty() ? notice : map.stops.empty() ? QString() : QStringLiteral("↑ / ↓ CHOICE  ·  %1 / %2 PAGE").arg(ChoicePicker::Cap(QStringLiteral("l1"), QStringLiteral("PGUP")), ChoicePicker::Cap(QStringLiteral("r1"), QStringLiteral("PGDN")));
    p.drawText(QRectF(card.left() + 24 * s, foot + 8 * s, left_wide, 32 * s), Qt::AlignLeft | Qt::AlignVCenter, meta.elidedText(said, Qt::ElideRight, left_wide));
}

void ChoicesOverlay::mouseMoveEvent(QMouseEvent* event) {
    const int now = StopAt(event->position());
    if (now != hover || event->position().y() > ListRect().bottom()) {
        hover = now;
        update();
    }
}

void ChoicesOverlay::leaveEvent(QEvent*) {
    hover = -1;
    update();
}

void ChoicesOverlay::mousePressEvent(QMouseEvent* event) {
    event->accept();
    if (event->button() == Qt::RightButton || event->button() == Qt::BackButton) {
        Leave();
        return;
    }
    for (const Hit& hit : hits) {
        if (hit.rect.contains(event->position())) {
            Key(hit.key);
            return;
        }
    }
    if (const int stop = StopAt(event->position()); stop >= 0) {
        Choose(stop);
    } else if (!card.contains(event->position())) {
        Leave();
    }
}

void ChoicesOverlay::wheelEvent(QWheelEvent* event) {
    event->accept();
    if (tops.empty()) {
        return;
    }
    scroll_target = std::clamp(scroll_target - event->angleDelta().y() * 0.6, 0.0, std::max(0.0, tops.back() - ListRect().height()));
    Animate();
}

void ChoicesOverlay::keyPressEvent(QKeyEvent* event) {
    event->accept(); // none of them is the backlog's or the game's
    if (event->spontaneous() && ChoicePicker::KeysUsed()) {
        ChoicePicker::KeysUsed()();
    }
    Key(event->key());
}

} // namespace Home
