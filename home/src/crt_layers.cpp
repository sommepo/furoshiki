// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <QList>
#include <QPair>
#include <QStringList>
#include "crt_layers.h"
#include "reader/core/crt.h"

namespace Home::CrtLayers {

namespace {

bool Known(const QString& key) {
    for (const Reader::Crt::Param& param : Reader::Crt::Params()) {
        if (!param.hidden && key == QLatin1String(param.key)) {
            return true;
        }
    }
    return false;
}

void Apply(Values& values, const QString& text) {
    const Values more = Parse(text);
    for (auto it = more.cbegin(); it != more.cend(); ++it) {
        values.insert(it.key(), it.value());
    }
}

QString Number(double value) {
    // As the reader writes them: thousandths, a point whatever the language.
    return QString::number(std::lround(value * 1000.0) / 1000.0, 'f', 3);
}

} // namespace

Values Parse(const QString& text) {
    Values out;
    for (const QString& pair : text.split(u';', Qt::SkipEmptyParts)) {
        const qsizetype at = pair.indexOf(u'=');
        if (at <= 0) {
            continue;
        }
        const QString key = pair.left(at).trimmed();
        bool ok = false;
        const double value = pair.mid(at + 1).trimmed().toDouble(&ok);
        if (ok && Known(key)) {
            out.insert(key, value);
        }
    }
    return out;
}

QString Join(const Values& values) {
    QStringList parts;
    for (const Reader::Crt::Param& param : Reader::Crt::Params()) {
        const QString key = QString::fromLatin1(param.key);
        if (values.contains(key)) {
            parts.append(key + u'=' + Number(values.value(key)));
        }
    }
    return parts.join(u';');
}

Values Initial() {
    Values out;
    for (const Reader::Crt::Param& param : Reader::Crt::Params()) {
        if (!param.hidden) {
            out.insert(QString::fromLatin1(param.key), param.initial);
        }
    }
    return out;
}

Reader::Crt::Values ForCrt(const Values& values) {
    return Reader::Crt::Read(Join(values).toStdString());
}

bool Takes(const QString& console) {
    // The 3DS and DS have no television to look like; the Vita's core does not draw the filter.
    return console != QStringLiteral("3ds") && console != QStringLiteral("nds") && console != QStringLiteral("psvita");
}

Values Resolved(const PlaySettings& play, const QString& console, const QString& game) {
    Values values = Initial();
    if (!Takes(console)) {
        values.insert(QStringLiteral("screen"), Reader::Crt::ScreenOff);
        return values;
    }
    Apply(values, play.Raw(Key));
    if (!console.isEmpty()) {
        Apply(values, play.Raw(Key, console));
        if (!game.isEmpty()) {
            Apply(values, play.Raw(Key, console, game));
        }
    }
    return values;
}

Values Below(const PlaySettings& play, const QString& console, const QString& game) {
    if (!console.isEmpty() && !game.isEmpty()) {
        return Resolved(play, console);
    }
    if (!console.isEmpty()) {
        return Resolved(play, {});
    }
    return Initial();
}

void Store(PlaySettings& play, const Values& values, const QString& console, const QString& game) {
    const Values below = Below(play, console, game);
    Values own;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (!below.contains(it.key()) || std::fabs(below.value(it.key()) - it.value()) > 0.0005) {
            own.insert(it.key(), it.value());
        }
    }
    play.Set(Key, Join(own), console, game);
}

Layer Target(const PlaySettings& play, const QString& console, const QString& game) {
    if (!console.isEmpty() && !game.isEmpty() && play.IsSet(Key, console, game)) {
        return {console, game};
    }
    if (!console.isEmpty() && play.IsSet(Key, console)) {
        return {console, {}};
    }
    return {};
}

QString Off(const QString& text) {
    QStringList pairs = text.split(u';', Qt::SkipEmptyParts);
    bool was_on = false;
    for (QString& pair : pairs) {
        const qsizetype at = pair.indexOf(u'=');
        if (at > 0 && pair.left(at).trimmed() == QStringLiteral("enabled") && pair.mid(at + 1).trimmed().toDouble() >= 0.5) {
            pair = QStringLiteral("enabled=0.000");
            was_on = true;
        }
    }
    return was_on ? pairs.join(u';') : text;
}

int CarryOver(PlaySettings& play, const QString& base) {
    // The layers from the bottom up, each compared with what the ones under it became.
    QList<QPair<QString, QString>> layers = play.LayersWith(OldKey);
    const QPair<QString, QString> all;
    if (!base.isEmpty() && !layers.contains(all)) {
        layers.append(all);
    }
    const auto height = [](const QPair<QString, QString>& layer) {
        return layer.first.isEmpty() ? 0 : layer.second.isEmpty() ? 1 : 2;
    };
    std::stable_sort(layers.begin(), layers.end(), [&](const auto& a, const auto& b) { return height(a) < height(b); });
    for (const auto& [console, game] : std::as_const(layers)) {
        // A later value of a line counts before an earlier one, as a higher layer before a lower.
        QStringList lines{QStringLiteral("enabled=0.000"), base, play.Raw(OldKey)};
        if (!console.isEmpty()) {
            lines.append(play.Raw(OldKey, console));
        }
        if (!game.isEmpty()) {
            lines.append(play.Raw(OldKey, console, game));
        }
        const std::string now = Reader::Crt::FromOld(lines.join(u';').toStdString());
        Store(play, Parse(QString::fromStdString(now)), console, game);
    }
    return static_cast<int>(layers.size());
}

QString ScreenName(const PlaySettings& play, const QString& console, const QString& game) {
    const Reader::Crt::Param& param = Reader::Crt::Params()[Reader::Crt::kScreen];
    const int screen = static_cast<int>(std::lround(Resolved(play, console, game).value(QString::fromLatin1(param.key))));
    for (const QString& entry : QString::fromUtf8(param.choices).split(u'|')) {
        if (entry.section(u'=', 0, 0).toInt() == screen) {
            return entry.section(u'=', 1);
        }
    }
    return {};
}

QString Summary(const PlaySettings& play, const QStringList& consoles) {
    const auto on = [&play](const QString& console, const QString& game = {}) {
        return std::lround(Resolved(play, console, game).value(QStringLiteral("screen"))) != Reader::Crt::ScreenOff;
    };
    QStringList names;
    qsizetype with = 0;
    for (const QString& console : consoles) {
        if (!Takes(console)) {
            continue;
        }
        names.append(ScreenName(play, console));
        with += on(console) ? 1 : 0;
    }
    if (with == 0) {
        // Off for every console: a game may still have it by itself.
        qsizetype games = 0;
        for (const auto& [console, game] : play.LayersWith(Key)) {
            games += !game.isEmpty() && on(console, game) ? 1 : 0;
        }
        if (games > 0 && !names.isEmpty()) {
            return games == 1 ? QStringLiteral("On · 1 game") : QStringLiteral("On · %1 games").arg(games);
        }
    }
    names.removeDuplicates();
    if (names.size() <= 1) {
        return names.isEmpty() ? ScreenName(play) : names.first();
    }
    return with == 1 ? QStringLiteral("On · 1 console") : QStringLiteral("On · %1 consoles").arg(with);
}

} // namespace Home::CrtLayers
