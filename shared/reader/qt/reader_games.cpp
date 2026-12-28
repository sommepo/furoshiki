// SPDX-FileCopyrightText: Flycast Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <optional>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QSet>
#include "reader/qt/host.h"
#include "reader/qt/reader_games.h"
#include "reader/qt/reader_overlay.h"
#include "reader/qt/reader_session.h"

namespace ReaderUi {

namespace {

/// Enough of a profile to hold the comments it begins with.
constexpr qint64 HeadBytes = 4096;
const QString Bundled = QStringLiteral(":/reader/profiles");

QString Head(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    // A character cut in two at the end is in no line that matters: those end with a line
    // break.
    return QString::fromUtf8(file.read(HeadBytes));
}

QMutex known_mutex;
std::optional<QSet<QString>> known; // the game list is filled on a thread of its own
std::optional<QHash<QString, QString>> audio_said;
std::optional<QHash<QString, QString>> touch_said;

QSet<QString> KnownIds() {
    QMutexLocker lock(&known_mutex);
    if (!known) {
        QSet<QString> ids;
        for (const QString& folder : {ReaderBridge::UserProfileDirectory(), Bundled}) {
            for (const QString& name : QDir(folder).entryList(QDir::Files)) {
                if (const auto id = ReaderApp::Catalog::TitleIdOf(name)) {
                    ids.insert(*id);
                }
            }
        }
        known = ids;
    }
    return *known;
}

} // namespace

QList<ReaderApp::ProfileInfo> Games::Supported() {
    QList<ReaderApp::ProfileInfo> games;
    QSet<QString> seen;
    const auto take = [&games, &seen](const QString& folder, bool own) {
        for (const QString& name : QDir(folder).entryList(QDir::Files, QDir::Name)) {
            const auto id = ReaderApp::Catalog::TitleIdOf(name);
            if (!id || seen.contains(*id)) {
                continue;
            }
            seen.insert(*id);
            games.append(ReaderApp::Catalog::Describe(*id, Head(folder + u'/' + name), own));
        }
    };
    take(ReaderBridge::UserProfileDirectory(), true);
    take(Bundled, false);
    std::stable_sort(games.begin(), games.end(),
                     [](const ReaderApp::ProfileInfo& a, const ReaderApp::ProfileInfo& b) {
                         return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
                     });
    {
        QMutexLocker lock(&known_mutex);
        known = seen;
    }
    return games;
}

bool Games::Covers(const QString& game_id) {
    if (game_id.isEmpty()) {
        return false;
    }
    return KnownIds().contains(game_id.trimmed().toUpper());
}

QString Games::AudioOf(const QString& title_id) {
    {
        QMutexLocker lock(&known_mutex);
        if (audio_said) {
            return audio_said->value(title_id.toUpper());
        }
    }
    QHash<QString, QString> said;
    for (const ReaderApp::ProfileInfo& game : Supported()) {
        if (!game.audio.isEmpty()) {
            said.insert(game.title_id.toUpper(), game.audio);
        }
    }
    QMutexLocker lock(&known_mutex);
    audio_said = said;
    return said.value(title_id.toUpper());
}

QString Games::TouchOf(const QString& title_id) {
    {
        QMutexLocker lock(&known_mutex);
        if (touch_said) {
            return touch_said->value(title_id.toUpper());
        }
    }
    QHash<QString, QString> said;
    for (const ReaderApp::ProfileInfo& game : Supported()) {
        if (!game.touch.isEmpty()) {
            said.insert(game.title_id.toUpper(), game.touch);
        }
    }
    QMutexLocker lock(&known_mutex);
    touch_said = said;
    return said.value(title_id.toUpper());
}

void Games::Forget() {
    QMutexLocker lock(&known_mutex);
    known.reset();
    audio_said.reset();
    touch_said.reset();
}

QPixmap Games::Badged(const QPixmap& picture, const QString& game_id) {
    if (picture.isNull() || !Covers(game_id)) {
        return picture;
    }
    QPixmap out = picture;
    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal width = out.width() / out.devicePixelRatio();
    const qreal height = out.height() / out.devicePixelRatio();
    // A picture smaller than a few badges across gets a badge to match.
    const qreal side = std::min({26.0, width / 3.0, height / 3.0});
    if (side < 6) {
        return picture;
    }
    const qreal gap = 6.0 * side / 26.0;
    const QRectF box(width - gap - side, gap, side, side);
    painter.setBrush(Style::PopupBackground);
    painter.setPen(QPen(Style::Accent, std::max(1.0, side / 17.0)));
    painter.drawRoundedRect(box, side / 5.0, side / 5.0);
    const qreal inset = side * 0.22;
    Style::DrawOpenBook(painter, box.adjusted(inset, inset, -inset, -inset), Style::Accent,
                        std::max(1.2, side / 13.0));
    return out;
}

} // namespace ReaderUi
