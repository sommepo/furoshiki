// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "vn_guides.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include "services.h"

namespace Home {

namespace {

constexpr qint64 FreshSeconds = 24 * 60 * 60;

std::string Contents(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().toStdString() : std::string();
}

bool Write(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

QString SlugFor(const QString& vndb) {
    static const std::string list = Contents(QStringLiteral(":/guides/vn_guides.json"));
    return QString::fromStdString(VnGuide::SlugOf(list, vndb.toStdString()));
}

QString RouteFile(const QString& route) {
    return QStringLiteral("route_") + QString::fromStdString(VnGuide::Escaped(route.toStdString())) + QStringLiteral(".json");
}

QString PlaceFile() {
    return QStringLiteral("place.json");
}

/// The tests' own server stands in for VN Guide's.
QString Base() {
    const QString own = qEnvironmentVariable("READER_VN_GUIDE");
    return own.isEmpty() ? QString::fromUtf8(VnGuide::Base.data(), static_cast<qsizetype>(VnGuide::Base.size())) : own;
}

} // namespace

VnGuides::VnGuides(QObject* parent, const QString& folder_) : QObject(parent), folder(folder_) {}

bool VnGuides::Has(const QString& vndb) {
    return !SlugFor(vndb).isEmpty();
}

bool VnGuides::Opened(const QString& entry) const {
    return Has(entry) && QFileInfo::exists(folder + QLatin1Char('/') + entry + QLatin1Char('/') + PlaceFile());
}

QString VnGuides::File(const QString& name) const {
    return folder + QLatin1Char('/') + vndb + QLatin1Char('/') + name;
}

void VnGuides::Open(const QString& entry) {
    if (entry != vndb) {
        vndb = entry;
        slug = SlugFor(entry);
        guide.reset();
        steps.clear();
        fetching.clear();
        place = Contents(File(PlaceFile()));
    }
    if (slug.isEmpty()) {
        return;
    }
    failed = false;
    if (!guide) {
        Read();
    }
    Fetch(QString::fromStdString(VnGuide::GuidePath(slug.toStdString())), QStringLiteral("guide.json"),
          [](const std::string& text) { return VnGuide::ReadGuide(text).has_value(); });
    OpenRoute();
}

void VnGuides::Read() {
    guide = VnGuide::ReadGuide(Contents(File(QStringLiteral("guide.json"))));
    steps = guide ? StepsOf(Route()) : std::vector<VnGuide::Step>{};
}

std::vector<VnGuide::Step> VnGuides::StepsOf(const QString& route) const {
    return VnGuide::ReadRoute(Contents(File(RouteFile(route))));
}

void VnGuides::OpenRoute() {
    if (guide) {
        const std::string route = Route().toStdString();
        Fetch(QString::fromStdString(VnGuide::RoutePath(slug.toStdString(), route)), RouteFile(QString::fromStdString(route)),
              [](const std::string& text) { return !VnGuide::ReadRoute(text).empty(); });
    }
}

void VnGuides::Fetch(const QString& path, const QString& name, std::function<bool(const std::string&)> good) {
    const QFileInfo kept(File(name));
    if (fetching.value(name) || (kept.exists() && kept.lastModified().secsTo(QDateTime::currentDateTime()) < FreshSeconds)) {
        return;
    }
    fetching.insert(name, true);
    Services::Ask(this, Base() + path, QByteArray(), QString(), 20, [this, name, of = vndb, good = std::move(good)](const Services::Answer& answer) {
        if (of != vndb) {
            return; // another game's guide was opened since
        }
        fetching.remove(name);
        // A file that is no guide leaves the one that is kept, as no answer does.
        if (answer.Ok() && good(answer.body.toStdString()) && Write(File(name), answer.body)) {
            Read();
            OpenRoute();
        } else {
            qWarning("guide: %s was not fetched: %s", qUtf8Printable(name), qUtf8Printable(answer.Ok() ? QStringLiteral("not a guide") : answer.error));
            failed = true;
        }
        if (changed) {
            changed();
        }
    });
}

GuidePlace VnGuides::Place() const {
    GuidePlace out;
    if (!guide || steps.empty()) {
        return out;
    }
    const std::string route = VnGuide::RouteIn(place, *guide);
    out.slug = slug;
    out.title = QString::fromStdString(guide->title);
    for (const VnGuide::Route& each : guide->routes) {
        if (each.id == route) {
            out.section = QString::fromStdString(each.title);
        }
    }
    out.done = VnGuide::DoneIn(place, route, steps);
    out.total = static_cast<int>(steps.size());
    for (int i = 0; i < out.total; ++i) {
        const VnGuide::Step& step = steps[static_cast<size_t>(i)];
        out.steps.append({QString::number(i), QString::fromStdString(step.text), QString::fromStdString(step.note), QString(), i < out.done, QString()});
    }
    return out;
}

QString VnGuides::Said() const {
    if (guide && !steps.empty()) {
        return QStringLiteral("Route complete");
    }
    return failed ? QStringLiteral("Couldn't download the guide. Check your connection and try again.") : QStringLiteral("Loading guide…");
}

void VnGuides::Keep(const std::string& now) {
    place = now;
    if (!Write(File(PlaceFile()), QByteArray::fromStdString(place))) {
        qWarning("guide: the place in it could not be saved");
    }
    if (changed) {
        changed();
    }
}

void VnGuides::GoTo(int index) {
    if (guide && !steps.empty()) {
        Keep(VnGuide::WithDone(place, VnGuide::RouteIn(place, *guide), steps, index));
    }
}

void VnGuides::Move(int by) {
    if (guide && !steps.empty()) {
        GoTo(VnGuide::DoneIn(place, VnGuide::RouteIn(place, *guide), steps) + by);
    }
}

QList<VnGuides::RouteRow> VnGuides::Routes() const {
    QList<RouteRow> rows;
    if (guide) {
        for (const VnGuide::Route& each : guide->routes) {
            RouteRow row{QString::fromStdString(each.id), QString::fromStdString(each.title), QString::fromStdString(each.after)};
            if (const auto known = StepsOf(row.id); !known.empty()) {
                row.done = VnGuide::DoneIn(place, each.id, known);
                row.total = static_cast<int>(known.size());
            }
            rows.append(row);
        }
    }
    return rows;
}

QString VnGuides::Route() const {
    return guide ? QString::fromStdString(VnGuide::RouteIn(place, *guide)) : QString();
}

bool VnGuides::Begun() const {
    return !place.empty();
}

void VnGuides::SetRoute(const QString& id) {
    if (!guide) {
        return;
    }
    failed = false;
    place = VnGuide::WithRoute(place, id.toStdString());
    steps = StepsOf(id);
    OpenRoute();
    Keep(place);
}

QString VnGuides::Edition() const {
    return guide ? QString::fromStdString(guide->edition) : QString();
}

QString VnGuides::Page() const {
    return QString::fromUtf8(VnGuide::Site.data(), static_cast<qsizetype>(VnGuide::Site.size())) + QString::fromStdString(VnGuide::Escaped(slug.toStdString())) +
           QLatin1Char('/');
}

} // namespace Home
