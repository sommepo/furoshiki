// SPDX-FileCopyrightText: Furoshiki contributors (from the reader forks' desktop/tests/console.cpp)
// SPDX-License-Identifier: GPL-2.0-or-later

// What is each console's own, in the program that plays them all: how its games' IDs are
// written, which files of its scripts folder are game scripts, what each of those scripts says
// of itself, and the page a card's {url} leads to. Part of reader_desktop_tests.
//
// A console's rules are in its core's console.h, which the core hands the program when its game
// starts (Home::ApplyConsole). Here each console.h is read in a namespace of its own, and its
// values are put where the running core's would be, one console after another.

#include <algorithm>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <QDir>
#include <QFile>
#include <QStringList>
#include "reader/desktop/anki.h"
#include "reader/desktop/catalog.h"
#include "reader/desktop/settings.h"
#include "reader/desktop/tests/test_util.h"

namespace Dreamcast {
#include "../../../flycast/reader/core/console.h"
}
namespace PlayStation {
#include "../../../station/reader/core/console.h"
}
namespace PlayStation2 {
#include "../../../pcsx2/reader/core/console.h"
}
namespace Portable {
#include "../../../ppsspp/reader/core/console.h"
}
namespace ThreeDS {
#include "../../../azahar/src/reader/core/console.h"
}
namespace Vita {
#include "../../../vita3k/reader/core/console.h"
}
namespace DS {
#include "../../../melonds/reader/core/console.h"
}
#ifdef READER_TEST_SWITCH
namespace Switch {
#include "../../../eden/src/reader/core/console.h"
}
#endif

using namespace ReaderApp;

namespace {

struct Address {
    const char* id;
    const char* page; ///< empty: no page
};

struct Console {
    const char* name;
    // From the console's console.h.
    const char* id_pattern;
    bool id_upper;
    const char* page;
    bool page_upper;
    bool page_without_hyphens;
    /// Its scripts folder, from the repository's top.
    const char* scripts;
    std::vector<const char*> scripts_named;  ///< file names that are a game's script
    std::vector<const char*> other_files;    ///< file names that are not
    std::vector<Address> addresses;          ///< a card's {url} for an ID
    /// Scripts that every tree has, the published one too.
    std::vector<const char*> always_there;
};

#define CONSOLE_H(space)                                                                          \
    space::Reader::ConsoleTraits::GameIdPattern, space::Reader::ConsoleTraits::GameIdUpper,       \
        space::Reader::ConsoleTraits::GamePage, space::Reader::ConsoleTraits::GamePageUpper,      \
        space::Reader::ConsoleTraits::GamePageWithoutHyphens

const std::vector<Console>& Consoles() {
    static const std::vector<Console> consoles{
        {"Dreamcast",
         CONSOLE_H(Dreamcast),
         "flycast/reader/profiles",
         {"HDR-0164.lua", "T-1214M.lua", "MK-51058.lua"},
         {"HDR-0164.table.bin", "notes.lua", "README.lua", "0100d7f00fb1a000.lua"},
         {{"T-99002", "https://sega.jp/history/hard/dreamcast/software.html#T-99002"},
          {" hdr-0164 ", "https://sega.jp/history/hard/dreamcast/software.html#HDR-0164"}},
         {}},
        {"PlayStation",
         CONSOLE_H(PlayStation),
         "station/reader/profiles",
         {"SLPS-01794.lua", "SCPS-10001.lua"},
         {"SLPS-01645.charset", "notes.lua", "README.lua", "HDR-0164.lua", "0100d7f00fb1a000.lua"},
         {{"SLPS-69002", "https://www.jp.playstation.com/software/title/slps69002.html"},
          {" slps-01794 ", "https://www.jp.playstation.com/software/title/slps01794.html"}},
         {}},
        {"PlayStation 2",
         CONSOLE_H(PlayStation2),
         "pcsx2/reader/profiles",
         {"SLPM-66302.lua"},
         // A disc's serial as the console writes it: four letters, a hyphen, five digits.
         {"SLPM-66302.table.bin", "notes.lua", "0100d7f00fb1a000.lua", "SLPM66302.lua",
          "slpm-66302.lua"},
         {{"SLPM-66302", "https://www.jp.playstation.com/software/title/slpm66302.html"},
          {" slpm-66302 ", "https://www.jp.playstation.com/software/title/slpm66302.html"},
          {"SLPM66302", ""}},
         // サイレントヒル2, Ever17, Remember11, ドラゴンクエストV, ひぐらしのなく頃に祭, Never7,
         // アマガミ.
         {"SLPM-65051", "SLPM-65421", "SLPM-65550", "SLPM-65555", "SLPM-66913", "SLPS-25256",
          "SLPS-25918"}},
        {"PSP",
         CONSOLE_H(Portable),
         "ppsspp/assets/reader/profiles",
         {"ULJS00219.lua"},
         {"ULJS00219.table.bin", "notes.lua", "ULJS-00219.lua", "0100d7f00fb1a000.lua"},
         {},
         {}},
        {"3DS",
         CONSOLE_H(ThreeDS),
         "azahar/src/android/app/src/main/assets/reader/profiles",
         {"0100D7F00FB1A000.lua"},
         {"0100D7F00FB1A000.table.bin", "notes.lua", "0100d7f00fb1a000.lua"},
         // A 3DS game has no page that its title ID leads to.
         {{"0004000000088A00", ""}},
         {}},
        {"PS Vita",
         CONSOLE_H(Vita),
         "vita3k/reader/profiles",
         {"PCSG00123.lua"},
         {"PCSG00123.table.bin", "notes.lua", "0100d7f00fb1a000.lua"},
         {{"PCSG00123", ""}},
         {}},
        {"DS",
         CONSOLE_H(DS),
         "melonds/reader/profiles",
         {"AWIJ.lua"},
         {"AWIJ.table.bin", "notes.lua", "0100d7f00fb1a000.lua"},
         {{"AWIJ", ""}},
         {}},
#ifdef READER_TEST_SWITCH
        {"Switch",
         CONSOLE_H(Switch),
         "eden/src/android/app/src/main/assets/reader/profiles",
         {"0100D7F00FB1A000.lua"},
         {"0100D7F00FB1A000.table.bin", "notes.lua", "0100d7f00fb1a000.lua"},
         {{"0100D7F00FB1A000", "https://ec.nintendo.com/apps/0100d7f00fb1a000/JP"},
          {" 0100d7f00fb1a000 ", "https://ec.nintendo.com/apps/0100d7f00fb1a000/JP"}},
         {}},
#endif
    };
    return consoles;
}

/// The console's rules where the running core's are, until it goes.
struct Running {
    explicit Running(const Console& console) {
        namespace Traits = Reader::ConsoleTraits;
        Traits::GameIdPattern = console.id_pattern;
        Traits::GameIdUpper = console.id_upper;
        Traits::GamePage = console.page;
        Traits::GamePageUpper = console.page_upper;
        Traits::GamePageWithoutHyphens = console.page_without_hyphens;
    }
    ~Running() {
        namespace Traits = Reader::ConsoleTraits;
        Traits::GameIdPattern = pattern;
        Traits::GameIdUpper = upper;
        Traits::GamePage = page;
        Traits::GamePageUpper = page_upper;
        Traits::GamePageWithoutHyphens = page_without_hyphens;
    }
    Running(const Running&) = delete;
    Running& operator=(const Running&) = delete;

    const char* pattern = Reader::ConsoleTraits::GameIdPattern;
    bool upper = Reader::ConsoleTraits::GameIdUpper;
    const char* page = Reader::ConsoleTraits::GamePage;
    bool page_upper = Reader::ConsoleTraits::GamePageUpper;
    bool page_without_hyphens = Reader::ConsoleTraits::GamePageWithoutHyphens;
};

/// What a script's header says for `key` ("-- reader: <key> <words>"), in small letters; empty
/// when it has no such line. The header is the comment lines before the script's first code.
QString HeaderWord(const QString& header, const QString& key) {
    for (const QString& raw : header.split(u'\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) {
            continue;
        }
        if (!line.startsWith(QStringLiteral("--"))) {
            break;
        }
        const QString text = line.mid(2).trimmed();
        if (!text.startsWith(QStringLiteral("reader:"))) {
            continue;
        }
        const QString words = text.mid(7).trimmed();
        if (words.section(u' ', 0, 0) == key) {
            return words.section(u' ', 1).trimmed().toLower();
        }
    }
    return {};
}


} // namespace

TEST_CASE("Console: which files are a console's game scripts", "[reader][catalog][console]") {
    for (const Console& console : Consoles()) {
        DYNAMIC_SECTION(console.name) {
            const Running running{console};
            for (const char* name : console.scripts_named) {
                INFO(name);
                const QString file = QString::fromLatin1(name);
                CHECK(Catalog::TitleIdOf(file) == file.left(file.size() - 4));
            }
            for (const char* name : console.other_files) {
                INFO(name);
                CHECK_FALSE(Catalog::TitleIdOf(QString::fromLatin1(name)).has_value());
            }
        }
    }
}

TEST_CASE("Console: every game script says its game, what is read and for which version",
          "[reader][catalog][console]") {
    for (const Console& console : Consoles()) {
        DYNAMIC_SECTION(console.name) {
            const Running running{console};
            const QDir folder(QStringLiteral(READER_TEST_REPOSITORY "/") +
                              QString::fromLatin1(console.scripts));
            QStringList ids;
            for (const QString& name : folder.entryList(QDir::Files)) {
                const auto id = Catalog::TitleIdOf(name);
                if (!id) {
                    continue;
                }
                ids.append(*id);
                QFile file(folder.filePath(name));
                REQUIRE(file.open(QIODevice::ReadOnly));
                const QString header = QString::fromUtf8(file.read(4096));
                const ProfileInfo info = Catalog::Describe(*id, header, false);
                INFO(id->toStdString());
                CHECK(info.title != *id);
                CHECK_FALSE(info.title.trimmed().isEmpty());
                CHECK_FALSE(info.reads.trimmed().isEmpty());
                CHECK_FALSE(info.version.trimmed().isEmpty());
                // What a script says of itself is its header's alone: no test keeps a second
                // list of the games without voices or of the games played by presses, so a new
                // game is typed nowhere but in its own script. Each such line must say one of
                // the words the reader knows, because a word it does not know is dropped
                // without a sound.
                if (!info.audio.isEmpty()) {
                    CHECK(ReaderSettings::CardAudioOfValue(info.audio).has_value());
                }
                const QString touch = HeaderWord(header, QStringLiteral("touch"));
                if (!touch.isEmpty()) {
                    CHECK((touch == QStringLiteral("press") || touch == QStringLiteral("game")));
                    CHECK(info.touch == touch);
                }
            }
            // The folder is the console's and its scripts were found by the console's rule.
            CHECK_FALSE(ids.isEmpty());
            for (const char* id : console.always_there) {
                INFO(id);
                CHECK(ids.contains(QString::fromLatin1(id)));
            }
        }
    }
}

// Not run by default. SourceAddress::Of (shared/reader/desktop/anki.cpp) builds its pattern for
// a game's ID once for the whole process, from the console in use at its first call. Here the
// console changes while the program runs, so each later console's IDs are checked against the
// first one's pattern and get no page. Run it as "[url-per-console]"; it passes once Of follows
// the console as Catalog::TitleIdOf does.
TEST_CASE("Console: a card's {url} is the game's page as its console has it",
          "[.url-per-console][reader][anki][console]") {
    for (const Console& console : Consoles()) {
        DYNAMIC_SECTION(console.name) {
            const Running running{console};
            for (const Address& address : console.addresses) {
                INFO(address.id);
                CHECK(SourceAddress::Of(QString::fromLatin1(address.id)) ==
                      QString::fromLatin1(address.page));
            }
        }
    }
}
