// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QApplication>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <QWidget>
#include "window_sizing.h"

namespace {

void Wait(int ms) {
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

} // namespace

#define CHECK(test) do { if (!(test)) qFatal("line %d: %s", __LINE__, #test); } while (false)

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QTemporaryDir profile;
    CHECK(profile.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, profile.path());
    QCoreApplication::setOrganizationName(QStringLiteral("WindowSizingTest"));

    QWidget window;
    Home::WindowSizing sizing;
    sizing.PlaceFirst(&window);
    window.show();
    Wait(50);
    const QRect library = window.geometry();
    CHECK(sizing.AutomaticFit() && !sizing.Remember());
    QSize shape(4, 3);
    const auto picture = [&] {
        const QSize surface = window.size() * window.devicePixelRatioF();
        const QSize size = shape.scaled(surface, Qt::KeepAspectRatio);
        return QRect(QPoint((surface.width() - size.width()) / 2, (surface.height() - size.height()) / 2), size);
    };
    sizing.BeginGame(picture);
    Wait(850);
    CHECK(qAbs(window.width() * 3 - window.height() * 4) <= 4);
    CHECK(window.height() == library.height());
    CHECK(window.geometry().center() == library.center());
    const QSize game = window.size();
    shape = QSize(16, 9);
    Wait(800);
    CHECK(window.size() == game); // cutscene
    sizing.AspectChanged();
    Wait(850);
    CHECK(qAbs(window.width() - library.width()) <= 2);
    sizing.EndGame();
    CHECK(window.geometry() == library);

    shape = QSize(4, 3);
    sizing.BeginGame(picture);
    window.resize(library.size() - QSize(36, 24));
    const QSize manual = window.size();
    Wait(850);
    CHECK(window.size() == manual);
    sizing.Fit();
    CHECK(qAbs(window.width() * 3 - window.height() * 4) <= 4);
    window.showFullScreen();
    Wait(50);
    CHECK(!sizing.CanFit());
    sizing.EndGame();
    CHECK(window.isFullScreen());
    window.showNormal();
    Wait(500);
    CHECK(window.geometry() == library);

    sizing.SetAutomaticFit(false);
    sizing.BeginGame(picture);
    Wait(800);
    CHECK(window.geometry() == library);
    CHECK(sizing.CanFit());
    sizing.Fit();
    CHECK(window.size() == game);
    sizing.EndGame();
    CHECK(window.geometry() == library);
    sizing.SetAutomaticFit(true);
    sizing.BeginGame([] { return QRect(0, 0, 320, 240); });
    CHECK(!sizing.CanFit());
    sizing.EndGame();
    window.showMaximized();
    Wait(50);
    sizing.BeginGame(picture);
    CHECK(!sizing.CanFit());
    sizing.EndGame();
    CHECK(window.isMaximized());
    window.showNormal();
    Wait(50);

    window.resize(manual);
    sizing.SetRemember(true);
    sizing.BeginGame(picture);
    sizing.Fit();
    Wait(500);
    QWidget reopened;
    Home::WindowSizing saved;
    saved.PlaceFirst(&reopened);
    CHECK(reopened.size() == manual);
    sizing.EndGame();
    qInfo("Window sizing checks passed");
}
