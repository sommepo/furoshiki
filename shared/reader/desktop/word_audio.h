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
 * Since 2026-12-05 the places asked are a list (SourcesOf, the setting "Audio sources"), tried in
 * order: "jpod" for JapanesePod101, or an address with {term} and {reading} in it, which answers
 * with a recording or with Yomitan's list of them ({"type":"audioSourceList",
 * "audioSources":[{"url":...}]}), as a local audio server does without the network. A recording
 * had once is kept in a folder (Recording's cache) and is not asked for again. The same on
 * Android (WordAudio.kt).
 *
 * Since 2026-12-05 a source may also be a file of recordings on this computer, "local:PATH",
 * for cards with audio and no network (a user's request on Discord). The file is the Local Audio
 * Server add-on for Anki's own: its android.db, which holds every recording, or its entries.db,
 * whose recordings are files in the folders beside it ("jpod_files", "nhk16_files"...). It is
 * read in place and never written. The setting "Local audio" names one, asked before the others.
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

/// The recording of the word from the first of `sources` that has one, or nothing. One had
/// before comes from `cache_folder` (empty for none) without anything being asked. Blocks.
[[nodiscard]] QByteArray Recording(const QString& expression, const QString& reading,
                                   const QStringList& sources, const QString& cache_folder,
                                   const Fetcher& fetcher = {});

/// The recording of the word, or nothing when the dictionary has none or cannot be reached.
/// Blocks for as long as the answer takes (some seconds at most): not for the main thread.
[[nodiscard]] QByteArray Fetch(const QString& expression, const QString& reading,
                               const Fetcher& fetcher = {});

} // namespace ReaderApp::WordAudio
