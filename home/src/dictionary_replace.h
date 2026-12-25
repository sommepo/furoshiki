// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QList>
#include <QSet>
#include <QString>
#include "dictionary_setup.h"
#include "dictionary_shelf.h"

namespace Home {

/// A file's own word on the dictionary in it (its index.json).
struct DictionaryFile {
    QString path;
    QString title; ///< Empty where the file is no dictionary
    QString revision;
};

/// The files that are another edition of an installed dictionary: of the same title with another
/// revision, or of a title that differs in its date alone (`without_date`). An edition that is
/// installed already is none, nor is a second file for a dictionary that another file replaces.
[[nodiscard]] inline QList<DictionaryReplace> FindReplacements(const QList<DictionaryFile>& files,
                                                               const QList<DictionaryEntry>& installed,
                                                               const std::function<QString(const QString&)>& without_date) {
    QList<DictionaryReplace> out;
    QSet<qint64> taken;
    for (const DictionaryFile& file : files) {
        if (file.title.isEmpty()) {
            continue;
        }
        const DictionaryEntry* same = nullptr;
        const DictionaryEntry* edition = nullptr;
        for (const DictionaryEntry& entry : installed) {
            if (entry.names) {
                continue; // a game's own, which is kept up to date by itself
            }
            if (entry.title == file.title) {
                same = &entry;
            } else if (edition == nullptr && !taken.contains(entry.id) && without_date(entry.title) == without_date(file.title)) {
                edition = &entry;
            }
        }
        const DictionaryEntry* old = same != nullptr ? same : edition;
        if (old == nullptr || taken.contains(old->id) || (same != nullptr && same->revision.trimmed() == file.revision.trimmed())) {
            continue;
        }
        taken.insert(old->id);
        DictionaryReplace one;
        one.file = file.path;
        one.id = old->id;
        one.title = old->title;
        one.revision = old->revision.trimmed();
        one.new_title = file.title;
        one.new_revision = file.revision.trimmed();
        one.older = !DictionarySetup::IsNewerRevision(one.revision, one.new_revision) &&
                    DictionarySetup::IsNewerRevision(one.new_revision, one.revision);
        out.append(one);
    }
    return out;
}

} // namespace Home
