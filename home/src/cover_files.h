// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDir>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

namespace Home {

/// The pictures in some folders, each folder read once. A library asks for a dozen names beside
/// each game: one question to the disk for each name is slow on a memory card or a network share.
class PictureFolders {
public:
    /// Whether files of this type are the ones looked for.
    [[nodiscard]] static bool Lists(const QString& type) {
        return Types().contains(type.toLower());
    }
    [[nodiscard]] bool Has(const QString& folder, const QString& name) {
        return Read(folder).contains(Key(name));
    }
    /// The folders `other` has read count as read here.
    void Add(const PictureFolders& other) {
        names.insert(other.names);
    }
    /// The names of the folder's pictures, asked of the disk the first time only.
    const QSet<QString>& Read(const QString& folder) {
        auto found = names.find(folder);
        if (found == names.end()) {
            QSet<QString> here;
            QStringList patterns;
            for (const QString& type : Types()) {
                patterns.append(QStringLiteral("*.") + type);
            }
            const QStringList files = QDir(folder).entryList(patterns, QDir::Files);
            for (const QString& file : files) {
                here.insert(Key(file));
            }
            found = names.insert(folder, here);
        }
        return *found;
    }

private:
    static const QStringList& Types() {
        static const QStringList types{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg")};
        return types;
    }
    /// Windows and macOS find a file by its name in either case.
    static QString Key(const QString& name) {
#if defined(_WIN32) || defined(__APPLE__)
        return name.toLower();
#else
        return name;
#endif
    }
    QHash<QString, QSet<QString>> names;
};

} // namespace Home
