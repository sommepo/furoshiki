// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The shared deinflector (reader/lookup/deinflector.h, which describes it) with Qt's strings.

#include <QList>
#include <QString>
#include <QStringList>
#include "reader/lookup/deinflector.h"

namespace ReaderApp {

namespace WordClass {
using namespace ReaderLookup::WordClass;

[[nodiscard]] int Parse(const QString& rules);
} // namespace WordClass

/// See ReaderLookup::Deinflection.
struct Deinflection {
    QString term;
    int conditions{};
    QStringList reasons;
};

/// See ReaderLookup::InflectionPart.
struct InflectionPart {
    QString text;
    QStringList names;
};

class Deinflector {
public:
    [[nodiscard]] QList<Deinflection> Deinflect(const QString& source, const QString& following = {}) const;
    /// See ReaderLookup::Deinflector::PartsOf.
    [[nodiscard]] QList<InflectionPart> PartsOf(const QString& source, const QString& expression, const QString& reading,
                                                const QStringList& reasons) const;

private:
    ReaderLookup::Deinflector plain;
};

} // namespace ReaderApp
