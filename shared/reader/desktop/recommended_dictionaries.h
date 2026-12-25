// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The dictionaries offered for download: the one list that the first steps, the Dictionaries page
// and the reader windows read. All are free to pass on (CC BY-SA 4.0) and are fetched from their
// makers' own addresses.

#include <QList>
#include <QString>
#include <QStringList>

namespace ReaderApp {

struct RecommendedDictionary {
    const char* name;    ///< Said to the user, and how an installed one's title begins
    const char* gives;   ///< What it adds ("Words"), in sentence case
    const char* file;    ///< The name its download is saved under
    const char* address;
    int megabytes;       ///< The size of the download
};

inline constexpr RecommendedDictionary RecommendedDictionaries[] = {
    {"JMdict", "Words", "JMdict_english.zip",
     "https://github.com/yomidevs/jmdict-yomitan/releases/latest/download/JMdict_english.zip", 15},
    {"KANJIDIC", "Kanji", "KANJIDIC_english.zip",
     "https://github.com/yomidevs/jmdict-yomitan/releases/latest/download/KANJIDIC_english.zip", 1},
    {"Jiten", "Word frequency", "jiten_freq_global.zip",
     "https://api.jiten.moe/api/frequency-list/download?downloadType=yomitan", 8},
};

/// The word dictionary, for a user who has none.
[[nodiscard]] inline const RecommendedDictionary& StarterDictionary() {
    return RecommendedDictionaries[0];
}

/// Whether `title` is an edition of this dictionary. "Jitendex.org [2026-11-23]" is not Jiten.
[[nodiscard]] inline bool IsRecommended(const RecommendedDictionary& one, const QString& title) {
    const QLatin1String name(one.name);
    if (!title.startsWith(name, Qt::CaseInsensitive)) {
        return false;
    }
    return name != QLatin1String("Jiten") || !title.startsWith(QLatin1String("Jitendex"), Qt::CaseInsensitive);
}

/// Whether an edition of it is among the installed titles.
[[nodiscard]] inline bool RecommendedInstalled(const RecommendedDictionary& one, const QStringList& installed) {
    for (const QString& title : installed) {
        if (IsRecommended(one, title)) {
            return true;
        }
    }
    return false;
}

/// Whether the installed dictionaries do its work already: itself, or Jitendex for JMdict, which has
/// the same words. One that is not needed can still be chosen.
[[nodiscard]] inline bool RecommendedCovered(const RecommendedDictionary& one, const QStringList& installed) {
    if (RecommendedInstalled(one, installed)) {
        return true;
    }
    if (&one != &StarterDictionary()) {
        return false;
    }
    for (const QString& title : installed) {
        if (title.startsWith(QLatin1String("Jitendex"), Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

/// The ones to fetch for these installed titles, in the list's order.
[[nodiscard]] inline QList<const RecommendedDictionary*> RecommendedToFetch(const QStringList& installed) {
    QList<const RecommendedDictionary*> out;
    for (const RecommendedDictionary& one : RecommendedDictionaries) {
        if (!RecommendedCovered(one, installed)) {
            out.append(&one);
        }
    }
    return out;
}

/// The sizes of these downloads together, in megabytes.
[[nodiscard]] inline int RecommendedMegabytes(const QList<const RecommendedDictionary*>& chosen) {
    int all = 0;
    for (const RecommendedDictionary* one : chosen) {
        all += one->megabytes;
    }
    return all;
}

/// "JMdict + KANJIDIC + Jiten · 24 MB", or empty for none.
[[nodiscard]] inline QString RecommendedSummary(const QList<const RecommendedDictionary*>& chosen) {
    if (chosen.isEmpty()) {
        return {};
    }
    QStringList names;
    for (const RecommendedDictionary* one : chosen) {
        names.append(QLatin1String(one->name));
    }
    return QStringLiteral("%1 · %2 MB").arg(names.join(QStringLiteral(" + "))).arg(RecommendedMegabytes(chosen));
}

} // namespace ReaderApp
