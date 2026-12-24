// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QComboBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>
#include "app_icon.h"
#ifndef HOME_PUBLIC
#include "feedback_dialog.h"
#endif
#include "home_window.h"
#include "settings_window.h"

namespace Home {

SettingsWindow::SettingsWindow(QWidget* parent, PlaySettings& play_, HomeWindow* home_, Hooks hooks_)
    : QDialog(parent), play{play_}, home{home_}, hooks{std::move(hooks_)} {
    setWindowTitle(QStringLiteral("Settings"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    resize(1020, 680);
    tabs = new QTabWidget(this);
    // Each tab is one editor that a row of the settings pages opens (the rest are rows there).
#ifndef READER_NO_SAVE_SYNC
    tabs->addTab(SyncTab(), QStringLiteral("Save sync"));
#endif
    tabs->addTab(AchievementsTab(), QStringLiteral("Achievements"));
    tabs->addTab(ReadingTab(), QStringLiteral("Reading"));
    tabs->tabBar()->hide();
    auto* close = new QPushButton(QStringLiteral("Close"), this);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    auto* foot = new QHBoxLayout;
#ifndef HOME_PUBLIC
    auto* feedback = new QPushButton(QStringLiteral("Send feedback…"), this);
    connect(feedback, &QPushButton::clicked, this, [this] {
        auto* box = new FeedbackDialog(this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->open();
    });
    foot->addWidget(feedback);
#endif
    foot->addStretch(1);
    foot->addWidget(close);
    layout->addLayout(foot);
    for (QComboBox* box : findChildren<QComboBox*>()) {
        Calm(box);
    }
    for (QSpinBox* box : findChildren<QSpinBox*>()) {
        Calm(box);
    }
}

void SettingsWindow::Calm(QWidget* box) {
    box->setFocusPolicy(Qt::StrongFocus);
    box->installEventFilter(this);
}

bool SettingsWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::Wheel) {
        const auto* box = qobject_cast<QWidget*>(watched);
        if (box && !box->hasFocus()) {
            event->ignore();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void SettingsWindow::Refresh() {
#ifndef READER_NO_SAVE_SYNC
    LoadSync();
#endif
}

void SettingsWindow::ShowTab(const QString& name) {
    for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->tabText(i) == name) {
            tabs->setCurrentIndex(i);
            // Titled as the row that opened it is called.
            setWindowTitle(name == QStringLiteral("Achievements") ? QStringLiteral("RetroAchievements")
                           : name == QStringLiteral("Reading")      ? QStringLiteral("Recalculate reading time")
                                                                    : name);
        }
    }
}

} // namespace Home
