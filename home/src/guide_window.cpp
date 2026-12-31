// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QUrl>
#include <QWheelEvent>
#include "guide_window.h"
#include "services.h"
#include "vn_guides.h"

namespace Home {

GuidePlace GuidePlace::Read(const QByteArray& json) {
    GuidePlace place;
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    place.slug = object.value(QStringLiteral("slug")).toString();
    place.title = object.value(QStringLiteral("title")).toString();
    const QJsonObject section = object.value(QStringLiteral("section")).toObject();
    place.section = section.value(QStringLiteral("title")).toString();
    place.sub = section.value(QStringLiteral("sub")).toString();
    place.done = object.value(QStringLiteral("done")).toInt();
    place.total = object.value(QStringLiteral("total")).toInt();
    const auto steps_of = [](const QJsonObject& from) {
        QList<Step> steps;
        for (const QJsonValue& value : from.value(QStringLiteral("steps")).toArray()) {
            const QJsonObject each = value.toObject();
            Step step{each.value(QStringLiteral("id")).toString(), each.value(QStringLiteral("text")).toString(),
                      each.value(QStringLiteral("note")).toString(), each.value(QStringLiteral("group")).toString(),
                      each.value(QStringLiteral("done")).toBool(), each.value(QStringLiteral("place")).toString()};
            if (!step.id.isEmpty()) {
                steps.append(step);
            }
        }
        return steps;
    };
    const auto name_of = [](const QString& name, const QString& sub) {
        return sub.isEmpty() ? name : name + QStringLiteral(" · ") + sub;
    };
    place.steps = steps_of(object);
    place.section_id = section.value(QStringLiteral("id")).toString();
    for (const QJsonValue& value : object.value(QStringLiteral("sections")).toArray()) {
        const QJsonObject each = value.toObject();
        if (QList<Step> steps = steps_of(each); !steps.isEmpty()) {
            place.sections.append({each.value(QStringLiteral("id")).toString(),
                                   name_of(each.value(QStringLiteral("title")).toString(), each.value(QStringLiteral("sub")).toString()), std::move(steps)});
        }
    }
    if (place.sections.isEmpty() && !place.steps.isEmpty()) {
        place.sections.append({place.section_id, name_of(place.section, place.sub), place.steps});
    }
    return place;
}

QString GuidePlace::Line(const Step& step) {
    QString text = step.text.simplified();
    if (!step.note.simplified().isEmpty()) {
        text += QStringLiteral("\n") + step.note.simplified();
    }
    return text;
}

GuideList* GuideList::Open(QWidget* over, const Colours& colours, VnGuides* guides) {
    auto* list = new GuideList(over, QStringLiteral("Guide steps"), {}, -1, colours, {}, {}, QString());
    list->own = guides;
    list->Refresh();
    list->Start();
    return list;
}

GuideList* GuideList::Open(QWidget* over, const Colours& colours, const QString& service, const QString& game_id, std::function<void()> changed) {
    auto* list = new GuideList(over, QStringLiteral("Guide steps"), {}, -1, colours, {}, {}, QString());
    list->service = service;
    list->game_id = game_id;
    list->changed = std::move(changed);
    list->said = QStringLiteral("Loading guide…");
    list->Ask();
    list->Start();
    return list;
}

void GuideList::Start() {
    show();
    raise();
    setFocus(Qt::PopupFocusReason);
}

void GuideList::Refresh() {
    if (own == nullptr) {
        return;
    }
    GuidePlace place = own->Place();
    if (place.steps.isEmpty()) {
        rows.clear();
        filled = false;
        Say(own->Said());
        return;
    }
    said.clear();
    place.sections = {{QString(), place.section, place.steps}};
    Fill(place);
}

void GuideList::Ask() {
    const QString address = service + QStringLiteral("/api/guide?all=1&game_id=") + QString::fromLatin1(QUrl::toPercentEncoding(game_id));
    Services::Ask(this, address, QByteArray(), QString(), 20, [this](const Services::Answer& answer) {
        const GuidePlace place = answer.Ok() ? GuidePlace::Read(answer.body) : GuidePlace{};
        slug = place.slug;
        if (slug.isEmpty()) {
            Say(answer.Ok() ? QStringLiteral("No guide for this game") : QStringLiteral("Couldn't reach the guide service"));
            return;
        }
        said = place.sections.isEmpty() ? QStringLiteral("Section complete") : QString();
        Fill(place);
    });
}

void GuideList::Say(const QString& text) {
    said = text;
    Animate();
}

void GuideList::Fill(const GuidePlace& place) {
    rows.clear();
    int next = -1, here = -1;
    title = place.sections.size() == 1 ? place.sections.front().title : place.title;
    for (const GuidePlace::Section& section : place.sections) {
        if (place.sections.size() > 1) {
            rows.push_back({section.title, {}, {}});
        }
        for (const GuidePlace::Step& step : section.steps) {
            if (!step.done) {
                const int at = static_cast<int>(rows.size());
                next = next < 0 ? at : next;
                if (here < 0 && section.id == place.section_id) {
                    here = at;
                }
            }
            rows.push_back({step.text.simplified(), step.note.simplified(), step.id, step.done});
        }
    }
    Layout();
    if (!filled) {
        // Opened at the step to do; at the last one where all are done.
        filled = true;
        const int last = static_cast<int>(rows.size()) - 1;
        Choose(here >= 0 ? here : next >= 0 ? next : last);
        target = std::clamp(chosen < static_cast<int>(rows.size()) ? rows[static_cast<size_t>(chosen)].y - ListArea().height() / 3 : 0.0, 0.0,
                            std::max(0.0, Tall() - ListArea().height()));
        top = target;
    }
    Animate();
}

QFont GuideList::NoteFont() const {
    QFont font = colours.row;
    if (font.pixelSize() > 0) {
        font.setPixelSize(std::max(1, static_cast<int>(std::lround(font.pixelSize() * 0.8))));
    } else if (font.pointSizeF() > 0) {
        font.setPointSizeF(font.pointSizeF() * 0.8);
    }
    return font;
}

QRectF GuideList::Card() const {
    const double s = colours.scale > 0 ? colours.scale : 1;
    const double w = std::min(760 * s, width() * 0.9), h = height() * 0.84;
    return {(width() - w) / 2, (height() - h) / 2, w, h};
}

QRectF GuideList::ListArea() const {
    const double s = colours.scale > 0 ? colours.scale : 1;
    return Card().adjusted(0, 56 * s, 0, -40 * s);
}

double GuideList::Tall() const {
    return rows.empty() ? 0 : rows.back().y + rows.back().height;
}

void GuideList::Layout() {
    const double s = colours.scale > 0 ? colours.scale : 1;
    const double wide = Card().width() - 80 * s;
    const QFontMetricsF text(colours.row), note(NoteFont()), head(colours.title);
    const auto tall = [&](const QFontMetricsF& metrics, const QString& words) {
        return words.isEmpty() ? 0.0 : metrics.boundingRect(QRectF(0, 0, wide, 100000), Qt::TextWordWrap, words).height();
    };
    double y = 0;
    for (Row& row : rows) {
        row.y = y;
        row.height = row.id.isEmpty() ? head.height() + 30 * s : tall(text, row.text) + (row.note.isEmpty() ? 0 : tall(note, row.note) + 3 * s) + 22 * s;
        y += row.height;
    }
}

int GuideList::StepFrom(int from, int by) const {
    const int count = static_cast<int>(rows.size());
    for (int i = from + by; i >= 0 && i < count; i += by) {
        if (!rows[static_cast<size_t>(i)].id.isEmpty()) {
            return i;
        }
    }
    return from;
}

void GuideList::Choose(int index) {
    if (rows.empty()) {
        return;
    }
    chosen = std::clamp(index, 0, static_cast<int>(rows.size()) - 1);
    if (rows[static_cast<size_t>(chosen)].id.isEmpty()) {
        chosen = StepFrom(chosen, 1);
    }
    const Row& row = rows[static_cast<size_t>(chosen)];
    // The first step of a section brings the section's title into view with it.
    const double from = chosen > 0 && rows[static_cast<size_t>(chosen) - 1].id.isEmpty() ? rows[static_cast<size_t>(chosen) - 1].y : row.y;
    const double room = ListArea().height();
    if (from < target) {
        target = from;
    } else if (row.y + row.height > target + room) {
        target = row.y + row.height - room;
    }
    target = std::clamp(target, 0.0, std::max(0.0, Tall() - room));
    Animate();
}

void GuideList::Press(int index) {
    if (index < 0 || index >= static_cast<int>(rows.size()) || rows[static_cast<size_t>(index)].id.isEmpty()) {
        return;
    }
    Choose(index);
    Row& row = rows[static_cast<size_t>(index)];
    if (own != nullptr) {
        const int step = row.id.toInt();
        own->GoTo(row.done ? step : step + 1); // which has Refresh called
        return;
    }
    row.done = !row.done;
    unsent.append({row.id, row.done});
    said.clear();
    Send();
    Animate();
}

void GuideList::Send() {
    if (sending || unsent.isEmpty()) {
        return;
    }
    sending = true;
    const auto [id, done] = unsent.takeFirst();
    const QByteArray body = QJsonDocument(QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("done"), done}}).toJson(QJsonDocument::Compact);
    const QString address = service + QStringLiteral("/api/guide/") + QString::fromLatin1(QUrl::toPercentEncoding(slug)) + QStringLiteral("/tick");
    // Asked for by the window under the list, so that a list closed at once still has its last step kept.
    Services::Ask(parentWidget(), address, body, QString(), 20, [list = QPointer(this), changed = changed](const Services::Answer& answer) {
        if (changed) {
            changed();
        }
        if (list == nullptr) {
            return;
        }
        list->sending = false;
        if (answer.Ok()) {
            list->Send();
            return;
        }
        list->unsent.clear();
        list->Say(QStringLiteral("Couldn't save guide progress"));
        list->Ask(); // what the service has
    });
}

QString GuideList::Said() const {
    if (chosen < 0 || chosen >= static_cast<int>(rows.size())) {
        return said;
    }
    const auto done = std::count_if(rows.begin(), rows.end(), [](const Row& row) { return row.done; });
    const auto steps = std::count_if(rows.begin(), rows.end(), [](const Row& row) { return !row.id.isEmpty(); });
    return QStringLiteral("%1/%2 %3 %4").arg(done).arg(steps).arg(rows[static_cast<size_t>(chosen)].done ? QStringLiteral("[x]") : QStringLiteral("[ ]"),
                                                                rows[static_cast<size_t>(chosen)].text);
}

bool GuideList::Key(int key) {
    if (leaving) {
        return true;
    }
    const auto page = [this](int by) {
        const double to = (rows.empty() ? 0.0 : rows[static_cast<size_t>(chosen)].y) + by * ListArea().height() * 0.8;
        int at = chosen;
        for (int next = StepFrom(at, by); next != at; next = StepFrom(at, by)) {
            at = next;
            if (by > 0 ? rows[static_cast<size_t>(at)].y >= to : rows[static_cast<size_t>(at)].y <= to) {
                break;
            }
        }
        Choose(at);
    };
    switch (key) {
    case Qt::Key_Up:
        Choose(StepFrom(chosen, -1));
        break;
    case Qt::Key_Down:
    case Qt::Key_Tab:
        Choose(StepFrom(chosen, 1));
        break;
    case Qt::Key_PageUp:
    case Qt::Key_Left:
        page(-1);
        break;
    case Qt::Key_PageDown:
    case Qt::Key_Right:
        page(1);
        break;
    case Qt::Key_Home:
        Choose(0);
        break;
    case Qt::Key_End:
        Choose(static_cast<int>(rows.size()) - 1);
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        Press(chosen);
        break;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        Leave();
        break;
    default:
        break; // nothing reaches the game while the card is up
    }
    return true;
}

int GuideList::RowAt(const QPointF& at) const {
    const QRectF area = ListArea();
    if (!area.contains(at)) {
        return -1;
    }
    const double y = at.y() - area.top() + top;
    const auto row = std::find_if(rows.begin(), rows.end(), [y](const Row& each) { return y >= each.y && y < each.y + each.height; });
    return row == rows.end() || row->id.isEmpty() ? -1 : static_cast<int>(row - rows.begin());
}

void GuideList::mouseMoveEvent(QMouseEvent* event) {
    const int at = RowAt(event->position());
    if (at >= 0 && at != chosen) {
        chosen = at;
        update();
    }
    setCursor(at >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void GuideList::mousePressEvent(QMouseEvent* event) {
    if (leaving) {
        return;
    }
    if (event->button() == Qt::RightButton || event->button() == Qt::BackButton || !Card().contains(event->position())) {
        Leave();
    } else if (event->button() == Qt::LeftButton) {
        Press(RowAt(event->position()));
    }
}

void GuideList::wheelEvent(QWheelEvent* event) {
    target = std::clamp(target - event->angleDelta().y() * 0.8, 0.0, std::max(0.0, Tall() - ListArea().height()));
    Animate();
}

void GuideList::resizeEvent(QResizeEvent*) {
    Layout();
    Choose(chosen);
}

void GuideList::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const double s = colours.scale > 0 ? colours.scale : 1;
    const QRectF card = Card(), area = ListArea();
    PaintGround(p, card);
    const double left = card.left() + 48 * s, wide = card.width() - 80 * s;
    p.save();
    p.setClipRect(area);
    if (rows.empty()) {
        p.setFont(colours.row);
        p.setPen(colours.dim);
        p.drawText(area.adjusted(24 * s, 16 * s, -24 * s, 0), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, said);
    }
    const QFont note_font = NoteFont();
    for (size_t i = 0; i < rows.size(); ++i) {
        const Row& row = rows[i];
        const double y = area.top() + row.y - top;
        if (y + row.height < area.top() || y > area.bottom()) {
            continue;
        }
        if (row.id.isEmpty()) {
            p.setFont(colours.title);
            p.setPen(colours.dim);
            p.drawText(QRectF(card.left() + 24 * s, y, card.width() - 48 * s, row.height - 6 * s), Qt::AlignLeft | Qt::AlignBottom,
                       QFontMetricsF(colours.title).elidedText(row.text.toUpper(), Qt::ElideRight, card.width() - 48 * s));
            continue;
        }
        if (static_cast<int>(i) == chosen) {
            QColor lit = colours.accent;
            lit.setAlphaF(0.16F);
            p.setPen(Qt::NoPen);
            p.setBrush(lit);
            p.drawRoundedRect(QRectF(card.left() + 8 * s, y + 2 * s, card.width() - 24 * s, row.height - 4 * s), 7 * s, 7 * s);
        }
        // The box, with a tick in it when the step is done.
        const double line = QFontMetricsF(colours.row).height();
        const QRectF box(card.left() + 21 * s, y + 11 * s + (line - 15 * s) / 2, 15 * s, 15 * s);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(row.done ? colours.sel : colours.dim, 1.3 * s));
        p.drawRoundedRect(box, 3 * s, 3 * s);
        if (row.done) {
            QPainterPath tick(box.center() + QPointF(-4, 0.2) * s);
            tick.lineTo(box.center() + QPointF(-1.2, 3) * s);
            tick.lineTo(box.center() + QPointF(4.2, -3.2) * s);
            p.setPen(QPen(colours.sel, 1.8 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(tick);
        }
        p.setFont(colours.row);
        p.setPen(row.done ? colours.dim : colours.txt);
        QRectF drawn;
        p.drawText(QRectF(left, y + 11 * s, wide, row.height), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, row.text, &drawn);
        if (!row.note.isEmpty()) {
            p.setFont(note_font);
            p.setPen(colours.dim);
            p.drawText(QRectF(left, drawn.bottom() + 3 * s, wide, row.height), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, row.note);
        }
    }
    p.restore();
    if (Tall() > area.height()) {
        const double h = std::max(24 * s, area.height() * area.height() / Tall());
        const double y = area.top() + (area.height() - h) * top / (Tall() - area.height());
        QColor bar = colours.dim;
        bar.setAlphaF(0.6F);
        p.setPen(Qt::NoPen);
        p.setBrush(bar);
        p.drawRoundedRect(QRectF(card.right() - 9 * s, y, 3 * s, h), 1.5 * s, 1.5 * s);
    }
    PaintFoot(p, card, QStringLiteral("ENTER CHECK/UNCHECK · ESC BACK"));
    // How many are done; or why the last press was not kept.
    const auto done = std::count_if(rows.begin(), rows.end(), [](const Row& row) { return row.done; });
    const auto steps = std::count_if(rows.begin(), rows.end(), [](const Row& row) { return !row.id.isEmpty(); });
    if (steps > 0) {
        p.setFont(colours.title);
        p.setPen(said.isEmpty() ? colours.dim : colours.txt);
        p.drawText(QRectF(card.left() + 24 * s, card.bottom() - 40 * s, card.width() - 48 * s, 40 * s), Qt::AlignRight | Qt::AlignVCenter,
                   said.isEmpty() ? QStringLiteral("%1 / %2").arg(done).arg(steps) : said.toUpper());
    }
}

GuideOverlay::GuideOverlay() : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    again = new QTimer(this);
    again->setInterval(30000);
    connect(again, &QTimer::timeout, this, [this] { Ask(); });
    // Where the game's window is now: it may move, or go full screen.
    follow = new QTimer(this);
    follow->setInterval(400);
    connect(follow, &QTimer::timeout, this, [this] { Place(); });
}

void GuideOverlay::Toggle(QWidget* over_, const QString& service_, const QString& game_id_) {
    if (isVisible() && game_id_ == game_id) {
        Close();
        return;
    }
    over = over_;
    own = nullptr;
    service = service_;
    game_id = game_id_;
    if (service.isEmpty()) {
        place = {};
        said = QStringLiteral("No guide service set up");
    } else if (place.slug.isEmpty()) {
        said = QStringLiteral("Loading guide…");
    }
    Place();
    show();
    raise();
    again->start();
    follow->start();
    Ask();
}

void GuideOverlay::Toggle(QWidget* over_, VnGuides* guides) {
    if (isVisible()) {
        Close();
        return;
    }
    over = over_;
    own = guides;
    service.clear();
    game_id.clear();
    again->start();
    follow->start();
    Refresh();
    show();
    raise();
}

void GuideOverlay::Refresh() {
    if (own != nullptr) {
        place = own->Place();
        said = own->Said();
    } else if (again->isActive()) {
        Ask();
    }
    if (again->isActive()) {
        Place();
        update();
    }
}

void GuideOverlay::Close() {
    again->stop();
    follow->stop();
    hide();
}

void GuideOverlay::Ask() {
    if (service.isEmpty() || game_id.isEmpty() || asking) {
        return;
    }
    asking = true;
    const QString address = service + QStringLiteral("/api/guide?game_id=") + QString::fromLatin1(QUrl::toPercentEncoding(game_id));
    Services::Ask(this, address, QByteArray(), QString(), 20, [this](const Services::Answer& answer) {
        asking = false;
        const GuidePlace read = answer.Ok() ? GuidePlace::Read(answer.body) : GuidePlace{};
        place = read;
        said = !read.slug.isEmpty() ? QString()
               : answer.Ok()        ? QStringLiteral("No guide for this game")
                                    : QStringLiteral("Couldn't reach the guide service");
        Place();
        update();
    });
}

int GuideOverlay::NextStep() const {
    for (int i = 0; i < place.steps.size(); ++i) {
        if (!place.steps[i].done) {
            return i;
        }
    }
    return -1;
}

void GuideOverlay::Done() {
    const int at = NextStep();
    if (own != nullptr) {
        if (isVisible() && at >= 0) {
            own->Move(1); // which calls Refresh
        }
        return;
    }
    if (!isVisible() || at < 0 || place.slug.isEmpty()) {
        return;
    }
    // Ticked here at once (the next step shows), then kept by the service and asked again.
    place.steps[at].done = true;
    ++place.done;
    update();
    const QByteArray body = QJsonDocument(QJsonObject{{QStringLiteral("id"), place.steps[at].id}, {QStringLiteral("done"), true}})
                                .toJson(QJsonDocument::Compact);
    const QString address = service + QStringLiteral("/api/guide/") + QString::fromLatin1(QUrl::toPercentEncoding(place.slug)) +
                            QStringLiteral("/tick");
    Services::Ask(this, address, body, QString(), 20, [this](const Services::Answer& answer) {
        if (!answer.Ok()) {
            said = QStringLiteral("Couldn't save: %1").arg(answer.error);
        }
        Ask();
    });
}

void GuideOverlay::Place() {
    if (over.isNull() || !over->isVisible() || over->window()->isMinimized()) {
        hide();
        return;
    }
    // In the top left corner of the game, a third of its width (at least 340 px, at most 560).
    const QRect game(over->mapToGlobal(QPoint(0, 0)), over->size());
    const int width = std::clamp(game.width() / 3, 340, 560);
    QFont text = font();
    text.setPointSizeF(13.5);
    const int step = NextStep();
    const QString shown = step >= 0 ? GuidePlace::Line(place.steps[step]) : said;
    const QString first = step >= 0 ? place.steps[step].text.simplified() : shown;
    const QRect room = QFontMetrics(text).boundingRect(QRect(0, 0, width - 36, 2000), Qt::TextWordWrap, first.isEmpty() ? QStringLiteral(" ") : first);
    QFont quiet = font();
    quiet.setPointSizeF(11);
    const QString note = step >= 0 ? place.steps[step].note.simplified() : QString();
    const int note_height = note.isEmpty() ? 0 : QFontMetrics(quiet).boundingRect(QRect(0, 0, width - 36, 2000), Qt::TextWordWrap, note).height() + 4;
    const int height = std::min(room.height() + note_height + 74, game.height() / 2);
    setGeometry(game.left() + 18, game.top() + 18, width, height);
    if (!isVisible() && again->isActive()) {
        show();
    }
}

void GuideOverlay::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    // Furoshiki's Kon: indigo glass, cream type, a vermilion rule.
    const QColor ground(16, 26, 58, 225), ink(236, 229, 211), muted(138, 147, 181), accent(217, 71, 43);
    QPainterPath card;
    card.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
    p.fillPath(card, ground);
    p.fillRect(QRectF(0, 12, 3, height() - 24), accent);
    QFont small = font();
    small.setPointSizeF(9);
    small.setLetterSpacing(QFont::PercentageSpacing, 106);
    QFont text = font();
    text.setPointSizeF(13.5);
    const int step = NextStep();
    const QRect inner = rect().adjusted(18, 12, -18, -10);
    // The guide and where it stands.
    QString head = place.slug.isEmpty() ? QStringLiteral("GUIDE") : (place.sub.isEmpty() ? place.section : place.section + QStringLiteral(" · ") + place.sub);
    p.setFont(small);
    p.setPen(muted);
    p.drawText(inner.left(), inner.top() + 12, QFontMetrics(small).elidedText(head.toUpper(), Qt::ElideRight, inner.width()));
    // The step to do, or what is known instead; its note under it, quieter.
    p.setFont(text);
    p.setPen(step >= 0 ? ink : muted);
    const QString shown = step >= 0 ? place.steps[step].text.simplified()
                          : !said.isEmpty() ? said
                                            : QStringLiteral("Section complete");
    QRect drawn;
    p.drawText(QRect(inner.left(), inner.top() + 22, inner.width(), inner.height() - 44), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, shown, &drawn);
    if (step >= 0 && !place.steps[step].note.simplified().isEmpty()) {
        QFont quiet = font();
        quiet.setPointSizeF(11);
        p.setFont(quiet);
        p.setPen(muted);
        p.drawText(QRect(inner.left(), drawn.bottom() + 4, inner.width(), inner.bottom() - drawn.bottom() - 22), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop,
                   place.steps[step].note.simplified());
    }
    // How far.
    p.setFont(small);
    p.setPen(muted);
    if (place.total > 0) {
        p.drawText(inner.left(), inner.bottom() - 2, QStringLiteral("%1 / %2").arg(place.done).arg(place.total));
    }
}

} // namespace Home
