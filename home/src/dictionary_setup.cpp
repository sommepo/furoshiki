// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "dictionary_setup.h"

#include <algorithm>
#include <optional>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>

namespace Home::DictionarySetup {

namespace {

const QSet<QString>& Kinds() {
    static const QSet<QString> kinds{QStringLiteral("word"), QStringLiteral("grammar"), QStringLiteral("kanji"), QStringLiteral("name")};
    return kinds;
}
const QSet<QString>& Folds() {
    static const QSet<QString> folds{QStringLiteral("open"), QStringLiteral("folded")};
    return folds;
}
const QSet<QString>& Categories() {
    static const QSet<QString> categories{QStringLiteral("monolingual"), QStringLiteral("bilingual"), QStringLiteral("exclude"),
                                          QStringLiteral("none")};
    return categories;
}

QString OneOf(const QJsonObject& one, const char* key, const QSet<QString>& known) {
    const QString value = one.value(QLatin1String(key)).toString();
    return known.contains(value) ? value : QString();
}

} // namespace

QByteArray Write(const QList<DictionaryEntry>& list, const QString& written) {
    QJsonArray dictionaries;
    for (const DictionaryEntry& entry : list) {
        if (entry.names) {
            continue;
        }
        QJsonObject one{{QStringLiteral("title"), entry.title}, {QStringLiteral("enabled"), entry.enabled}};
        if (!entry.revision.isEmpty()) {
            one.insert(QStringLiteral("revision"), entry.revision);
        }
        if (entry.kind_chosen && Kinds().contains(entry.kind)) {
            one.insert(QStringLiteral("type"), entry.kind);
        }
        if (Folds().contains(entry.fold)) {
            one.insert(QStringLiteral("fold"), entry.fold);
        }
        if (!entry.own_name.isEmpty()) {
            one.insert(QStringLiteral("name"), entry.own_name);
        }
        if (!entry.own_css.isEmpty()) {
            one.insert(QStringLiteral("css"), entry.own_css);
        }
        if (entry.category_chosen) {
            one.insert(QStringLiteral("category"), entry.category.isEmpty() ? QStringLiteral("none") : entry.category);
        }
        dictionaries.append(one);
    }
    const QJsonObject file{{QStringLiteral("format"), 1},
                           {QStringLiteral("furoshiki"), QStringLiteral("dictionary-setup")},
                           {QStringLiteral("written"), written},
                           {QStringLiteral("dictionaries"), dictionaries}};
    return QJsonDocument(file).toJson(QJsonDocument::Indented);
}

Plan Read(const QByteArray& file, const QList<DictionaryEntry>& installed) {
    Plan plan;
    const QJsonObject root = QJsonDocument::fromJson(file).object();
    if (root.value(QStringLiteral("furoshiki")).toString() != QStringLiteral("dictionary-setup") ||
        !root.value(QStringLiteral("dictionaries")).isArray()) {
        plan.error = QStringLiteral("This isn't a dictionary setup file");
        return plan;
    }
    // The file's dictionaries by title, the first of a title counting.
    QStringList titles;
    QHash<QString, QJsonObject> by_title;
    for (const QJsonValue& value : root.value(QStringLiteral("dictionaries")).toArray()) {
        const QJsonObject one = value.toObject();
        const QString title = one.value(QStringLiteral("title")).toString();
        if (!title.isEmpty() && !by_title.contains(title)) {
            titles.append(title);
            by_title.insert(title, one);
        }
    }
    if (titles.isEmpty()) {
        plan.error = QStringLiteral("There are no dictionaries in this file");
        return plan;
    }
    // The installed ones the file names, by title, in their present order; the others each
    // after the named one they follow now.
    QHash<QString, QList<qint64>> named;
    QHash<qint64, QList<qint64>> after;
    QList<qint64> top;
    qint64 last = -1;
    QSet<QString> present;
    for (const DictionaryEntry& entry : installed) {
        if (entry.names) {
            continue;
        }
        present.insert(entry.title);
        if (by_title.contains(entry.title)) {
            named[entry.title].append(entry.id);
            last = entry.id;
            const QJsonObject one = by_title.value(entry.title);
            Setting setting;
            setting.id = entry.id;
            setting.enabled = one.value(QStringLiteral("enabled")).toBool(true);
            setting.kind = OneOf(one, "type", Kinds());
            setting.fold = OneOf(one, "fold", Folds());
            setting.name = one.value(QStringLiteral("name")).toString();
            setting.css = one.value(QStringLiteral("css")).toString();
            setting.category = OneOf(one, "category", Categories());
            plan.settings.append(setting);
        } else {
            ++plan.left;
            (last < 0 ? top : after[last]).append(entry.id);
        }
    }
    plan.order = top;
    for (const QString& title : titles) {
        if (!present.contains(title)) {
            plan.missing.append(title);
            continue;
        }
        for (qint64 id : named.value(title)) {
            plan.order.append(id);
            plan.order.append(after.value(id));
        }
    }
    if (plan.settings.isEmpty()) {
        plan.error = QStringLiteral("None of the dictionaries in this file are installed");
    }
    return plan;
}

QString RevisionText(const QJsonValue& value) {
    if (value.isString()) {
        return value.toString().trimmed();
    }
    if (value.isDouble()) {
        const double n = value.toDouble();
        const qint64 whole = static_cast<qint64>(n);
        return static_cast<double>(whole) == n ? QString::number(whole) : QString::number(n);
    }
    return {};
}

namespace {

struct ParsedRevision {
    QString prefix;
    QStringList parts;
};

std::optional<ParsedRevision> ParseRevision(const QString& text) {
    static const QRegularExpression pattern(
        QStringLiteral(R"(^(?:([vVrR])|([A-Za-z][A-Za-z0-9]*[._\-\s]))?(\d+(?:[.\-_T:]\d+)*)Z?$)"));
    const QRegularExpressionMatch match = pattern.match(text.trimmed());
    if (!match.hasMatch()) {
        return std::nullopt;
    }
    ParsedRevision out;
    if (!match.captured(1).isEmpty()) {
        out.prefix = match.captured(1).toLower();
    } else {
        out.prefix = match.captured(2);
    }
    const QString numeric = match.captured(3);
    static const QRegularExpression sep(QStringLiteral(R"([.\-_T:])"));
    QStringList parts = numeric.split(sep, Qt::SkipEmptyParts);
    // Treat compact YYYYMMDD dates (19000101..29991231) as [YYYY, MM, DD] so they compare
    // cleanly with dashed/dotted dates like YYYY-MM-DD.
    if (parts.size() == 1 && parts[0].size() == 8) {
        const int year = parts[0].mid(0, 4).toInt();
        const int month = parts[0].mid(4, 2).toInt();
        const int day = parts[0].mid(6, 2).toInt();
        if (year >= 1900 && year <= 2999 && month >= 1 && month <= 12 && day >= 1 && day <= 31) {
            parts = {parts[0].mid(0, 4), parts[0].mid(4, 2), parts[0].mid(6, 2)};
        }
    }
    out.parts = std::move(parts);
    return out;
}

int CompareNumericPart(const QString& a, const QString& b) {
    auto strip = [](const QString& s) {
        qsizetype i = 0;
        while (i + 1 < s.size() && s[i] == u'0') {
            ++i;
        }
        return s.mid(i);
    };
    const QString sa = strip(a);
    const QString sb = strip(b);
    if (sa.size() != sb.size()) {
        return sa.size() < sb.size() ? -1 : 1;
    }
    return sa < sb ? -1 : sa > sb ? 1 : 0;
}

} // namespace

bool IsNewerRevision(const QString& current, const QString& candidate) {
    const QString cur = current.trimmed();
    const QString cand = candidate.trimmed();
    if (cand.isEmpty() || cand == cur) {
        return false;
    }
    if (cur.isEmpty()) {
        return true;
    }
    const auto pa = ParseRevision(cur);
    const auto pb = ParseRevision(cand);
    if (pa && pb && pa->prefix == pb->prefix) {
        const qsizetype count = std::max(pa->parts.size(), pb->parts.size());
        for (qsizetype i = 0; i < count; ++i) {
            const QString a = i < pa->parts.size() ? pa->parts[i] : QStringLiteral("0");
            const QString b = i < pb->parts.size() ? pb->parts[i] : QStringLiteral("0");
            const int cmp = CompareNumericPart(a, b);
            if (cmp != 0) {
                return cmp < 0;
            }
        }
        return false;
    }
    return cand != cur;
}

QStringList UpdatePreviewLines(const QList<DictionaryUpdate>& updates) {
    QStringList lines;
    for (const DictionaryUpdate& one : updates) {
        if (one.revision.trimmed().isEmpty()) {
            lines.append(QStringLiteral("%1: %2").arg(one.title, one.new_revision));
        } else {
            lines.append(QStringLiteral("%1: %2 → %3").arg(one.title, one.revision, one.new_revision));
        }
    }
    return lines;
}

UpdateCheck ParseUpdateIndex(const QByteArray& body, const QString& current_revision, const QString& fallback_download) {
    UpdateCheck out;
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (!doc.isObject()) {
        return out;
    }
    const QJsonObject index = doc.object();
    const QString now = RevisionText(index.value(QStringLiteral("revision")));
    if (now.isEmpty()) {
        return out;
    }
    out.valid_json = true;
    const QString named = index.value(QStringLiteral("downloadUrl")).toString().trimmed();
    out.revision = now;
    if (IsNewerRevision(current_revision, now)) {
        const QString url = named.isEmpty() ? fallback_download.trimmed() : named;
        if (url.startsWith(QStringLiteral("https://")) || url.startsWith(QStringLiteral("http://"))) {
            out.has_update = true;
            out.download = url;
        }
    }
    return out;
}

QString UpdateCheckSummary(const QStringList& titles, int failed) {
    const QString failed_text = failed <= 0
                                    ? QString()
                                    : failed == 1 ? QStringLiteral("Couldn't check 1 dictionary for updates")
                                                  : QStringLiteral("Couldn't check %1 dictionaries for updates").arg(failed);
    if (titles.isEmpty()) {
        return failed > 0 ? failed_text : QStringLiteral("All dictionaries are up to date");
    }
    const QString found_text = titles.size() <= 3
                                   ? QStringLiteral("Update available for %1").arg(titles.join(QStringLiteral(", ")))
                                   : QStringLiteral("Updates available for %1 dictionaries").arg(titles.size());
    return failed > 0 ? found_text + QStringLiteral(" · ") + failed_text : found_text;
}

QString ImportSummary(const ImportCounts& c) {
    QStringList parts;
    if (c.downloaded && c.imported > 0) {
        parts.append(c.imported == c.fetched_names.size() ? QStringLiteral("%1 installed").arg(c.fetched_names.join(QStringLiteral(" and ")))
                     : c.imported == 1                    ? QStringLiteral("1 dictionary installed")
                                                          : QStringLiteral("%1 dictionaries installed").arg(c.imported));
    } else if (c.imported == 1 && c.files_count == 1 && !c.last_title.isEmpty()) {
        parts.append(c.last_entries == 1 ? QStringLiteral("Imported %1 (1 entry)").arg(c.last_title)
                     : c.last_entries > 1
                         ? QStringLiteral("Imported %1 (%2 entries)").arg(c.last_title, QLocale(QLocale::English).toString(c.last_entries))
                         : QStringLiteral("Imported %1").arg(c.last_title));
    } else if (c.imported > 0 || (c.already == 0 && c.problems == 0)) {
        parts.append(c.imported == 1 ? QStringLiteral("Imported 1 dictionary") : QStringLiteral("Imported %1 dictionaries").arg(c.imported));
    }
    if (c.already > 0) {
        parts.append(QStringLiteral("%1 already installed").arg(c.already));
    }
    if (c.update_links_added > 0) {
        parts.append(c.update_links_added == 1 ? QStringLiteral("1 can now be checked for updates")
                                               : QStringLiteral("%1 can now be checked for updates").arg(c.update_links_added));
    }
    if (c.problems > 0) {
        parts.append(c.problems == 1 ? QStringLiteral("1 error") : QStringLiteral("%1 errors").arg(c.problems));
    }
    if (c.cancelled) {
        parts.append(QStringLiteral("cancelled"));
    }
    if (c.imported == 0 && c.already == 0 && c.problems == 0 && !c.cancelled && !c.downloaded) {
        parts = {QStringLiteral("No Yomitan dictionaries found")};
    }
    return parts.join(QStringLiteral(" · "));
}

} // namespace Home::DictionarySetup
