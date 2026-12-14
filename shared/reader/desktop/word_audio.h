// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QByteArray>
#include <QString>
#include <QStringList>

/**
 * The word of a card as somebody says it: a recording from JapanesePod101's dictionary, the
 * same place Yomitan asks first. The address takes the word as written and its reading; it
 * answers a word it has with the recording (by way of another address) and a word it has not
 * with one and the same recording of a voice saying so, which is told by its fingerprint and
 * never put on a card. Asked when a card's fields use {word-audio} or the popup's speaker is
 * pressed; the word and its reading go to that server and nothing else does.
 *
 * Audio sources are tried in order from the "Audio sources" setting (SourcesOf): "jpod" for
 * JapanesePod101, or a URL template with {term} and {reading} that returns either audio bytes
 * or a Yomitan audioSourceList JSON response ({"type":"audioSourceList","audioSources":[{"url":...}]}),
 * such as a local audio server. Fetched recordings are cached on disk by Recording. Matches
 * Android (WordAudio.kt).
 *
 * A source can also be a local database ("local:PATH") for offline audio: either android.db
 * (embedded recordings) or entries.db (referencing sibling folders like "jpod_files" and
 * "nhk16_files") from the Anki Local Audio Server add-on. The database is opened read-only.
 * If configured, the "Local audio" setting is queried before all other sources.
 */
namespace ReaderApp::WordAudio {

/// SHA-256 of the recording that says the dictionary has no such word.
extern const char* const Missing;

/// What an address answers, redirections followed; empty when it cannot be had.
using Fetcher = std::function<QByteArray(const QString& address)>;

/// Where the recording of `expression` read as `reading` is asked for. A word written in kana
/// alone is asked for by its reading only, as the dictionary lists it.
[[nodiscard]] QString Address(const QString& expression, const QString& reading);

/// The name the recording is kept under in Anki: the same word gets the same file.
[[nodiscard]] QString FileName(const QString& expression, const QString& reading);

/// True when `bytes` are a recording of a word: something, and not the "no such word" one.
[[nodiscard]] bool IsRecording(const QByteArray& bytes);

/// The sources of the setting's lines, in order; JapanesePod101 where it names none.
[[nodiscard]] QStringList SourcesOf(const QString& setting);

/// The same, with the local audio file `local` (a path, empty for none) asked first.
[[nodiscard]] QStringList SourcesOf(const QString& setting, const QString& local);

/// How many recordings the local audio file at `path` lists; -1 when it is not one that can be
/// read (missing, not SQLite, or without the add-on's "entries" table).
[[nodiscard]] qint64 LocalCount(const QString& path);

/// The recording of the word in the local audio file at `path`, or nothing. The add-on's order
/// of its sets (NHK, Shinmeikai, Forvo, JapanesePod101...), as Yomitan is answered.
[[nodiscard]] QByteArray FromLocal(const QString& path, const QString& expression, const QString& reading);

/// Where `source` is asked for the word; empty for a source that is not one.
[[nodiscard]] QString AddressOf(const QString& source, const QString& expression, const QString& reading);

/// https anywhere; plain http only on this computer or the network it is on (a local audio server).
[[nodiscard]] bool Allowed(const QString& address);

/// What kind of sound `bytes` are, as a page is told: by how they begin.
[[nodiscard]] QString TypeOf(const QByteArray& bytes);

/// The recording of the word from the first of `sources` that has one, or nothing. The sources
/// are asked in their order, so a local file listed first answers before the network. One had
/// from a network source before comes from `cache_folder` (empty for none) without that source
/// being asked again; it is kept per source. Blocks.
[[nodiscard]] QByteArray Recording(const QString& expression, const QString& reading,
                                   const QStringList& sources, const QString& cache_folder,
                                   const Fetcher& fetcher = {});

/// The recording of the word, or nothing when the dictionary has none or cannot be reached.
/// Blocks for as long as the answer takes (some seconds at most): not for the main thread.
[[nodiscard]] QByteArray Fetch(const QString& expression, const QString& reading,
                               const Fetcher& fetcher = {});

} // namespace ReaderApp::WordAudio
