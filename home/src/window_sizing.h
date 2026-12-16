// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QPointer>
#include <QRect>
#include <QTimer>

class QScreen;
class QWidget;

namespace Home {

/// Owns the normal window's geometry. The core keeps control of the picture inside it.
class WindowSizing final : public QObject {
public:
    void PlaceFirst(QWidget* window);
    bool Remember() const;
    void SetRemember(bool remember);
    bool AutomaticFit() const;
    void SetAutomaticFit(bool fit);

    /// The picture rectangle is in device pixels. An empty one means the core has no reliable shape.
    void BeginGame(std::function<QRect()> picture);
    void EndGame();
    void AspectChanged();
    bool CanFit() const;
    void Fit();

private:
    bool eventFilter(QObject*, QEvent* event) override;
    bool Normal() const;
    QRect Room() const;
    void Place(QSize size, QPoint centre);
    void SaveSize();
    void Settled();
    void Sample();
    QSize Picture() const;
    void Fit(QSize picture);

    QWidget* top{};
    QPointer<QScreen> monitor;
    QPointer<QScreen> library_monitor;
    QRect library;
    std::function<QRect()> read_picture;
    QTimer settle;
    QTimer sample;
    int remaining{};
    QSize previous;
    int stable{};
    bool fitted{};
};

} // namespace Home
