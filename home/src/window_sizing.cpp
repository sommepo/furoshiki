// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "window_sizing.h"
#include "look.h"

#include <algorithm>
#include <QApplication>
#include <QCryptographicHash>
#include <QScreen>
#include <QSettings>
#include <QStyle>
#include <QWidget>
#include <QWindow>
#ifdef Q_OS_WIN
#include <QLibrary>
#include <qt_windows.h>
#endif

namespace Home {
namespace {

QString SizeKey(const QScreen* screen) {
    const QString id = screen->name() + QLatin1Char('|') + screen->serialNumber();
    const auto hash = QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("window/size/") + QString::fromLatin1(hash);
}

QSize Preferred(const QScreen* screen, QSize fallback) {
    // Frame margins are not known on first show. Use the same reference before and after it.
    const QSize room = screen->availableGeometry().size();
    QSettings settings;
    if (settings.value(QStringLiteral("window/remember"), false).toBool()) {
        const QSizeF fraction = settings.value(SizeKey(screen)).toSizeF();
        if (fraction.width() > 0 && fraction.width() <= 1 && fraction.height() > 0 && fraction.height() <= 1) {
            return QSize(qRound(room.width() * fraction.width()), qRound(room.height() * fraction.height()));
        }
    }
    return fallback;
}

} // namespace

void WindowSizing::PlaceFirst(QWidget* window) {
    top = window;
    monitor = top->screen();
    const QRect room = Room();
    Place(Preferred(monitor, FirstWindowSize(room.size())), room.center());

    settle.setSingleShot(true);
    settle.setInterval(350);
    connect(&settle, &QTimer::timeout, this, &WindowSizing::Settled);
    sample.setInterval(150);
    connect(&sample, &QTimer::timeout, this, &WindowSizing::Sample);
    top->installEventFilter(this);
}

bool WindowSizing::Remember() const {
    return QSettings().value(QStringLiteral("window/remember"), false).toBool();
}

void WindowSizing::SetRemember(bool remember) {
    QSettings().setValue(QStringLiteral("window/remember"), remember);
    if (remember) {
        SaveSize();
    }
}

bool WindowSizing::AutomaticFit() const {
    return QSettings().value(QStringLiteral("window/fit_game"), true).toBool();
}

void WindowSizing::SetAutomaticFit(bool fit) {
    QSettings().setValue(QStringLiteral("window/fit_game"), fit);
    AspectChanged();
}

bool WindowSizing::Normal() const {
    if (!top || !top->isVisible() || !top->screen() || top->isMaximized() || top->isFullScreen() || top->isMinimized()) {
        return false;
    }
#ifdef Q_OS_WIN
    using Arranged = BOOL(WINAPI*)(HWND);
    static const auto arranged = reinterpret_cast<Arranged>(QLibrary::resolve(QStringLiteral("user32"), "IsWindowArranged"));
    if (arranged) {
        return !arranged(reinterpret_cast<HWND>(top->winId()));
    }
#endif
    // Some window managers tile without setting a window state. Leave edge-to-edge
    // windows and corner tiles alone, including the small gaps around their frames.
    const QRect frame = top->frameGeometry();
    const QRect area = top->screen()->availableGeometry();
    const bool left = qAbs(frame.left() - area.left()) <= 10;
    const bool right = qAbs(frame.right() - area.right()) <= 10;
    const bool up = qAbs(frame.top() - area.top()) <= 10;
    const bool down = qAbs(frame.bottom() - area.bottom()) <= 10;
    return !(left && right) && !(up && down) && !((left || right) && (up || down));
}

QRect WindowSizing::Room() const {
    // Client coordinates in logical pixels. The native frame is known only after showing.
    const auto* handle = top->windowHandle();
    const QMargins frame = handle ? handle->frameMargins()
                                  : QMargins(0, top->style()->pixelMetric(QStyle::PM_TitleBarHeight), 0, 0);
    return top->screen()->availableGeometry().marginsRemoved(frame);
}

void WindowSizing::Place(QSize size, QPoint centre) {
    const QRect room = Room();
    if (room.isEmpty()) {
        return;
    }
    size = size.expandedTo(top->minimumSizeHint()).expandedTo(top->minimumSize()).boundedTo(room.size());
    QRect target(QPoint(), size);
    target.moveCenter(centre);
    target.moveLeft(std::clamp(target.left(), room.left(), room.right() - size.width() + 1));
    target.moveTop(std::clamp(target.top(), room.top(), room.bottom() - size.height() + 1));
    if (target != top->geometry()) {
        top->setGeometry(target);
    }
}

void WindowSizing::SaveSize() {
    // Never let the narrower game window replace the library preference.
    if (!Normal() || read_picture || fitted || monitor != top->screen() || !Remember()) {
        return;
    }
    const QSize room = monitor->availableGeometry().size();
    if (room.width() >= top->width() && room.height() >= top->height()) {
        QSettings().setValue(SizeKey(monitor), QSizeF(double(top->width()) / room.width(), double(top->height()) / room.height()));
    }
}

bool WindowSizing::eventFilter(QObject*, QEvent* event) {
    switch (event->type()) {
    case QEvent::Close:
        SaveSize();
        break;
    case QEvent::WindowStateChange:
    case QEvent::ScreenChangeInternal:
    case QEvent::Resize:
        sample.stop();
        settle.start();
        break;
    case QEvent::Move:
        settle.start();
        break;
    default:
        break;
    }
    return false;
}

void WindowSizing::Settled() {
    if (QApplication::mouseButtons() != Qt::NoButton) {
        settle.start();
        return;
    }
    if (!Normal()) {
        return;
    }
    const bool changed = monitor != top->screen();
    monitor = top->screen();
    const QRect room = Room();
    if (!read_picture && fitted) {
        fitted = false;
        if (library_monitor == monitor) {
            Place(library.size(), library.center());
        } else {
            Place(Preferred(monitor, FirstWindowSize(room.size())), top->geometry().center());
        }
    } else if (changed) {
        QSize size = top->size();
        if (!read_picture) {
            size = Preferred(monitor, size);
        }
        if (size.width() > room.width() || size.height() > room.height()) {
            size.scale(room.size() * 0.9, Qt::KeepAspectRatio);
        }
        Place(size, top->geometry().center());
    }
    SaveSize();
}

void WindowSizing::BeginGame(std::function<QRect()> picture) {
    if (!top) {
        return;
    }
    if (!fitted) {
        SaveSize();
        library = top->normalGeometry();
        library_monitor = top->screen();
    }
    read_picture = std::move(picture);
    AspectChanged();
}

void WindowSizing::EndGame() {
    sample.stop();
    read_picture = {};
    if (fitted) {
        Settled(); // full screen or maximised: restore on the next normal window
    }
}

void WindowSizing::AspectChanged() {
    sample.stop();
    if (read_picture && AutomaticFit() && Normal()) {
        remaining = 60;
        stable = 0;
        previous = {};
        sample.start();
    }
}

QSize WindowSizing::Picture() const {
    if (!read_picture || !Normal()) {
        return {};
    }
    const QRect rect = read_picture();
    const QSize surface = top->size() * top->devicePixelRatioF();
    // Reject clipped, stale and partial rectangles. A centred letterbox must fill
    // at least one dimension. Do not infer a shape from the emulated resolution.
    if (rect.width() < 64 || rect.height() < 64 || rect.x() < -2 || rect.y() < -2 ||
        qAbs(2.0 * rect.x() + rect.width() - surface.width()) > 4 ||
        qAbs(2.0 * rect.y() + rect.height() - surface.height()) > 4 ||
        (rect.x() > 2 && rect.y() > 2)) {
        return {};
    }
    return rect.size();
}

void WindowSizing::Sample() {
    if (--remaining == 0) {
        sample.stop();
        return;
    }
    const QSize picture = Picture();
    if (picture.isEmpty() || picture != previous || QApplication::mouseButtons() != Qt::NoButton) {
        previous = picture;
        stable = 0;
        return;
    }
    if (++stable >= 3) {
        Fit(picture);
    }
}

bool WindowSizing::CanFit() const {
    return !Picture().isEmpty();
}

void WindowSizing::Fit() {
    Fit(Picture());
}

void WindowSizing::Fit(QSize picture) {
    // Stop before applying geometry. The resulting resize sends the core a new
    // surface and can immediately produce a different picture rectangle.
    sample.stop();
    if (picture.isEmpty()) {
        return;
    }
    const double ratio = double(picture.width()) / picture.height();
    const QSize room = Room().size();
    const QSize minimum = top->minimumSizeHint().expandedTo(top->minimumSize());
    const int height = std::max({top->height(), minimum.height(), qCeil(minimum.width() / ratio)});
    QSize size(qRound(height * ratio), height);
    if (size.width() > room.width() || size.height() > room.height()) {
        size.scale(room, Qt::KeepAspectRatio);
    }
    if (size.width() < minimum.width() || size.height() < minimum.height() ||
        (qAbs(top->width() - size.width()) <= 2 && qAbs(top->height() - size.height()) <= 2)) {
        return;
    }
    fitted = true;
    Place(size, top->geometry().center());
}

} // namespace Home
