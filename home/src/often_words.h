// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QThreadPool>
#include <atomic>
#include "game_overlays.h"
#include "reader/desktop/reader_database.h"
#include "reader/qt/reader_media.h"

namespace Home {

class HomeWindow;

/**
 * Settings › Anki, *Lookup records*: the words looked up several times that have no card yet, but
 * for names, particles and the most common words (ReaderLookup::IsWorthListing). One of them opens
 * the lines it was read in, where a card is made as in a game. Main thread.
 */
class OftenWords : public QObject {
public:
    /// How often a word was looked up to be listed.
    static constexpr int Times = 3;

    explicit OftenWords(HomeWindow* home);
    ~OftenWords() override;

    void Open();
    /// The lines of a word are open over the library, and take its keys.
    [[nodiscard]] bool IsOpen() const;
    bool Key(int key);

private:
    /// Leaves out what is not vocabulary, and shows the rest.
    void Sift(const QList<ReaderApp::LookedUpWord>& absent);
    /// The list, with the ignored words as its last row.
    void Show(const QList<ReaderApp::LookedUpWord>& words);
    /// The list with no words in it: opened all the same, to say when some appear.
    void ShowEmpty(const QString& note);
    void Chosen(const ReaderApp::LookedUpWord& word);
    void AskIgnore(const ReaderApp::LookedUpWord& word);
    void ShowIgnored();

    HomeWindow* home;
    ReaderUi::Miner miner;
    QPointer<GameBacklogOverlay> lines;
    bool asking{};
    std::atomic_bool stopping{};
    QThreadPool worker;
};

} // namespace Home
