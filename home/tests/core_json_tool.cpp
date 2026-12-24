// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Prints a core's core.json, as the program writes it, for a core's zip (tools/core-zip.py):
//   core-json CORE_FILE
// The core is loaded, not started.

#include <cstdio>
#include <QCoreApplication>
#include <QFileInfo>
#include "core_json.h"
#include "core_library.h"
#include "cores/core_info.h"

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc != 2) {
        std::fprintf(stderr, "usage: %s CORE_FILE\n", argv[0]);
        return 2;
    }
    const QString path = QString::fromLocal8Bit(argv[1]);
    Home::Core core;
    QString error;
    if (!Home::LoadCore(path, core, error) || core.api == nullptr) {
        std::fprintf(stderr, "%s did not load: %s\n", argv[1], qPrintable(error));
        return 1;
    }
    const std::string id = Cores::CoreIdOfFile(QFileInfo(path).fileName().toStdString());
    std::printf("%s\n", Home::CoreJson(core, id).c_str());
    return 0;
}
