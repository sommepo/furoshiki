// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "log_report.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QSysInfo>
#include <QThread>
#include <QUrl>
#include <QWindow>
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>
#include "library.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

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

QString SizeText(const QSize& size) {
    return QStringLiteral("%1x%2").arg(size.width()).arg(size.height());
}

#ifdef _WIN32

/// The own resolution of the display with that device name ("\\.\DISPLAY1"), or an empty size.
QSize NativeSize(const wchar_t* device) {
    UINT32 path_count = 0, mode_count = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS) {
        return {};
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(path_count);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(mode_count);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr) != ERROR_SUCCESS) {
        return {};
    }
    paths.resize(path_count);
    for (const DISPLAYCONFIG_PATH_INFO& path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
        name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        name.header.size = sizeof(name);
        name.header.adapterId = path.sourceInfo.adapterId;
        name.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&name.header) != ERROR_SUCCESS || wcscmp(name.viewGdiDeviceName, device) != 0) {
            continue;
        }
        DISPLAYCONFIG_TARGET_PREFERRED_MODE mode{};
        mode.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_PREFERRED_MODE;
        mode.header.size = sizeof(mode);
        mode.header.adapterId = path.targetInfo.adapterId;
        mode.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&mode.header) == ERROR_SUCCESS) {
            QSize size(static_cast<int>(mode.width), static_cast<int>(mode.height));
            // A display turned on its side: its own size is told as it is made.
            if (path.targetInfo.rotation == DISPLAYCONFIG_ROTATION_ROTATE90 || path.targetInfo.rotation == DISPLAYCONFIG_ROTATION_ROTATE270) {
                size.transpose();
            }
            return size;
        }
    }
    return {};
}

/// Who enlarges the window where the scaling is not 100%. A compatibility setting can take that
/// from the program, and Windows then stretches its finished picture, which blurs everything.
QString ScaledBy(HWND window) {
    switch (GetAwarenessFromDpiAwarenessContext(GetWindowDpiAwarenessContext(window))) {
    case DPI_AWARENESS_PER_MONITOR_AWARE:
        return QStringLiteral("Furoshiki");
    case DPI_AWARENESS_SYSTEM_AWARE:
        return QStringLiteral("Windows, on a display whose scaling is not the main one's");
    case DPI_AWARENESS_UNAWARE:
        return QStringLiteral("Windows (a compatibility setting: the window is stretched and looks blurred)");
    default:
        return QStringLiteral("not known");
    }
}

#endif

QList<Display> Displays(const QWindow* window) {
    QList<Display> found;
    for (const QScreen* screen : QGuiApplication::screens()) {
        Display display;
        display.scale = screen->devicePixelRatio();
        display.size = QSize(static_cast<int>(std::lround(screen->geometry().width() * display.scale)),
                             static_cast<int>(std::lround(screen->geometry().height() * display.scale)));
        display.rate = screen->refreshRate();
        display.window = window != nullptr && window->screen() == screen;
#ifdef _WIN32
        // From Windows itself: where it stretches the window, Qt is told a smaller display.
        if (const auto* native = screen->nativeInterface<QNativeInterface::QWindowsScreen>()) {
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            DEVMODEW mode{};
            mode.dmSize = sizeof(mode);
            if (GetMonitorInfoW(native->handle(), &info) && EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
                display.size = QSize(static_cast<int>(mode.dmPelsWidth), static_cast<int>(mode.dmPelsHeight));
                display.native = NativeSize(info.szDevice);
            }
        }
#endif
        found.append(display);
    }
    return found;
}

/// The displays and the program's window: what a blurred or wrongly sized picture may come from.
QString Picture(const QWindow* window) {
    QString out = DisplayLines(Displays(window));
    if (window != nullptr) {
        const double ratio = window->devicePixelRatio();
        const QSize pixels(static_cast<int>(std::lround(window->width() * ratio)), static_cast<int>(std::lround(window->height() * ratio)));
        const Qt::WindowStates states = window->windowStates();
        out += QStringLiteral("Window: %1 pixels, drawn at %2%, %3\n")
                   .arg(SizeText(pixels)).arg(std::lround(ratio * 100))
                   .arg(states.testFlag(Qt::WindowFullScreen)  ? QStringLiteral("full screen")
                        : states.testFlag(Qt::WindowMaximized) ? QStringLiteral("maximised")
                                                               : QStringLiteral("in a window"));
#ifdef _WIN32
        if (window->handle() != nullptr) {
            out += QStringLiteral("Scaled by: %1\n").arg(ScaledBy(reinterpret_cast<HWND>(window->winId())));
        }
#endif
    }
#ifndef _WIN32
    const QString session = qEnvironmentVariable("XDG_SESSION_TYPE"), desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP");
    out += QStringLiteral("Desktop: %1, session %2, window through %3\n")
               .arg(desktop.isEmpty() ? QStringLiteral("not known") : desktop,
                    session.isEmpty() ? QStringLiteral("not known") : session, QGuiApplication::platformName());
#endif
    for (const char* name : {"QT_SCALE_FACTOR", "QT_SCREEN_SCALE_FACTORS", "QT_ENABLE_HIGHDPI_SCALING", "QT_FONT_DPI"}) {
        if (!qEnvironmentVariableIsEmpty(name)) {
            out += QStringLiteral("%1: %2\n").arg(QLatin1String(name), qEnvironmentVariable(name));
        }
    }
    return out;
}

QString About(const QWindow* window) {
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
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n') + Picture(window);
}

} // namespace

QString DisplayLines(const QList<Display>& displays) {
    QString out;
    for (int i = 0; i < displays.size(); ++i) {
        const Display& display = displays[i];
        out += QStringLiteral("Display %1: %2 at %3%").arg(i + 1).arg(SizeText(display.size)).arg(std::lround(display.scale * 100));
        if (display.rate > 0) {
            out += QStringLiteral(", %1 Hz").arg(std::lround(display.rate));
        }
        if (!display.native.isEmpty() && display.native != display.size) {
            out += QStringLiteral(", its own resolution is %1").arg(SizeText(display.native));
        }
        if (display.window && displays.size() > 1) {
            out += QStringLiteral(", with the window");
        }
        out += QLatin1Char('\n');
    }
    return out;
}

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

QString Build(const QWindow* window) {
    QString out = QStringLiteral("Furoshiki log, %1\n\n").arg(QDateTime::currentDateTime().toString(Qt::ISODate));
    out += About(window);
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

QString Write(const QWindow* window) {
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
    const QByteArray text = Build(window).toUtf8();
    if (file.write(text) != text.size()) {
        return {};
    }
    return path;
}

} // namespace Home::LogReport
