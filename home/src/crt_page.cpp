// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "crt_page.h"

#include <algorithm>
#include <cmath>
#include <thread>
#include <utility>
#include <QCoreApplication>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTimer>
#include <QWheelEvent>
#include "crt_painter.h"
#include "reader/core/crt.h"
#include "reader/core/crt_frame.h"

namespace Home {

namespace Crt = Reader::Crt;

namespace {

// The panel, in the window's own units (a sheet 720 high).
constexpr double PanelLeast = 320, PanelMost = 400;
constexpr double EdgeLeft = 22, EdgeRight = 18;
constexpr double HeadLine = 44, FirstRow = 64, RowHeight = 42;
constexpr double ArrowWidth = 22, ValueWidth = 112;
constexpr double FootLine = 696;

QFont Sized(QFont font, double px) {
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(px))));
    return font;
}

QColor Faded(QColor colour, double alpha) {
    colour.setAlphaF(static_cast<float>(colour.alphaF() * alpha));
    return colour;
}

/// What is shown until a picture is here: a television's colour bars.
QImage Bars() {
    QImage out(640, 480, QImage::Format_RGB32);
    out.fill(QColor(16, 16, 16));
    QPainter p(&out);
    const auto row = [&p](const QList<QColor>& colours, int top, int height) {
        for (qsizetype i = 0; i < colours.size(); ++i) {
            const int left = static_cast<int>(i * 640 / colours.size());
            p.fillRect(left, top, static_cast<int>((i + 1) * 640 / colours.size()) - left, height, colours[i]);
        }
    };
    const QColor grey(191, 191, 191), yellow(191, 191, 0), cyan(0, 191, 191), green(0, 191, 0), magenta(191, 0, 191), red(191, 0, 0),
        blue(0, 0, 191), black(16, 16, 16);
    row({grey, yellow, cyan, green, magenta, red, blue}, 0, 320);
    row({blue, black, magenta, black, cyan, black, grey}, 320, 40);
    row({QColor(0, 33, 76), QColor(235, 235, 235), QColor(50, 0, 106), black, black, black}, 360, 120);
    return out;
}

} // namespace

CrtPage::CrtPage(QWidget* parent, PlaySettings& play_) : QWidget(parent), play(play_) {
    hide();
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus); // the page under it keeps the keys and hands them on (Key)
    setAttribute(Qt::WA_OpaquePaintEvent);
    parent->installEventFilter(this); // its size: the page covers the whole window
    // Only a signal's faults move, at a television's own pace.
    ticker = new QTimer(this);
    ticker->setInterval(33);
    connect(ticker, &QTimer::timeout, this, [this] {
        stale = true;
        update(PreviewArea());
    });
}

void CrtPage::SetStyle(const DictionaryPanel::Style& style_) {
    style = style_;
    Place();
    update();
}

void CrtPage::SetHdrDisplay(bool on) {
    if (hdr != on) {
        hdr = on;
        rows = Rows();
        at = std::clamp(at, 0, static_cast<int>(rows.size()) - 1);
        update();
    }
}

bool CrtPage::Open(const QList<Target>& targets_, int at_target) {
    if (style.scale <= 0 || !style.ink.isValid() || targets_.isEmpty()) {
        return false;
    }
    targets = targets_;
    target = std::clamp(at_target, 0, static_cast<int>(targets.size()) - 1);
    adjust = false;
    at = 1;
    hover = dragging = -1;
    ReadSource();
    Refresh();
    Place();
    show();
    raise();
    return true;
}

void CrtPage::Leave() {
    hide();
    ticker->stop();
    ++*frame_wanted;
    shown = QImage();
    frame = QImage();
    source = Source();
    if (closed) {
        closed();
    }
}

void CrtPage::Play(int which) const {
    if (sound) {
        sound(which);
    }
}

// ---- What is set ----

QList<CrtPage::Row> CrtPage::Rows() const {
    QList<Row> out{{Row::Scope}};
    const int screen = static_cast<int>(std::lround(values.value(QStringLiteral("screen"))));
    const auto& params = Crt::Params();
    const auto add = [&](bool adjusting) {
        for (int i = 0; i < Crt::kCount; ++i) {
            const Crt::Param& param = params[static_cast<std::size_t>(i)];
            if (!param.hidden && !param.display && param.adjust == adjusting && Crt::Applies(i, screen)) {
                out.append({Row::Param, i});
            }
        }
    };
    add(false);
    if (screen != Crt::ScreenOff) {
        if (targets.value(target).console.isEmpty() && in_menus) {
            out.append(Row{Row::Menus});
        }
        if (hdr) {
            out.append({Row::Param, Crt::kHdr});
        }
        out.append(Row{Row::Adjust});
        if (adjust) {
            add(true);
        }
    }
    if (OwnValues()) {
        out.append(Row{Row::Reset});
    }
    if (source.screenshots) {
        out.append(Row{Row::Another});
        out.append(Row{Row::Nsfw});
    }
    return out;
}

namespace {

/// What "Reset to defaults" puts back for all consoles: how the screen draws, not which one it is.
bool IsPutBack(int param) {
    const Crt::Param& one = Crt::Params()[static_cast<std::size_t>(param)];
    return !one.hidden && !one.display && param != Crt::kScreen && param != Crt::kFrame && param != Crt::kHdr;
}

} // namespace

bool CrtPage::OwnValues() const {
    const Target& one = targets.value(target);
    if (!one.console.isEmpty()) {
        return play.IsSet(CrtLayers::Key, one.console, one.game);
    }
    for (int i = 0; i < Crt::kCount; ++i) {
        const Crt::Param& param = Crt::Params()[static_cast<std::size_t>(i)];
        if (IsPutBack(i) && std::fabs(values.value(QString::fromLatin1(param.key)) - param.initial) > 0.0005) {
            return true;
        }
    }
    return false;
}

void CrtPage::Refresh() {
    const Target& one = targets.value(target);
    values = CrtLayers::Resolved(play, one.console, one.game);
    const Row held = rows.value(at);
    rows = Rows();
    // The row in hand stays in hand where it is still there.
    for (int i = 0; i < rows.size(); ++i) {
        if (rows[i].kind == held.kind && rows[i].param == held.param) {
            at = i;
        }
    }
    at = std::clamp(at, 0, static_cast<int>(rows.size()) - 1);
    const bool moves = values.value(QStringLiteral("signal")) > 0.5 &&
                       Crt::Applies(Crt::kSignal, static_cast<int>(std::lround(values.value(QStringLiteral("screen")))));
    if (moves && !ticker->isActive()) {
        ticker->start();
    } else if (!moves) {
        ticker->stop();
    }
    stale = true;
    RenderFrame();
    update();
}

void CrtPage::ReadSource() {
    source = source_of ? source_of(targets.value(target)) : Source();
    const Row held = rows.value(at);
    rows = Rows();
    for (int i = 0; i < rows.size(); ++i) {
        if (rows[i].kind == held.kind && rows[i].param == held.param) {
            at = i;
        }
    }
    at = std::clamp(at, 0, static_cast<int>(rows.size()) - 1);
    if (source.picture.isNull()) {
        source.picture = Bars();
        source.aspect = 4.0 / 3.0;
        source.lines = 480;
    }
    stale = true;
}

void CrtPage::SourceChanged() {
    ReadSource();
    RenderFrame();
    update();
}

void CrtPage::Store() {
    const Target& one = targets.value(target);
    CrtLayers::Store(play, values, one.console, one.game);
    play.Save();
    if (changed) {
        changed();
    }
    Refresh();
}

QString CrtPage::Label(const Row& row) const {
    switch (row.kind) {
    case Row::Scope:
        return QStringLiteral("Settings for");
    case Row::Menus:
        return QStringLiteral("Show in menus");
    case Row::Adjust:
        return QStringLiteral("Adjust");
    case Row::Reset:
        return targets.value(target).console.isEmpty() ? QStringLiteral("Reset to defaults")
               : targets.value(target).game.isEmpty()  ? QStringLiteral("Use all consoles' settings")
                                                       : QStringLiteral("Use the console's settings");
    case Row::Another:
        return QStringLiteral("New screenshot");
    case Row::Nsfw:
        return QStringLiteral("Allow NSFW");
    case Row::Param:
        break;
    }
    return QString::fromUtf8(Crt::Params()[static_cast<std::size_t>(row.param)].name);
}

QString CrtPage::ValueOf(const Row& row) const {
    switch (row.kind) {
    case Row::Scope:
        return targets.value(target).name;
    case Row::Menus:
        return in_menus() ? QStringLiteral("On") : QStringLiteral("Off");
    case Row::Another:
        return source.loading ? QStringLiteral("Loading…") : source.failed ? QStringLiteral("Couldn't load") : QString();
    case Row::Adjust:
    case Row::Reset:
    case Row::Nsfw:
        return {};
    case Row::Param:
        break;
    }
    const Crt::Param& param = Crt::Params()[static_cast<std::size_t>(row.param)];
    const double value = values.value(QString::fromLatin1(param.key));
    if (param.kind == Crt::Kind::Toggle) {
        return value >= 0.5 ? QStringLiteral("On") : QStringLiteral("Off");
    }
    if (param.kind == Crt::Kind::Choice) {
        for (const QString& entry : QString::fromUtf8(param.choices).split(u'|')) {
            if (entry.section(u'=', 0, 0).toInt() == static_cast<int>(std::lround(value))) {
                return entry.section(u'=', 1);
            }
        }
        return {};
    }
    const int hundredths = static_cast<int>(std::lround(value * 100));
    return param.low < 0 ? (hundredths > 0 ? QStringLiteral("+%1").arg(hundredths) : QString::number(hundredths))
                         : QStringLiteral("%1%").arg(hundredths);
}

double CrtPage::Along(const Row& row) const {
    if (row.kind != Row::Param) {
        return -1;
    }
    const Crt::Param& param = Crt::Params()[static_cast<std::size_t>(row.param)];
    if (param.kind != Crt::Kind::Slider) {
        return -1;
    }
    return (values.value(QString::fromLatin1(param.key)) - param.low) / (param.high - param.low);
}

void CrtPage::Move(int step) {
    const Row row = rows.value(at);
    switch (row.kind) {
    case Row::Scope:
        if (targets.size() < 2) {
            Play(3);
            return;
        }
        target = static_cast<int>((target + step + targets.size()) % targets.size());
        ReadSource();
        Refresh();
        Play(0);
        return;
    case Row::Menus:
        set_in_menus(!in_menus());
        Play(0);
        update();
        return;
    case Row::Adjust:
        if (adjust != (step > 0)) {
            adjust = step > 0;
            rows = Rows();
            Play(0);
            update();
        }
        return;
    case Row::Reset:
        return;
    case Row::Another:
        if (source.loading || !another) {
            Play(3);
            return;
        }
        another(targets.value(target));
        Play(1);
        SourceChanged();
        return;
    case Row::Nsfw:
        set_nsfw(!nsfw());
        Play(0);
        SourceChanged();
        return;
    case Row::Param:
        break;
    }
    const Crt::Param& param = Crt::Params()[static_cast<std::size_t>(row.param)];
    const QString key = QString::fromLatin1(param.key);
    const double now = values.value(key);
    double next = now;
    if (param.kind == Crt::Kind::Slider) {
        // A step back onto the row's own steps, from wherever the value stands.
        next = std::clamp(std::round((now + step * static_cast<double>(param.step)) / param.step) * param.step,
                          static_cast<double>(param.low), static_cast<double>(param.high));
    } else {
        const int count = static_cast<int>(param.high - param.low) + 1;
        next = (static_cast<int>(std::lround(now)) + step + count) % count;
    }
    if (std::fabs(next - now) < 0.0005) {
        Play(3);
        return;
    }
    values.insert(key, next);
    Store();
    Play(0);
}

void CrtPage::Take() {
    const Row row = rows.value(at);
    if (row.kind == Row::Adjust) {
        adjust = !adjust;
        rows = Rows();
        Play(1);
        update();
    } else if (row.kind == Row::Reset) {
        const Target& one = targets.value(target);
        if (one.console.isEmpty()) {
            for (int i = 0; i < Crt::kCount; ++i) {
                if (IsPutBack(i)) {
                    const Crt::Param& param = Crt::Params()[static_cast<std::size_t>(i)];
                    values.insert(QString::fromLatin1(param.key), param.initial);
                }
            }
            CrtLayers::Store(play, values, {}, {});
        } else {
            play.Clear(CrtLayers::Key, one.console, one.game);
        }
        play.Save();
        if (changed) {
            changed();
        }
        at = 1;
        rows.clear();
        Refresh();
        at = 1;
        Play(1);
        update();
    } else {
        Move(1);
    }
}

bool CrtPage::Key(int key) {
    const int count = static_cast<int>(rows.size());
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down:
        at = (at + (key == Qt::Key_Up ? count - 1 : 1)) % std::max(1, count);
        hover = -1;
        Play(0);
        update();
        return true;
    case Qt::Key_Left:
        Move(-1);
        return true;
    case Qt::Key_Right:
        Move(1);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        Take();
        return true;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        Play(2);
        Leave();
        return true;
    default:
        return true;
    }
}

// ---- Where things are ----

double CrtPage::Scale() const {
    return std::max(0.01, height() / 720.0);
}

QRectF CrtPage::PanelArea() const {
    // The rest of the window beside a 4:3 picture as high as it; a quarter of a 16:9 one.
    const double s = Scale();
    const double wide = std::clamp(width() - height() * 4.0 / 3.0, PanelLeast * s, PanelMost * s);
    return QRectF(width() - wide, 0, wide, height());
}

QRect CrtPage::PreviewArea() const {
    return QRectF(0, 0, PanelArea().left(), height()).toAlignedRect();
}

QRectF CrtPage::PictureArea() const {
    const QRectF room(0, 0, PanelArea().left(), height());
    QSizeF size(room.height() * source.aspect, room.height());
    if (size.width() > room.width()) {
        size = QSizeF(room.width(), room.width() / source.aspect);
    }
    return QRectF(QPointF(room.center().x() - size.width() / 2, room.center().y() - size.height() / 2), size);
}

QRectF CrtPage::RowArea(int row) const {
    // With every row there (HDR and Adjust open) they stand closer, to stay clear of Back.
    const double height = std::min(RowHeight, (FootLine - 26 - FirstRow) / std::max(1.0, static_cast<double>(rows.size())));
    return QRectF(0, FirstRow + row * height, PanelArea().width() / Scale(), height);
}

QPointF CrtPage::Panel(const QPointF& at_point) const {
    return QPointF((at_point.x() - PanelArea().left()) / Scale(), at_point.y() / Scale());
}

int CrtPage::RowAt(const QPointF& panel) const {
    if (panel.x() < 0) {
        return -1;
    }
    for (int i = 0; i < rows.size(); ++i) {
        if (RowArea(i).contains(panel)) {
            return i;
        }
    }
    return -1;
}

void CrtPage::Place() {
    if (parentWidget() != nullptr && geometry() != parentWidget()->rect()) {
        setGeometry(parentWidget()->rect());
        stale = true;
        if (isVisible()) {
            RenderFrame();
        }
    }
}

bool CrtPage::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        Place();
    }
    return QWidget::eventFilter(watched, event);
}

// ---- The preview ----

void CrtPage::RenderPicture() {
    const double ratio = devicePixelRatioF();
    const QSize size = (PictureArea().size() * ratio).toSize();
    const Crt::Values now = CrtLayers::ForCrt(values);
    QImage made;
    if (static_cast<int>(std::lround(now[Crt::kScreen])) != Crt::ScreenOff) {
        made = CrtPainter::Instance().Draw(source.picture, now, {source.lines, false}, size);
    }
    if (made.isNull()) {
        made = source.picture.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    made.setDevicePixelRatio(ratio);
    shown = made;
    stale = false;
}

void CrtPage::RenderFrame() {
    const Crt::Frame::FrameLook look = Crt::Frame::FrameLookOf(CrtLayers::ForCrt(values), true);
    const int wanted = ++*frame_wanted;
    if (look.colour <= 0 || width() < 16) {
        frame = QImage();
        return;
    }
    // The case is some time's work at a large size: drawn beside the window's thread, and the last
    // one asked for is the one kept.
    const double ratio = devicePixelRatioF();
    const QSize size = (QSizeF(PreviewArea().size()) * ratio).toSize();
    const QRectF picture(PictureArea().topLeft() * ratio, PictureArea().size() * ratio);
    const QPointer<CrtPage> self(this);
    std::shared_ptr<int> latest = frame_wanted;
    std::thread([self, latest, wanted, look, size, picture, ratio] {
        const std::vector<std::uint32_t> pixels =
            Crt::Frame::Draw(size.width(), size.height(), static_cast<float>(picture.left()), static_cast<float>(picture.top()),
                             static_cast<float>(picture.width()), static_cast<float>(picture.height()), true, look);
        if (pixels.empty()) {
            return;
        }
        QImage made = QImage(reinterpret_cast<const uchar*>(pixels.data()), size.width(), size.height(), size.width() * 4,
                             QImage::Format_ARGB32_Premultiplied)
                          .copy();
        made.setDevicePixelRatio(ratio);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, latest, wanted, made] {
            if (self && *latest == wanted) {
                self->frame = made;
                self->update();
            }
        });
    }).detach();
}

// ---- Drawing ----

void CrtPage::paintEvent(QPaintEvent* event) {
    if (stale) {
        RenderPicture();
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const QRect preview = PreviewArea();
    p.fillRect(preview, Qt::black);
    p.drawImage(PictureArea().topLeft(), shown);
    if (!frame.isNull()) {
        p.drawImage(QPointF(0, 0), frame);
    }
    if (preview.contains(event->rect())) {
        return;
    }

    const QRectF panel = PanelArea();
    const double s = Scale();
    p.setClipRect(panel);
    p.fillRect(panel, style.ground);
    p.translate(panel.topLeft());
    p.scale(s, s);
    p.fillRect(QRectF(0, 0, 1 / s, 720), Faded(style.rule, 1));

    p.setPen(style.ink);
    p.setFont(style.heading.pixelSize() > 0 ? Sized(style.heading, 17) : Sized(style.mono, 17));
    p.drawText(QPointF(EdgeLeft + 8, HeadLine), QStringLiteral("CRT FILTER"));

    const QFont value_face = Sized(style.mono, 12);
    for (int i = 0; i < rows.size(); ++i) {
        const Row& row = rows[i];
        const QRectF area = RowArea(i).adjusted(EdgeLeft, 0, -EdgeRight, 0);
        const bool held = i == at;
        if (held) {
            QLinearGradient lit(area.left(), 0, area.left() + area.width() * 0.85, 0);
            lit.setColorAt(0, Faded(style.accent, 0.30));
            lit.setColorAt(1, Faded(style.accent, 0));
            p.fillRect(area, lit);
        } else if (i == hover) {
            p.fillRect(area, Faded(style.ink, 0.05));
        }
        p.fillRect(QRectF(area.left(), area.bottom() - 1, area.width(), 1), Faded(style.rule, 0.6));
        if (const double along = Along(row); along >= 0) {
            p.fillRect(QRectF(area.left(), area.bottom() - 2, area.width() * along, 2), style.accent);
        }
        const QColor ink = held || i == hover ? style.ink : style.muted;
        const bool inner = row.kind == Row::Param && Crt::Params()[static_cast<std::size_t>(row.param)].adjust;
        const double left = area.left() + (inner ? 20 : 8);
        const double base = area.center().y() + 5;
        QFont name_face = Sized(style.row, 14.5);
        p.setFont(name_face);
        p.setPen(ink);
        p.drawText(QPointF(left, base), Label(row));

        if (row.kind == Row::Adjust) {
            // An arrow that points down while the rows under it are open.
            const QPointF middle(area.right() - ArrowWidth / 2, area.center().y());
            QPainterPath arrow;
            if (adjust) {
                arrow.moveTo(middle + QPointF(-5, -2.5));
                arrow.lineTo(middle + QPointF(0, 2.5));
                arrow.lineTo(middle + QPointF(5, -2.5));
            } else {
                arrow.moveTo(middle + QPointF(-2.5, -5));
                arrow.lineTo(middle + QPointF(2.5, 0));
                arrow.lineTo(middle + QPointF(-2.5, 5));
            }
            p.strokePath(arrow, QPen(ink, 1.6));
            continue;
        }
        if (row.kind == Row::Reset) {
            continue;
        }
        if (row.kind == Row::Another) {
            p.setFont(value_face);
            p.drawText(QRectF(left, area.top(), area.right() - 8 - left, area.height()), Qt::AlignRight | Qt::AlignVCenter, ValueOf(row).toUpper());
            continue;
        }
        if (row.kind == Row::Nsfw) {
            const QRectF box(area.right() - 8 - 14, area.center().y() - 7, 14, 14);
            const bool on = nsfw();
            if (on) {
                p.fillRect(box, style.accent);
                QPainterPath tick;
                tick.moveTo(box.left() + 3, box.center().y());
                tick.lineTo(box.left() + 6, box.bottom() - 3.5);
                tick.lineTo(box.right() - 2.5, box.top() + 3.5);
                p.strokePath(tick, QPen(style.ground, 1.8));
            } else {
                p.setPen(QPen(ink, 1.2));
                p.drawRect(box.adjusted(0.6, 0.6, -0.6, -0.6));
            }
            continue;
        }
        const double name_right = left + QFontMetricsF(name_face).horizontalAdvance(Label(row)) + 8;
        const double value_right = area.right() - ArrowWidth;
        const double value_left = std::max(name_right + ArrowWidth, value_right - ValueWidth);
        // A long value is set smaller before it is cut.
        QFont face = value_face;
        QString said = ValueOf(row).toUpper();
        for (double size = 11.5; size >= 9 && QFontMetricsF(face).horizontalAdvance(said) > value_right - value_left; size -= 0.5) {
            face = Sized(style.mono, size);
        }
        p.setFont(face);
        said = QFontMetricsF(face).elidedText(said, Qt::ElideRight, value_right - value_left);
        p.drawText(QRectF(value_left, area.top(), value_right - value_left, area.height()), Qt::AlignCenter, said);
        for (const int side : {-1, 1}) {
            const QPointF middle(side < 0 ? value_left - ArrowWidth / 2 : area.right() - ArrowWidth / 2, area.center().y());
            QPainterPath arrow;
            arrow.moveTo(middle + QPointF(side * -2.5, -4.5));
            arrow.lineTo(middle + QPointF(side * 2.5, 0));
            arrow.lineTo(middle + QPointF(side * -2.5, 4.5));
            p.strokePath(arrow, QPen(i == hover && hover_arrow == side ? style.accent : ink, 1.5));
        }
    }

    p.setFont(Sized(style.mono, 12));
    p.setPen(hover == -2 ? style.ink : style.muted);
    p.drawText(QPointF(EdgeLeft + 8, FootLine), QStringLiteral("‹ BACK"));
}

// ---- The mouse ----

namespace {

/// Which arrow of a row is at x: -1, 1 or 0.
int ArrowAt(double x, double wide) {
    const double right = wide - EdgeRight;
    if (x >= right - ArrowWidth && x <= right) {
        return 1;
    }
    const double left = right - 2 * ArrowWidth - ValueWidth;
    return x >= left - 4 && x <= left + ArrowWidth + 4 ? -1 : 0;
}

} // namespace

void CrtPage::SetSlider(int row, double x) {
    const QRectF area = RowArea(row).adjusted(EdgeLeft, 0, -EdgeRight, 0);
    const Crt::Param& param = Crt::Params()[static_cast<std::size_t>(rows[row].param)];
    const double along = std::clamp((x - area.left()) / area.width(), 0.0, 1.0);
    const double value = param.low + std::round(along * (param.high - param.low) / param.step) * param.step;
    const QString key = QString::fromLatin1(param.key);
    if (std::fabs(values.value(key) - value) > 0.0005) {
        values.insert(key, value);
        Store();
    }
}

void CrtPage::mousePressEvent(QMouseEvent* event) {
    event->accept();
    if (event->button() == Qt::BackButton || event->button() == Qt::RightButton) {
        Key(Qt::Key_Escape);
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    const QPointF place = Panel(event->position());
    if (place.x() >= 0 && place.y() > FootLine - 22) {
        Key(Qt::Key_Escape);
        return;
    }
    const int row = RowAt(place);
    if (row < 0) {
        return;
    }
    at = row;
    const int arrow = ArrowAt(place.x(), PanelArea().width() / Scale());
    const Row::Kind kind = rows[row].kind;
    if (kind == Row::Adjust || kind == Row::Reset) {
        Take();
    } else if (Along(rows[row]) >= 0 && (arrow == 0 || place.y() > RowArea(row).bottom() - 10)) {
        dragging = row;
        SetSlider(row, place.x());
    } else {
        Move(arrow < 0 ? -1 : 1);
    }
    update();
}

void CrtPage::mouseMoveEvent(QMouseEvent* event) {
    event->accept();
    const QPointF place = Panel(event->position());
    if (dragging >= 0 && dragging < rows.size()) {
        SetSlider(dragging, place.x());
        return;
    }
    const int before = hover, before_arrow = hover_arrow;
    hover = place.x() >= 0 && place.y() > FootLine - 22 ? -2 : RowAt(place);
    hover_arrow = hover >= 0 ? ArrowAt(place.x(), PanelArea().width() / Scale()) : 0;
    setCursor(hover == -1 ? Qt::ArrowCursor : Qt::PointingHandCursor);
    if (hover != before || hover_arrow != before_arrow) {
        update(PanelArea().toAlignedRect());
    }
}

void CrtPage::mouseReleaseEvent(QMouseEvent* event) {
    event->accept();
    dragging = -1;
}

void CrtPage::wheelEvent(QWheelEvent* event) {
    event->accept();
    const int row = RowAt(Panel(event->position()));
    const int turn = event->angleDelta().y() + event->angleDelta().x();
    if (row < 0 || turn == 0 || rows[row].kind == Row::Adjust || rows[row].kind == Row::Reset ||
        rows[row].kind == Row::Another || rows[row].kind == Row::Nsfw) {
        return;
    }
    at = row;
    Move(turn > 0 ? 1 : -1);
}

void CrtPage::ClickAt(const QPointF& sheet) {
    const QPointF place(sheet.x() * width() / 1280.0, sheet.y() * height() / 720.0);
    QMouseEvent press(QEvent::MouseButtonPress, place, mapToGlobal(place), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    mousePressEvent(&press);
    QMouseEvent release(QEvent::MouseButtonRelease, place, mapToGlobal(place), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    mouseReleaseEvent(&release);
}

} // namespace Home
