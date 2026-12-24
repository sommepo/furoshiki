// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "crt_page.h"

#include <algorithm>
#include <cmath>
#include <thread>
#include <utility>
#include <QCoreApplication>
#include <QPainter>
#include <QPointer>
#include <QTimer>
#include "crt_painter.h"
#include "reader/core/crt.h"
#include "reader/core/crt_frame.h"

namespace Home {

namespace Crt = Reader::Crt;

namespace {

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

CrtPage::CrtPage(QWidget* parent, PlaySettings& play_) : SidePage(parent, QStringLiteral("CRT FILTER")), play(play_) {
    // Only a signal's faults move, at a television's own pace.
    ticker = new QTimer(this);
    ticker->setInterval(33);
    connect(ticker, &QTimer::timeout, this, [this] {
        stale = true;
        update(PreviewArea());
    });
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
    if (!Dressed() || targets_.isEmpty()) {
        return false;
    }
    targets = targets_;
    target = std::clamp(at_target, 0, static_cast<int>(targets.size()) - 1);
    adjust = false;
    at = 1;
    ReadSource();
    Refresh();
    ShowPage();
    return true;
}

void CrtPage::Left() {
    ticker->stop();
    ++*frame_wanted;
    shown = QImage();
    frame = QImage();
    source = Source();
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

// ---- The preview ----

QRectF CrtPage::PictureArea() const {
    const QRectF room(0, 0, PanelArea().left(), height());
    QSizeF size(room.height() * source.aspect, room.height());
    if (size.width() > room.width()) {
        size = QSizeF(room.width(), room.width() / source.aspect);
    }
    return QRectF(QPointF(room.center().x() - size.width() / 2, room.center().y() - size.height() / 2), size);
}

void CrtPage::Resized() {
    stale = true;
    if (isVisible()) {
        RenderFrame();
    }
}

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

void CrtPage::PaintPreview(QPainter& p) {
    if (stale) {
        RenderPicture();
    }
    p.drawImage(PictureArea().topLeft(), shown);
    if (!frame.isNull()) {
        p.drawImage(QPointF(0, 0), frame);
    }
}

// ---- The panel's rows ----

int CrtPage::Count() const {
    return static_cast<int>(rows.size());
}

SidePage::Line CrtPage::LineOf(int index) const {
    const Row row = rows.value(index);
    Line line;
    line.label = Label(row);
    line.value = ValueOf(row);
    switch (row.kind) {
    case Row::Scope:
    case Row::Menus:
        line.kind = Line::Steps;
        break;
    case Row::Param:
        line.kind = Along(row) >= 0 ? Line::Slider : Line::Steps;
        line.along = std::max(0.0, Along(row));
        line.inner = Crt::Params()[static_cast<std::size_t>(row.param)].adjust;
        break;
    case Row::Adjust:
        line.kind = Line::Opens;
        line.on = adjust;
        break;
    case Row::Nsfw:
        line.kind = Line::Tick;
        line.on = nsfw();
        break;
    case Row::Reset:
    case Row::Another:
        break;
    }
    return line;
}

void CrtPage::Slide(int row, double along) {
    const Crt::Param& param = Crt::Params()[static_cast<std::size_t>(rows[row].param)];
    const double value = param.low + std::round(along * (param.high - param.low) / param.step) * param.step;
    const QString key = QString::fromLatin1(param.key);
    if (std::fabs(values.value(key) - value) > 0.0005) {
        values.insert(key, value);
        Store();
    }
}

} // namespace Home
