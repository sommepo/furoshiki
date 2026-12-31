// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <vector>
#include <QList>
#include <QObject>
#include <QString>
#include "backlog/new_words.h"
#include "reader/desktop/reader_database.h"
#include "reader/qt/lookup_flow.h"

namespace ReaderUi {

/**
 * Finds the lines that have a word new to the player (LookupFlow::Judge) on a thread, for the
 * backlog's list of them and for the pictures that are kept longer. The computer's copy of the
 * deck answers; Anki itself is not waited for.
 */
namespace NewWordLines {

/// Whether new words can be told at all: cards can be made and a dictionary is on. Main thread.
[[nodiscard]] bool CanBeFound(LookupFlow& lookups, const QString& game);

/// Some of the lines asked about, oldest first.
struct Batch {
    /// The copy of the deck is there. Without it nothing was judged, and no other batch follows.
    bool judged{};
    /// The lines with a new word, and beside each its new words.
    QList<ReaderApp::BacklogEntry> entries;
    std::vector<NewWords::Line> words;
    bool last{}; ///< No more follow
};

/// Set to true, no more batches come.
using Stop = std::shared_ptr<std::atomic<bool>>;

/**
 * Judges the lines that `lines` returns (called on the thread; choices and menus are passed over)
 * and gives `callback` a batch at a time on the main thread, for as long as `owner` is there.
 */
Stop Find(QObject* owner, LookupFlow& lookups, const QString& game,
          std::function<QList<ReaderApp::BacklogEntry>()> lines, std::function<void(const Batch&)> callback);

/// A word as the ignored words have it (ReaderSettings::IgnoredWord), which is a new word's key.
[[nodiscard]] QString WordOf(const std::string& key);
/// Puts the word on the list of ignored ones.
void Ignore(const std::string& key);

} // namespace NewWordLines

} // namespace ReaderUi
