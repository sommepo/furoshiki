// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>
#include "dictionary_shelf.h"

namespace Home::DictionarySetup {

/**
 * The dictionaries' setup as a file (the maintainer, 2026-12-05: "Do we have an option to
 * export/import dict settings, and will that work between devices?", then "yes exports"): each
 * dictionary by its title, in the lookup order, with on or off, its popup category, whether it is
 * collapsible, its own name and CSS, and its language category. Furoshiki for Android writes and
 * reads the same file (`DictionarySetup.kt`), so a setup goes between Windows, Linux and Android
 * where the same dictionaries are installed. Games' names dictionaries are left out: the program
 * keeps those itself.
 *
 *     { "format": 1, "furoshiki": "dictionary-setup", "written": "2026-12-05T11:30:00Z",
 *       "dictionaries": [ { "title": "Jitendex.org [2025-11-30]", "revision": "...", "enabled": true,
 *                           "type": "word", "fold": "open", "name": "JMdict", "css": "...",
 *                           "category": "bilingual" }, ... ] }
 *
 * A value left out is automatic (or none, for the name and the CSS).
 */
[[nodiscard]] QByteArray Write(const QList<DictionaryEntry>& list, const QString& written);

/// One installed dictionary as the file sets it.
struct Setting {
    qint64 id{};
    bool enabled{};
    QString kind;     ///< "word", "grammar", "kanji", "name", or empty: automatic
    QString fold;     ///< "open", "folded", or empty: automatic
    QString name;     ///< Empty: none
    QString css;      ///< Empty: none
    QString category; ///< "monolingual", "bilingual", "exclude", "none", or empty: automatic
};

/// What a file does to the dictionaries installed.
struct Plan {
    QString error;          ///< Not a setup file, or nothing in it: nothing is to be done
    QList<qint64> order;    ///< Every installed dictionary that is not a names dictionary, in its new order
    QList<Setting> settings; ///< Those the file names
    QStringList missing;    ///< Titles in the file that are not installed here
    int left{};             ///< Installed dictionaries the file does not name (they keep their settings)
};

/**
 * The file read against `installed` (in its lookup order): the dictionaries it names in its order,
 * each one it does not name kept just after the dictionary it follows now (at the top when none
 * does), names dictionaries out of it.
 */
[[nodiscard]] Plan Read(const QByteArray& file, const QList<DictionaryEntry>& installed);

/// A dictionary index's revision field as text (handles string or JSON number).
[[nodiscard]] QString RevisionText(const QJsonValue& value);

/// True when `candidate` is a newer revision than `current` (comparing date and dotted numeric
/// revisions semantically, falling back to inequality for opaque strings such as hashes).
[[nodiscard]] bool IsNewerRevision(const QString& current, const QString& candidate);

/// Human-readable lines for the desktop update preview overlay ("Title: old → new").
[[nodiscard]] QStringList UpdatePreviewLines(const QList<DictionaryUpdate>& updates);

/// Result of parsing a remote dictionary index.json for an update check.
struct UpdateCheck {
    bool valid_json{};   ///< True only when the response body is a JSON object with a revision
    bool has_update{};   ///< True when revision differs and download URL is http(s)
    QString revision;    ///< Remote revision as text
    QString download;    ///< Resolved download URL when has_update is true
};

[[nodiscard]] UpdateCheck ParseUpdateIndex(const QByteArray& body, const QString& current_revision,
                                           const QString& fallback_download);

/// Status line after checking for updates, shared wording with Android.
[[nodiscard]] QString UpdateCheckSummary(const QStringList& titles, int failed);

/// Counts from a dictionary import batch, formatted into the status banner.
struct ImportCounts {
    int imported{};
    int files_count{};
    bool downloaded{};
    QStringList fetched_names;
    QString last_title;
    qint64 last_entries{};
    int already{};
    int update_links_added{};
    int problems{};
    bool cancelled{};
};

[[nodiscard]] QString ImportSummary(const ImportCounts& counts);

} // namespace Home::DictionarySetup
