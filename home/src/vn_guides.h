// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <optional>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include "guide_window.h"
#include "guides/vn_guide.h"

namespace Home {

/**
 * The guide of the game being played, from VN Guide (../shared/guides/vn_guide.h has the rules).
 * Nothing is fetched until the guide is opened. Its files and the place in it are kept in `folder`,
 * by the game's VNDB entry, so it works without a network afterwards and each copy of a game has
 * the same place. A file older than a day is fetched again when the guide is opened.
 */
class VnGuides : public QObject {
public:
    VnGuides(QObject* parent, const QString& folder);

    /// Whether VN Guide has a finished guide for the VNDB entry `vndb`.
    [[nodiscard]] static bool Has(const QString& vndb);
    /// Whether the guide was opened before: its buttons on the controller are then taken.
    [[nodiscard]] bool Opened(const QString& vndb) const;

    /// Opens the guide of `vndb` at the place kept. Changed() is called as its files come in.
    void Open(const QString& vndb);
    /// Called when there is something else to show.
    std::function<void()> changed;

    [[nodiscard]] bool Ready() const {
        return guide.has_value();
    }
    /// The route being played with its steps, those before the place done; an empty slug until the
    /// guide is here.
    [[nodiscard]] GuidePlace Place() const;
    /// What to say while there is no step to show.
    [[nodiscard]] QString Said() const;
    /// Goes to the step `by` steps on, or back.
    void Move(int by);
    /// Goes to step `index`: those before it are done.
    void GoTo(int index);

    struct RouteRow {
        QString id, title;
        QString after; ///< The routes to play first
        int done{};
        int total{-1}; ///< -1 until the route was opened
    };
    [[nodiscard]] QList<RouteRow> Routes() const;
    [[nodiscard]] QString Route() const;
    void SetRoute(const QString& id);
    /// Whether a route was ever chosen or begun.
    [[nodiscard]] bool Begun() const;

    /// The release the guide was written for; empty: not said.
    [[nodiscard]] QString Edition() const;
    /// The guide's page.
    [[nodiscard]] QString Page() const;

private:
    [[nodiscard]] QString File(const QString& name) const;
    [[nodiscard]] std::vector<VnGuide::Step> StepsOf(const QString& route) const;
    void Fetch(const QString& path, const QString& name, std::function<bool(const std::string&)> good);
    void Read();
    void OpenRoute();
    void Keep(const std::string& now);

    QString folder, vndb, slug;
    std::optional<VnGuide::Guide> guide;
    std::vector<VnGuide::Step> steps;
    std::string place;
    QHash<QString, bool> fetching; ///< By file name
    bool failed{};
};

} // namespace Home
