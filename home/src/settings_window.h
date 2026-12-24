// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "popup_design.h"

// Furoshiki's editors that need more than a row, each opened at one tab by its row of the
// settings pages (the tab bar is hidden): the Popup editor (the popup's look with a live preview
// and its customiser), the CRT filter in its layers, save sync (with a pairing link and its
// conflicts), the RetroAchievements login and recalculating reading time. Everything
// it changes is what the pages change (program/settings.json, QSettings), so the two agree.

#include <functional>
#include <QDialog>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPointer>
#include <QSet>
#include <QString>
#include "play_settings.h"

class QCheckBox;
class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QPushButton;
class QFormLayout;
class QPlainTextEdit;
class QTabWidget;
class QTimer;

namespace ReaderApp {
struct TidyReport;
}

namespace Home {

class HomeWindow;

/// What tidying the reading time did, in a sentence (ReaderApp::TidyReport).
QString TidyReportText(const ReaderApp::TidyReport& report);

#ifndef READER_NO_SAVE_SYNC
/// The save sync service this device is paired with: its addresses in the order tried, its code
/// (both empty where it is not paired).
void PairedService(QStringList* addresses, QString* code);
/// Whether save sync is switched on here (before any console has started it, too).
[[nodiscard]] bool SaveSyncEnabled();
#endif

class SettingsWindow : public QDialog {
    Q_OBJECT

public:
    struct Hooks {
#ifndef READER_NO_SAVE_SYNC
        /// Save sync's folders of its notes (each console's), the newest state.json among them
        /// is when a save was last synced here.
        std::function<QStringList()> sync_folders;
#endif
        /// Invoked after reading time is edited so statistics are recalculated and re-synced.
        std::function<void()> stats_changed;
    };

    SettingsWindow(QWidget* parent, PlaySettings& play, HomeWindow* home, Hooks hooks);

    /// Reloads controls from current settings.
    void Refresh();
    /// Switches to the named tab ("Save sync", "Achievements", "Reading").
    void ShowTab(const QString& name);
#ifndef READER_NO_SAVE_SYNC
    /// Parses and applies a pairing link into the Save sync tab. Returns false with `error` if invalid.
    bool UsePairing(const QString& link, QString* error = nullptr);
#endif

protected:
    /// Ignores mouse wheel events on unfocused combo boxes and spin boxes so scrolling the page
    /// does not accidentally alter settings.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
#ifndef READER_NO_SAVE_SYNC
    QWidget* SyncTab();
#endif
    QWidget* AchievementsTab();
    QWidget* ReadingTab();
#ifndef READER_NO_SAVE_SYNC
    void LoadSync();
    void StoreSync();
    void TestSync();
    void ShowSyncStatus();
    /// Each game whose save differs here and on the service, with a choice of which to keep.
    void ShowSyncConflicts();
#endif
    void StoreAchievements();
    void LogInAchievements();
    void TidyReading(bool undo);
    void Calm(QWidget* box);
    PlaySettings& play;
    HomeWindow* home;
    Hooks hooks;

    QTabWidget* tabs{};
#ifndef READER_NO_SAVE_SYNC
    // Save sync
    QLineEdit* pair_link{};
    QCheckBox* sync_on{};
    QListWidget* sync_addresses{};
    QLineEdit* sync_code{};
    QLineEdit* sync_device{};
    QLabel* sync_test{};
    QLabel* sync_status{};
    class QVBoxLayout* sync_conflicts{};
    quint64 conflicts_seen{~0ull};
    QTimer* sync_timer{};
    quint64 sync_seen{~0ull};
#endif
    // RetroAchievements
    QLineEdit* ra_user{};
    QLineEdit* ra_token{};
    QCheckBox* ra_hardcore{};
    QLabel* ra_note{};
    // Reading time
    QLabel* tidy_note{};
    QPushButton* tidy_button{};
    QPushButton* untidy_button{};
    bool filling{};
};

} // namespace Home
