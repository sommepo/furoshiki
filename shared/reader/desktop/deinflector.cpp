// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/desktop/deinflector.h"

namespace ReaderApp {

int WordClass::Parse(const QString& rules) {
    return ReaderLookup::WordClass::Parse(rules.toStdString());
}

QList<Deinflection> Deinflector::Deinflect(const QString& source, const QString& following) const {
    QList<Deinflection> results;
    for (const ReaderLookup::Deinflection& found : plain.Deinflect(source.toStdU16String(), following.toStdU16String())) {
        Deinflection result{QString::fromStdU16String(found.term), found.conditions, {}};
        for (const std::u16string& reason : found.reasons) {
            result.reasons.append(QString::fromStdU16String(reason));
        }
        results.append(result);
    }
    return results;
}

QList<InflectionPart> Deinflector::PartsOf(const QString& source, const QString& expression, const QString& reading,
                                           const QStringList& reasons) const {
    std::vector<std::u16string> names;
    for (const QString& reason : reasons) {
        names.push_back(reason.toStdU16String());
    }
    QList<InflectionPart> results;
    for (const ReaderLookup::InflectionPart& part :
         plain.PartsOf(source.toStdU16String(), expression.toStdU16String(), reading.toStdU16String(), names)) {
        InflectionPart result{QString::fromStdU16String(part.text), {}};
        for (const std::u16string& name : part.names) {
            result.names.append(QString::fromStdU16String(name));
        }
        results.append(result);
    }
    return results;
}

} // namespace ReaderApp
