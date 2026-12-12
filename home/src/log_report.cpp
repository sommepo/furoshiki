// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "log_report.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QSysInfo>
#include <QThread>
#include <QUrl>
#include <algorithm>
#include <utility>
#include "library.h"

namespace Home::LogReport {

namespace {

constexpr int MaxLines = 6000;

const QRegularExpression& SecretName() {
    static const QRegularExpression name(
        QStringLiteral("token|password|passwd|secret|apikey|api_key|_key$|^key$|code$|auth"),
        QRegularExpression::CaseInsensitiveOption);
    return name;
}

/// Matches setting keys that store service addresses or URLs whose hostnames should be redacted.
const QRegularExpression& AddressName() {
    static const QRegularExpression name(QStringLiteral("address|server|url$|host"), QRegularExpression::CaseInsensitiveOption);
    return name;
}

bool LooksSecret(const QString& value) {
    return value.size() >= 6 && !value.contains(QRegularExpression(QStringLiteral("\\s"))) &&
           !value.startsWith(QLatin1Char('/')) && !value.startsWith(QLatin1Char('{')) &&
           !value.startsWith(QLatin1Char('[')) && !value.contains(QStringLiteral("://")) &&
           !value.contains(QStringLiteral(":\\"));
}

/// The hosts of a kept address or list of them ("http://box.example:8642/x", "192.168.1.9:8642,
/// box.example:8642"), but never this computer's own name for itself.
QSet<QString> HostsIn(const QString& value) {
    QSet<QString> hosts;
    static const QRegularExpression between(QStringLiteral("[,;\\s]+"));
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9.:-]+$"));
    for (QString one : value.split(between, Qt::SkipEmptyParts)) {
        if (!one.contains(QStringLiteral("://"))) {
            one.prepend(QStringLiteral("x://"));
        }
        const QString host = QUrl(one).host();
        if (host.size() >= 4 && plain.match(host).hasMatch() && host != QStringLiteral("localhost") &&
            !host.startsWith(QStringLiteral("127.")) && host != QStringLiteral("::1")) {
            hosts.insert(host);
        }
    }
    return hosts;
}

/// Collects sensitive values (for secret-like keys) or hostnames (for address-like keys) to redact.
void Take(QSet<QString>& found, const QString& name, const QString& value) {
    if (SecretName().match(name).hasMatch()) {
        if (LooksSecret(value)) {
            found.insert(value);
        }
    } else if (AddressName().match(name).hasMatch()) {
        found.unite(HostsIn(value));
    }
}

QString ReadText(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

/// What the program keeps that may be a secret: its settings, and the JSON files in its folders.
QSet<QString> KeptSecrets() {
    QSet<QString> found;
    QSettings settings;
    for (const QString& key : settings.allKeys()) {
        Take(found, key.section(QLatin1Char('/'), -1), settings.value(key).toString());
    }
    // Save sync keeps a console's address and code in a folder of its own (program/save-sync/<key>).
    QStringList folders{SharedFolder(), SharedFolder() + QStringLiteral("/program"), SharedFolder() + QStringLiteral("/program/reader")};
    const QDir sync(SharedFolder() + QStringLiteral("/program/save-sync"));
    for (const QString& console : sync.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        folders << sync.filePath(console);
    }
    for (const QString& folder : std::as_const(folders)) {
        for (const QFileInfo& info : QDir(folder).entryInfoList({QStringLiteral("*.json"), QStringLiteral("*.ini")}, QDir::Files)) {
            if (info.size() < 512 * 1024) {
                found.unite(SecretsIn(ReadText(info.absoluteFilePath())));
            }
        }
    }
    return found;
}

QString About() {
    QStringList lines;
    QString build = QStringLiteral("Furoshiki %1").arg(QStringLiteral(FUROSHIKI_VERSION));
#ifdef HOME_PUBLIC
    build += QStringLiteral(", public");
#else
    build += QStringLiteral(", dev line");
#endif
    lines << build;
    lines << QStringLiteral("System: %1 (%2, kernel %3), %4")
                 .arg(QSysInfo::prettyProductName(), QSysInfo::productType(), QSysInfo::kernelVersion(),
                      QSysInfo::currentCpuArchitecture());
    lines << QStringLiteral("Processors: %1, Qt %2").arg(QThread::idealThreadCount()).arg(QString::fromLatin1(qVersion()));
    if (!qEnvironmentVariableIsEmpty("SteamDeck") || !qEnvironmentVariableIsEmpty("SteamOS")) {
        lines << QStringLiteral("Steam Deck (SteamOS)");
    }
    lines << QStringLiteral("Furoshiki's folder: %1").arg(QDir::toNativeSeparators(SharedFolder()));
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

} // namespace

QSet<QString> SecretsIn(const QString& text) {
    QSet<QString> found;
    // name=value (INI) and "name": "value" (JSON).
    static const QRegularExpression ini(QStringLiteral("^\\s*([^=\\s#;]+)\\s*=\\s*(\\S+)\\s*$"), QRegularExpression::MultilineOption);
    static const QRegularExpression json(QStringLiteral("\"([^\"\\\\]+)\"\\s*:\\s*\"((?:[^\"\\\\]|\\\\.)*)\""));
    for (const QRegularExpression* pattern : {&ini, &json}) {
        auto it = pattern->globalMatch(text);
        while (it.hasNext()) {
            const auto match = it.next();
            const QString name = match.captured(1).section(QLatin1Char('/'), -1);
            Take(found, name, match.captured(2));
        }
    }
    return found;
}

QString Redact(QString text, const QSet<QString>& secrets) {
    QStringList longest_first(secrets.begin(), secrets.end());
    std::sort(longest_first.begin(), longest_first.end(), [](const QString& a, const QString& b) { return a.size() > b.size(); });
    for (const QString& secret : longest_first) {
        if (!secret.isEmpty()) {
            text.replace(secret, QStringLiteral("[hidden]"));
        }
    }
    static const QRegularExpression said(
        QStringLiteral("\\b(\\w*(?:token|password|passwd|secret|apikey|api_key)|authorization|bearer)([\"'\\s:=]+)(?:(?:bearer|basic)\\s+)?[^\\s\"'&,;]{6,}"),
        QRegularExpression::CaseInsensitiveOption);
    text.replace(said, QStringLiteral("\\1\\2[hidden]"));
    static const QRegularExpression query(QStringLiteral("([?&](?:\\w*(?:token|password|passwd|secret|key)|code|pass|t)=)[^&\\s\"']+"),
                                          QRegularExpression::CaseInsensitiveOption);
    text.replace(query, QStringLiteral("\\1[hidden]"));
    return text;
}

QString HideHome(QString text, const QString& home) {
    // Not a bare root ("/", "C:/"): that would take every path apart.
    if (home.size() < 5) {
        return text;
    }
#ifdef _WIN32
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    QString forward = home, back = home;
    forward.replace(QLatin1Char('\\'), QLatin1Char('/'));
    back.replace(QLatin1Char('/'), QLatin1Char('\\'));
    text.replace(forward, QStringLiteral("~"), cs);
    if (back != forward) {
        text.replace(back, QStringLiteral("~"), cs);
    }
    return text;
}

QString LastLines(const QString& text, int count) {
    QStringList lines = text.split(QLatin1Char('\n'));
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) {
        lines.removeLast();
    }
    if (lines.size() <= count) {
        return lines.join(QLatin1Char('\n'));
    }
    const int left_out = static_cast<int>(lines.size()) - count;
    return QStringLiteral("(the first %1 lines left out)\n").arg(left_out) + lines.mid(left_out).join(QLatin1Char('\n'));
}

QString Folded(const QString& text, int keep) {
    // The time at a line's start ("21:26:14.715 "), and logcat's date and process too.
    static const QRegularExpression time(QStringLiteral(R"(^(\d\d-\d\d )?\d\d:\d\d:\d\d\.\d+\s+(\d+\s+\d+\s+)?)"));
    const auto words_of = [](const QString& line) {
        QString words = line;
        words.remove(time);
        return words.trimmed();
    };
    const QStringList lines = text.split(QLatin1Char('\n'));
    // How often each line comes in the whole text.
    QHash<QString, int> seen;
    for (const QString& line : lines) {
        if (const QString words = words_of(line); !words.isEmpty()) {
            ++seen[words];
        }
    }
    // The last `keep` of a line that keeps coming stay, so that the newest part of the log is
    // whole; the earlier ones go, with one note where the first of them stood.
    QHash<QString, int> met;
    QStringList order; ///< The lines that came more than `keep` times, in the order they first did
    QStringList out;
    for (const QString& line : lines) {
        const QString words = words_of(line);
        if (words.isEmpty()) {
            out.append(line);
            continue;
        }
        const int left_out = seen.value(words) - keep;
        const int count = ++met[words];
        if (count > left_out) {
            out.append(line);
        } else if (count == 1) {
            order.append(words);
            out.append(QStringLiteral("(this line keeps coming; the earlier ones are left out and counted at the end: %1)")
                           .arg(words.left(160)));
        }
    }
    while (!out.isEmpty() && out.last().trimmed().isEmpty()) {
        out.removeLast();
    }
    if (order.isEmpty()) {
        return out.join(QLatin1Char('\n'));
    }
    std::stable_sort(order.begin(), order.end(),
                     [&seen](const QString& a, const QString& b) { return seen.value(a) > seen.value(b); });
    out.append(QStringLiteral("(lines left out because they repeat)"));
    for (int i = 0; i < std::min<int>(20, static_cast<int>(order.size())); ++i) {
        out.append(QStringLiteral("  %1 more: %2").arg(seen.value(order[i]) - keep).arg(order[i].left(160)));
    }
    return out.join(QLatin1Char('\n'));
}

QString Build() {
    QString out = QStringLiteral("Furoshiki log, %1\n\n").arg(QDateTime::currentDateTime().toString(Qt::ISODate));
    out += About();
    const QString program = SharedFolder() + QStringLiteral("/program/");
    for (const auto& [title, name] : {std::pair{"The run before this one", "reader-home.old.log"}, std::pair{"This run", "furoshiki.log"}}) {
        const QString text = ReadText(program + QLatin1String(name));
        if (text.isEmpty()) {
            continue;
        }
        out += QStringLiteral("\n== %1: %2 ==\n").arg(QLatin1String(title), QLatin1String(name));
        out += LastLines(Folded(text), MaxLines) + QLatin1Char('\n');
    }
    return HideHome(Redact(out, KeptSecrets()), QDir::homePath());
}

QString Write() {
    QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (folder.isEmpty() || !QDir().mkpath(folder)) {
        folder = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    }
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        folder = QDir::homePath();
    }
    const QString path = QDir(folder).filePath(
        QStringLiteral("furoshiki-log-%1.txt").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmm"))));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return {};
    }
    const QByteArray text = Build().toUtf8();
    if (file.write(text) != text.size()) {
        return {};
    }
    return path;
}

} // namespace Home::LogReport
