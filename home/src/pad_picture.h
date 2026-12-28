// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <future>
#include <vector>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QString>
#include "controller_map.h"
#include "page_theme.h"
#include "../../shared/controllers/pad_model.h"

namespace Home {

/// How one button of a controller's picture looks now.
struct PadKeyLook {
    double chosen{};  ///< In the accent, this strongly (0: not chosen)
    double lit{};     ///< Pressed, or let go a moment ago: 1 to 0
    bool outlined{};  ///< Its edge in the accent
};

/**
 * A controller's model (shared/controllers/pads.bin), drifting a little, with its buttons as `key`
 * says and marked as `label_of` says. It is drawn on a thread of its own: Paint shows the newest
 * finished picture and never waits, but for the first one of a controller.
 */
class PadPicture {
public:
    PadPicture() = default;
    ~PadPicture();
    PadPicture(const PadPicture&) = delete;
    PadPicture& operator=(const PadPicture&) = delete;

    void Paint(QPainter& p, const QRectF& area, const ControllerMap::Pad& pad, const PageTheme& look,
               const std::function<PadKeyLook(const QString& id)>& key, const std::function<QString(const QString& id)>& label_of);

private:
    struct Frame {
        QImage image;
        Controllers::PadPose pose;
        std::vector<Controllers::PadPartLook> looks;
    };

    [[nodiscard]] static Frame Draw(const Controllers::PadModel& model, Frame wanted);

    QString shown;                ///< The model's name
    Controllers::PadModel model;  ///< Changed only while nothing is being drawn
    Controllers::PadPose pose;
    QElapsedTimer clock;
    Frame frame;
    std::future<Frame> next;
};

} // namespace Home
