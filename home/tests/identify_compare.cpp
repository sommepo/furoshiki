// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Compares the shared ID reader (shared/identify/game_id.h) with each core's own identify on
// real game files. Not a test of the build: it needs the cores and games, which are not in Git.
//   identify-compare CORE_FOLDER DATA_FOLDER ROOT...
// Every file under the roots (four folders deep) whose type a core in CORE_FOLDER takes is
// handed to that core's identify and to the shared reader; each line says what both found,
// and a line beginning DIFF is where they disagree on a game the core identified. Files the
// shared reader leaves Unknown are counted apart. One core runs at a time.

#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <QCoreApplication>
#include <QDir>
#include <QSet>
#include <QFileInfo>
#include "core_library.h"
#include "core_session.h"
#include "game_id.h"

namespace {

// Files under `folder`, links followed, each real folder once, `depth` levels down.
void Walk(const QString& folder, int depth, QSet<QString>& seen, QStringList& files) {
    const QString real = QFileInfo(folder).canonicalFilePath();
    if (real.isEmpty() || seen.contains(real)) {
        return;
    }
    seen.insert(real);
    for (const QFileInfo& entry : QDir(folder).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (entry.isDir()) {
            if (depth > 1) {
                Walk(entry.filePath(), depth - 1, seen, files);
            }
        } else {
            files.append(entry.filePath());
        }
    }
}

QStringList FilesUnder(const QStringList& roots) {
    QStringList files;
    QSet<QString> seen;
    for (const QString& root : roots) {
        Walk(root, 4, seen, files);
    }
    files.removeDuplicates();
    return files;
}

const char* Name(Identify::Result result) {
    switch (result) {
    case Identify::Result::Found:
        return "found";
    case Identify::Result::NotAGame:
        return "not a game";
    case Identify::Result::Unknown:
        return "unknown";
    }
    return "?";
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc < 4) {
        std::fprintf(stderr, "usage: %s CORE_FOLDER DATA_FOLDER ROOT...\n", argv[0]);
        return 2;
    }
    QStringList roots;
    for (int i = 3; i < argc; ++i) {
        roots.append(QString::fromLocal8Bit(argv[i]));
    }
    const QStringList files = FilesUnder(roots);
    std::printf("%lld files under the roots\n", static_cast<long long>(files.size()));

    int same = 0, diff = 0, unknown = 0, extra = 0;
    std::set<QString> handled;
    for (const QString& path : Home::FindCores(QString::fromLocal8Bit(argv[1]))) {
        Home::Core core;
        QString error;
        if (!Home::LoadCore(path, core, error) || core.api == nullptr) {
            std::printf("core %s did not load: %s\n", qPrintable(path), qPrintable(error));
            continue;
        }
        const reader_core_info& info = *core.info;
        std::set<std::string> types;
        for (uint32_t i = 0; i < info.file_type_count; ++i) {
            types.insert(info.file_types[i]);
        }
        const std::string console = info.key;
        const QByteArray data = QDir(QString::fromLocal8Bit(argv[2])).filePath(QString::fromUtf8(info.key)).toUtf8();
        QDir().mkpath(QString::fromUtf8(data));
        const reader_core_paths paths{sizeof(reader_core_paths), data.constData(), data.constData(), data.constData(),
                                      data.constData()};
        Home::CoreSession session(core);
        std::string start_error;
        if (!session.Start(paths, start_error)) {
            std::printf("core %s did not start: %s\n", info.key, start_error.c_str());
            continue;
        }
        std::printf("== %s (%s)\n", info.name, info.key);
        for (const QString& file : files) {
            const QFileInfo fi(file);
            const bool folder_game = fi.fileName().compare(QStringLiteral("eboot.bin"), Qt::CaseInsensitive) == 0;
            if (!types.contains(fi.suffix().toLower().toStdString()) && !(folder_game && types.contains("bin"))) {
                continue;
            }
            handled.insert(file);
            const QByteArray utf8 = file.toUtf8();
            char id[64] = {}, title[256] = {};
            const bool core_found = core.api->identify(utf8.constData(), id, sizeof(id), title, sizeof(title)) == 0;
            Identify::Game game;
            const Identify::Result result = Identify::IdentifyFile(utf8.constData(), game);
            const bool ours = result == Identify::Result::Found && game.console == console;
            const char* tag = "    ";
            if (result == Identify::Result::Unknown) {
                ++unknown;
                tag = "UNKN";
            } else if (core_found && ours && game.id == id) {
                ++same;
                tag = "SAME";
            } else if (core_found || ours) {
                // A game of another console is not this core's to answer.
                if (!core_found && result == Identify::Result::Found && game.console != console) {
                    continue;
                }
                if (core_found && result == Identify::Result::Found && game.console != console) {
                    tag = "DIFF";
                    ++diff;
                } else if (!core_found) {
                    tag = "MORE";
                    ++extra;
                } else {
                    tag = "DIFF";
                    ++diff;
                }
            } else {
                continue; // neither calls it a game of this console
            }
            std::printf("%s %s: core %s [%s] | shared %s %s %s [%s]\n", tag, qPrintable(file),
                        core_found ? id : "-", core_found ? title : "", Name(result), game.console.c_str(),
                        game.id.c_str(), game.title.c_str());
            std::fflush(stdout);
        }
        session.Stop();
    }
    std::printf("same %d, different %d, only the shared reader %d, unknown to it %d\n", same, diff, extra, unknown);
    // What the shared reader says of files no core takes, for the claims on generic types.
    for (const QString& file : files) {
        if (handled.contains(file)) {
            continue;
        }
        Identify::Game game;
        if (Identify::IdentifyFile(file.toUtf8().constData(), game) == Identify::Result::Found) {
            std::printf("NOCORE %s: %s %s [%s]\n", qPrintable(file), game.console.c_str(), game.id.c_str(),
                        game.title.c_str());
        }
    }
    return 0;
}
