// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "pad_picture.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <QFile>
#include "../../shared/reader/qt/reduced_motion.h"

namespace Home {

namespace {

constexpr int WidestPicture = 1400; ///< Of the drawing itself; a larger window's is made larger

std::uint32_t Rgb(const QColor& colour) {
    return static_cast<std::uint32_t>(colour.rgb()) & 0xFFFFFFu;
}

double Brightness(const QColor& c) {
    return 0.3 * c.redF() + 0.59 * c.greenF() + 0.11 * c.blueF();
}

bool SameLooks(const std::vector<Controllers::PadPartLook>& a, const std::vector<Controllers::PadPartLook>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& one, const auto& other) {
        return one.light == other.light && one.dark == other.dark && one.line == other.line && one.line_alpha == other.line_alpha;
    });
}

} // namespace

PadPicture::~PadPicture() {
    if (next.valid()) {
        next.wait();
    }
}

PadPicture::Frame PadPicture::Draw(const Controllers::PadModel& model, Frame wanted) {
    QImage& image = wanted.image;
    std::vector<std::uint32_t> points(static_cast<std::size_t>(image.width()) * static_cast<std::size_t>(image.height()));
    Controllers::DrawPad(model, wanted.pose, wanted.looks, image.width(), image.height(), points.data());
    for (int y = 0; y < image.height(); ++y) {
        std::copy_n(points.data() + static_cast<std::ptrdiff_t>(y) * image.width(), image.width(), reinterpret_cast<std::uint32_t*>(image.scanLine(y)));
    }
    return wanted;
}

void PadPicture::Paint(QPainter& p, const QRectF& area, const ControllerMap::Pad& pad, const PageTheme& look,
                       const std::function<PadKeyLook(const QString& id)>& key, const std::function<QString(const QString& id)>& label_of) {
    // Another controller: its model takes the place of the last one's.
    if (shown != pad.model) {
        if (next.valid()) {
            next.wait();
            next = {};
        }
        static const QByteArray file = [] {
            QFile resource(QStringLiteral(":/controllers/pads.bin"));
            return resource.open(QIODevice::ReadOnly) ? resource.readAll() : QByteArray();
        }();
        shown = pad.model;
        const QByteArray name = pad.model.toUtf8();
        model = Controllers::ReadPadModel(file.constData(), static_cast<std::size_t>(file.size()), std::string_view(name.constData(), static_cast<std::size_t>(name.size())));
        frame = {};
    }
    if (model.parts.empty()) {
        return;
    }

    // How each part looks, and the button that the controller is turned for.
    const QColor raised = look.raised.isValid() && look.raised.alpha() > 0 ? look.raised : QColor::fromRgb(Controllers::MixColours(Rgb(look.ground), Rgb(look.ink), 0.07f));
    const Controllers::PadPartLook plain = Controllers::PadTones(Rgb(look.ground), Rgb(raised), Rgb(look.ink));
    const std::uint32_t accent = Rgb(look.accent);
    std::vector<Controllers::PadPartLook> looks(model.parts.size(), plain);
    std::string turned_for;
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const Controllers::PadPart& part = model.parts[i];
        const bool known = std::any_of(pad.keys.begin(), pad.keys.end(), [&](const ControllerMap::Key& one) { return one.id.toStdString() == part.name; });
        if (!known) {
            looks[i].line_alpha = part.name == "body" || part.name == "cross" || part.name == "stick" || part.name == "lid" || part.name == "hinge" ? 1.0f : 0.6f;
            continue;
        }
        const PadKeyLook now = key(QString::fromStdString(part.name));
        if (now.lit > 0) {
            const float by = static_cast<float>(0.2 + 0.6 * now.lit);
            looks[i].light = Controllers::MixColours(plain.light, Rgb(look.ink), by);
            looks[i].dark = Controllers::MixColours(plain.dark, Rgb(look.ink), by * 0.8f);
        }
        if (now.chosen > 0) {
            looks[i].light = Controllers::MixColours(plain.light, accent, static_cast<float>(now.chosen));
            looks[i].dark = Controllers::MixColours(plain.dark, Controllers::MixColours(accent, 0, 0.24f), static_cast<float>(now.chosen));
            if (turned_for.empty() || part.kind == 3) {
                turned_for = part.name;
            }
        }
        if (now.outlined) {
            looks[i].line = accent;
        }
    }

    const double elapsed = clock.isValid() ? std::min(0.1, static_cast<double>(clock.restart()) / 1000) : 10;
    if (!clock.isValid()) {
        clock.start();
    }
    pose.still = ReaderUi::ReducedMotion();
    pose.Follow(model, turned_for, elapsed);

    const double fine = std::max(1.0, p.worldTransform().m11() * p.device()->devicePixelRatioF());
    const double shrink = std::min(1.0, WidestPicture / (area.width() * fine));
    const QSize size(std::max(8, static_cast<int>(std::lround(area.width() * fine * shrink))), std::max(8, static_cast<int>(std::lround(area.height() * fine * shrink))));
    if (next.valid() && next.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        frame = next.get();
    }
    const bool same = pose.still && frame.image.size() == size && std::abs(frame.pose.lean - pose.lean) < 1e-4f && std::abs(frame.pose.yaw - pose.yaw) < 1e-4f && SameLooks(frame.looks, looks);
    if (!next.valid() && !same) {
        Frame wanted{QImage(size, QImage::Format_ARGB32_Premultiplied), pose, std::move(looks)};
        if (frame.image.isNull()) {
            frame = Draw(model, std::move(wanted));
        } else {
            next = std::async(std::launch::async, [this, wanted = std::move(wanted)]() mutable { return Draw(model, std::move(wanted)); });
        }
    }
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(area, frame.image);

    // The marks on the buttons, as they stand in the picture shown.
    for (const ControllerMap::Key& one : pad.keys) {
        const int at = model.PartOf(one.id.toStdString());
        if (at < 0 || (one.glyph.isEmpty() && one.quiet)) {
            continue;
        }
        const Controllers::PadMark mark = Controllers::MarkOn(model, model.parts[static_cast<std::size_t>(at)], frame.pose, frame.image.width(), frame.image.height());
        const double seen = std::clamp((mark.facing - 0.35) / 0.2, 0.0, 1.0);
        if (seen <= 0) {
            continue;
        }
        const PadKeyLook now = key(one.id);
        // Over the accent the ink, unless the theme's accent is as bright as its ink.
        const bool over = now.lit > 0.5 || (now.chosen > 0.5 && std::abs(Brightness(look.accent) - Brightness(look.ink)) < 0.25);
        const QColor ink = over ? look.ground : look.ink;
        p.save();
        p.setOpacity(p.opacity() * seen);
        p.translate(area.topLeft());
        p.scale(area.width() / frame.image.width(), area.height() / frame.image.height());
        p.setTransform(QTransform(mark.to[0], mark.to[1], mark.to[2], mark.to[3], mark.to[4], mark.to[5]), true);
        if (!one.glyph.isEmpty()) {
            QPen pen(ink, 0.13);
            pen.setJoinStyle(Qt::RoundJoin);
            pen.setCapStyle(Qt::RoundCap);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawPath(one.glyph);
        } else if (const QString label = label_of(one.id); !label.isEmpty()) {
            QFont face = look.font(2, 10, 0.02);
            face.setPixelSize(100); // set by the painter's scale: whole pixels would jump
            p.scale(one.size / 100, one.size / 100);
            p.setFont(face);
            p.setPen(ink);
            p.drawText(QRectF(-400, -100, 800, 200), Qt::AlignCenter, label);
        }
        p.restore();
    }
    p.restore();
}

} // namespace Home
