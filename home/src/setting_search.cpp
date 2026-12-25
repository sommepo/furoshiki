// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include "setting_search.h"

namespace Home::SettingSearch {

namespace {

QStringList Words(const QString& text) {
    static const QRegularExpression between(QStringLiteral("[^\\p{L}\\p{N}]+"));
    return text.toLower().split(between, Qt::SkipEmptyParts);
}

/// The other words for a row, by its label.
QString Others(const QString& label) {
    static const QHash<QString, QString> all = [] {
        QHash<QString, QString> read;
        QFile file(QStringLiteral(":/settings/search_words.json"));
        if (file.open(QIODevice::ReadOnly)) {
            const QJsonObject words = QJsonDocument::fromJson(file.readAll()).object();
            for (auto each = words.constBegin(); each != words.constEnd(); ++each) {
                read.insert(each.key(), each.value().toString());
            }
        }
        return read;
    }();
    return all.value(label.toLower());
}

} // namespace

int Match(const QString& typed, const QString& label, const QString& page, const QString& more) {
    const QStringList wanted = Words(typed);
    if (wanted.isEmpty()) {
        return 0;
    }
    const auto begins = [](const QStringList& words, const QString& one) {
        return std::any_of(words.cbegin(), words.cend(), [&](const QString& word) { return word.startsWith(one); });
    };
    const QStringList own = Words(label);
    const QStringList others = Words(page) + Words(more) + Words(Others(label));
    bool all_own = true;
    for (const QString& one : wanted) {
        if (!begins(own, one)) {
            all_own = false;
            if (!begins(others, one)) {
                return 0;
            }
        }
    }
    return all_own ? 2 : 1;
}

} // namespace Home::SettingSearch
