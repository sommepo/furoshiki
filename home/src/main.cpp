// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Furoshiki: one program that plays the games of every console itself, each emulator a core it
// loads.
//   reader-home [--script FILE] [--dry-run] [--window] [--play FILE | --lines ID] [--pair LINK | LINK]
// --script runs a test's commands (home_window.h); --dry-run starts no app and says what it
// would have started; --window keeps it out of full screen whatever the settings say; --play
// plays a game here at once, with the core whose console's files it is; --pair (or
// the link alone, as a URL handler for readersync: hands it) sets save sync up from a pairing
// link and shows the settings window's Save sync tab.

#include <cstdio>
#include <mutex>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QFontInfo>
#include <QLockFile>
#include <QMessageBox>
#include <QSettings>
#include "app_icon.h"
#include "home_window.h"
#include "hook_runner.h"
#include "library.h"
#include "restart.h"
#include "settings_places.h"
#include "reader/qt/reader_overlay.h"
#include "reader/qt/reader_session.h"
#ifndef READER_NO_SAVE_SYNC
#include "pairing.h"
#endif
#include "line_titles.h"
#include "main_window.h"
#include "scene_store.h"
#if !defined(_WIN32)
#include <unistd.h>
#endif
#if defined(_WIN32)
#include <csignal>
#include <cstring>
#include <io.h>
#include <windows.h>
#endif

namespace {

/// The program's log, also kept in a file (program/furoshiki.log in Furoshiki's folder, the
/// run before as reader-home.old.log): on Windows a program with a window has no output to
/// read, and what a core says of a game (that it found its files) is only there.
QFile* g_log = nullptr;
std::mutex g_log_mutex;
QtMessageHandler g_qt_handler = nullptr;

void LogMessage(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    {
        std::scoped_lock lock{g_log_mutex};
        if (g_log != nullptr) {
            const char* kind = type == QtWarningMsg ? "warning" : type == QtCriticalMsg || type == QtFatalMsg ? "error" : "info";
            g_log->write(QStringLiteral("%1 %2 %3\n")
                             .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz")),
                                  QLatin1String(kind), message)
                             .toUtf8());
            g_log->flush();
        }
    }
    if (g_qt_handler != nullptr) {
        g_qt_handler(type, context, message);
    }
}

#if defined(_WIN32)
/// What ended the program, written straight into the log (the program may be in no state for
/// more): the reason, then each frame of the stack as module+offset, to be read against the
/// builds' symbols (a core's own errors abort without Windows' report).
void WriteEnd(const char* reason, void* const* frames, int count) {
    const int file = g_log != nullptr ? g_log->handle() : -1;
    if (file < 0) {
        return;
    }
    char line[512];
    int length = std::snprintf(line, sizeof(line), "error The program ended: %s\n", reason);
    _write(file, line, static_cast<unsigned>(length));
    for (int i = 0; i < count; ++i) {
        HMODULE module = nullptr;
        char name[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<LPCSTR>(frames[i]), &module) && module != nullptr) {
            GetModuleFileNameA(module, name, MAX_PATH);
        }
        const char* base = std::strrchr(name, '\\');
        length = std::snprintf(line, sizeof(line), "error   %s+%llx\n", base != nullptr ? base + 1 : name,
                               static_cast<unsigned long long>(static_cast<const char*>(frames[i]) -
                                                               reinterpret_cast<const char*>(module)));
        _write(file, line, static_cast<unsigned>(length));
    }
    _commit(file);
}

void OnAbort(int) {
    void* frames[48];
    const int count = CaptureStackBackTrace(1, 48, frames, nullptr);
    WriteEnd("aborted (an error no part of it handled)", frames, count);
    std::signal(SIGABRT, SIG_DFL);
    std::abort();
}

LONG WINAPI OnCrash(EXCEPTION_POINTERS* info) {
    char reason[96];
    std::snprintf(reason, sizeof(reason), "crashed (exception %08lx)", info->ExceptionRecord->ExceptionCode);
    void* at = info->ExceptionRecord->ExceptionAddress;
    WriteEnd(reason, &at, 1);
    return EXCEPTION_CONTINUE_SEARCH; // Windows' own report as well
}
#endif

void OpenLog() {
    const QString folder = Home::SharedFolder() + QStringLiteral("/program");
    QDir().mkpath(folder);
    const QString file = folder + QStringLiteral("/furoshiki.log");
    QFile::remove(folder + QStringLiteral("/reader-home.old.log"));
    QFile::rename(file, folder + QStringLiteral("/reader-home.old.log"));
    auto* log = new QFile(file); // kept open to the end, whatever runs then
    if (log->open(QIODevice::WriteOnly | QIODevice::Text)) {
        g_log = log;
        g_qt_handler = qInstallMessageHandler(&LogMessage);
#if defined(_WIN32)
        std::signal(SIGABRT, &OnAbort);
        SetUnhandledExceptionFilter(&OnCrash);
#endif
    } else {
        delete log;
    }
}

/// Puts in place the settings that Import settings left for this start, before anything reads one.
/// Returns what the page is to say about it, or nothing where none were left.
QString ImportSettings(const QStringList& arguments) {
    const QString folder = Home::SharedFolder() + QStringLiteral("/program");
    QFile file(Home::SettingsFile::Waiting(folder));
    if (!file.exists()) {
        return {};
    }
    Home::Restart::WaitForFormer(arguments);
    QLockFile lock(folder + QStringLiteral("/instance.lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(3000)) {
        qInfo("settings: another Furoshiki is running; the import is left to it");
        return {};
    }
    QString error;
    const QJsonObject settings = file.open(QIODevice::ReadOnly) ? Home::SettingsFile::Parse(file.readAll(), error) : QJsonObject();
    QSettings program;
    const bool done = !settings.isEmpty() && Home::SettingsFile::Apply(settings, Home::SettingsFile::PlacesOf(program));
    // Never tried again: settings changed after this start would be lost with it.
    file.remove();
    if (!done) {
        qWarning("settings: the import could not be put in place");
        return QStringLiteral("Couldn't import settings");
    }
    qInfo("settings: imported");
    return QStringLiteral("Settings imported");
}

/// The program, from its window's first showing to Qt's last object: the games stopped, what
/// was read written, the reader taken down (it belongs to the application object).
int Run(int argc, char** argv) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("reader-home"));
    QCoreApplication::setApplicationName(QStringLiteral("reader-home"));
    const QString portable = Home::PortableFolder();
    if (!portable.isEmpty()) {
        // A portable copy: its choices in an ini file in its own folder, not the user's registry
        // or config folder, which any other Furoshiki on the computer uses.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, portable + QStringLiteral("/settings"));
        // Its data folder for every part that looks for the shared folder by itself (the reader's
        // settings and dictionaries) and for the programs it starts.
        if (qEnvironmentVariableIsEmpty("READER_HOME_DIR")) {
            qputenv("READER_HOME_DIR", QDir::toNativeSeparators(portable + QStringLiteral("/data")).toUtf8());
        }
    }
    const bool moved = Home::MoveOldFolder();
    // A card's link to a scene goes to the Furoshiki that is open. Before the log, which is that one's.
    QString scene;
    for (const QString& argument : app.arguments().mid(1)) {
        if (!Home::Scenes::IdOf(argument).isEmpty()) {
            scene = argument;
        }
    }
    if (!scene.isEmpty() && Home::Scenes::HandOver(scene)) {
        return 0;
    }
    Home::ApplyChosenIcon();
    OpenLog();
    if (moved) {
        qInfo("Furoshiki: the folder of its former name (reader-home) is now %s", qPrintable(Home::SharedFolder()));
    }
    const QString imported = ImportSettings(app.arguments());
    // A machine whose own fonts have no Japanese (a test without a display) names a font file.
    const QString font_file = qEnvironmentVariable("READER_HOME_FONT");
    if (!font_file.isEmpty()) {
        const int id = QFontDatabase::addApplicationFont(font_file);
        const QStringList families = QFontDatabase::applicationFontFamilies(id);
        if (!families.isEmpty()) {
            QApplication::setFont(QFont(families.first()));
        }
    }
    // Kanji in a widget that names no font of its own take a Japanese font's forms. Japanese and
    // Chinese share these characters but draw some differently, and the system's own fallback on a
    // computer set to another language can pick Chinese forms. The interface font stays first for
    // the rest of the text, unless it has kanji of its own (a Chinese or Korean font), which would
    // then be used for them.
    {
        QFont app_font = QApplication::font();
        const QString used = QFontInfo(app_font).family();
        const QStringList japanese = ReaderUi::Style::JapaneseFamilies();
        const QList<QFontDatabase::WritingSystem> systems = QFontDatabase::writingSystems(used);
        const bool own_kanji = systems.contains(QFontDatabase::SimplifiedChinese) ||
                               systems.contains(QFontDatabase::TraditionalChinese) ||
                               systems.contains(QFontDatabase::Korean);
        app_font.setFamilies(own_kanji && !japanese.contains(used) ? japanese : QStringList{used} + japanese);
        QApplication::setFont(app_font);
    }
    const QStringList arguments = app.arguments();
    // What was read, and the dictionaries: without them nothing here can work, and the reason is
    // one the user can put right (a folder that cannot be written, a full disk).
    try {
        ReaderUi::ReaderSession::Instance().Settings();
    } catch (const std::exception& error) {
        const QString folder = QDir::toNativeSeparators(ReaderUi::ReaderSession::DataDirectory());
        qCritical("the reading data in %s could not be opened: %s", qPrintable(folder), error.what());
        QMessageBox::critical(nullptr, QStringLiteral("Furoshiki"),
                              QStringLiteral("Furoshiki couldn't open its data in\n%1\n\nCheck that the folder can be written to and "
                                             "that the disk has free space, then start Furoshiki again.")
                                  .arg(folder));
        return 1;
    }
    // One window: Furoshiki's page, and the game a core plays in it.
    Home::MainWindow main_window;
    Home::HomeWindow& window = main_window.Home();
    window.SetDryRun(arguments.contains(QStringLiteral("--dry-run")));
    window.SetWindowed(arguments.contains(QStringLiteral("--window")));
    window.ShowAsSet();
    if (!imported.isEmpty()) {
        window.Notify(imported);
    }
    if (const int play = arguments.indexOf(QStringLiteral("--play")); play >= 0 && play + 1 < arguments.size()) {
        QString error;
        if (!main_window.Play(arguments[play + 1], QString(), error)) {
            if (!error.isEmpty()) { // empty when the page asks for the console's files instead
                qWarning("--play: %s", qPrintable(error));
                window.Notify(error); // on the page, which stays
            }
        }
    }
    if (!scene.isEmpty()) {
        main_window.OpenScene(scene);
    }
    // --lines ID: a title read from lines (line_titles.h), as its file among the apps' says.
    if (const int lines = arguments.indexOf(QStringLiteral("--lines")); lines >= 0 && lines + 1 < arguments.size()) {
        QString error = QStringLiteral("No game with ID %1").arg(arguments[lines + 1]);
        bool read = false;
        for (const Home::Lines::Title& title : Home::Lines::Load(Home::SharedFolder()).titles) {
            if (title.id == arguments[lines + 1].toUpper()) {
                read = main_window.ReadLines(Home::Lines::PathOf(title), error);
            }
        }
        if (!read) {
            qWarning("--lines: %s", qPrintable(error));
            window.Notify(error);
        }
    }
#ifndef READER_NO_SAVE_SYNC
    {
        QString link;
        if (const int pair = arguments.indexOf(QStringLiteral("--pair")); pair >= 0 && pair + 1 < arguments.size()) {
            link = arguments[pair + 1];
        }
        for (const QString& argument : arguments.mid(1)) {
            if (link.isEmpty() && Home::LooksLikePairing(argument)) {
                link = argument;
            }
        }
        if (!link.isEmpty()) {
            QString error;
            if (!main_window.UsePairing(link, error)) {
                qWarning("--pair: %s", qPrintable(error));
            }
        }
    }
#endif
    const int at = arguments.indexOf(QStringLiteral("--script"));
    if (at >= 0 && at + 1 < arguments.size()) {
        QFile file(arguments[at + 1]);
        if (file.open(QIODevice::ReadOnly)) {
            window.RunScript(QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts));
        }
    }
    const int code = app.exec();
    Home::Hooks::FinishStopped(); // a hook is out of its game before the program is gone
    return code;
}

} // namespace

#if defined(__linux__)
// The Linux launch wrapper prepends its bundled lib directory to LD_LIBRARY_PATH and exports it
// in FUROSHIKI_PACKAGE_LIB. The dynamic loader already captured that search path at process start
// (including for subsequent dlopen calls), so strip it from LD_LIBRARY_PATH before spawning child
// processes such as curl or xdg-open; otherwise the bundled libcurl breaks system curl (error 77).
static void LeavePackageLibrariesToThisProcess() {
    const QByteArray lib = qgetenv("FUROSHIKI_PACKAGE_LIB");
    if (lib.isEmpty()) {
        return;
    }
    QList<QByteArray> kept;
    for (const QByteArray& part : qgetenv("LD_LIBRARY_PATH").split(':')) {
        if (!part.isEmpty() && part != lib) {
            kept.append(part);
        }
    }
    if (kept.isEmpty()) {
        qunsetenv("LD_LIBRARY_PATH");
    } else {
        qputenv("LD_LIBRARY_PATH", kept.join(':'));
    }
    qunsetenv("FUROSHIKI_PACKAGE_LIB");
}
#endif

int main(int argc, char** argv) {
#if defined(__linux__)
    LeavePackageLibrariesToThisProcess();
#endif
    const int code = Run(argc, argv);
    // Application shutdown is complete. Loaded emulator cores keep threads and static objects
    // that do not tear down cleanly during DLL unload (on Windows, DLL exit runs after other
    // threads are terminated, causing hangs or crashes on join), so terminate the process directly.
    std::fflush(nullptr);
#if defined(_WIN32)
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
#else
    _exit(code);
#endif
    return code;
}
