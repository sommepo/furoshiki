// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include "reader/desktop/reader_database.h"

namespace Home {

/// A line and its clip as it was kept for the backlog.
struct VoicedLine {
    QString speaker;
    QString text;
    QString file;   ///< The kept clip
    QByteArray ogg; ///< The clip itself where it is in no file: the line on the screen
};
struct VoicesToSave {
    QString title;
    QList<VoicedLine> lines;
};
struct SavedVoices {
    QString path; ///< Empty where nothing was saved
    int lines{};  ///< How many lines have a voice; none, and nothing is saved
};

/// The lines that have a clip in `files`, by their number in the backlog.
[[nodiscard]] QList<VoicedLine> VoicedLinesOf(const QList<ReaderApp::BacklogEntry>& entries, const QHash<qint64, QString>& files);
/// What a message says of it.
[[nodiscard]] QString SavedVoicesSaid(const SavedVoices& saved);

/**
 * Joins the voices of the lines `lines` gives into one Ogg Opus file in Condensed audio, with their text
 * timed to it beside it (.lrc). Of each clip only what is said is taken
 * (SessionAudio::Spoken). Clips without a voice are left out (SessionAudio::WithVoice). Both
 * run on a thread of their own, a clip at a time, and stop when the program ends; the callback
 * comes on the main thread, and not at all once `owner` is gone.
 */
void SaveVoices(QObject* owner, const QString& title, std::function<QList<VoicedLine>()> lines,
                std::function<void(const SavedVoices&)> callback);
/// The same where the title too is found out on that thread.
void SaveVoices(QObject* owner, std::function<VoicesToSave()> voices, std::function<void(const SavedVoices&)> callback);

} // namespace Home
