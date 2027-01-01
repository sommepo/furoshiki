// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Where a PC-98's BIOS is found and what becomes of the copy. The files are made up.
//   np2kai_bios_test FOLDER     (an empty folder to work in)

#include <cstdio>
#include <fstream>
#include <string>

#include "reader/core/bios_files.h"

namespace fs = std::filesystem;

namespace {
int failed = 0;

void Is(bool right, const char* what) {
    if (!right) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        ++failed;
    }
}

void Make(const fs::path& file, std::size_t size, char with) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << std::string(size, with);
}

char First(const fs::path& file) {
    return static_cast<char>(std::ifstream(file, std::ios::binary).get());
}
} // namespace

int main(int count, char** arguments) {
    if (count != 2) {
        return 2;
    }
    const fs::path root = fs::path(arguments[1]) / "bios test";
    fs::remove_all(root);
    const fs::path game = root / u8"Retro/PC98/ランス/PC98/Rance1 (Disk 1).d88", into = root / "system/np2kai";
    const fs::path bios = root / "Retro/BIOS/PC98/BIOS.ROM";
    Make(game, 100, 'g');

    Is(!ReaderPlaceBios(game, into), "no BIOS anywhere");
    Is(!fs::exists(into), "nothing is written when there is nothing to put there");
    Make(bios, 0x10000, 'x');
    Is(!ReaderPlaceBios(game, into), "a file of another size is not a BIOS");
    Make(bios, 0x18000, 'a');
    Make(bios.parent_path() / "2608_BD.WAV", 50, 'd');
    Make(bios.parent_path() / "itf.rom", 50, 'i');
    Is(ReaderPlaceBios(game, into) && First(into / "bios.rom") == 'a', "BIOS/PC98 above the game");
    Is(fs::exists(into / "2608_bd.wav"), "the drums");
    Is(!fs::exists(into / "itf.rom"), "no other file");
    Make(bios, 0x18000, 'b');
    Is(ReaderPlaceBios(game, into) && First(into / "bios.rom") == 'b', "another BIOS in its place");
    Make(game.parent_path() / "bios.rom", 0x18000, 'c');
    Is(ReaderPlaceBios(game, into) && First(into / "bios.rom") == 'c', "the game's own folder comes first");
    Is(!fs::exists(into / "2608_bd.wav"), "a file no longer found is taken away");
    fs::remove(game.parent_path() / "bios.rom");
    fs::remove_all(root / "Retro/BIOS");
    Is(!ReaderPlaceBios(game, into) && !fs::exists(into / "bios.rom"), "the BIOS taken away");
    Make(root / "Retro/bios/PC-98/bios.rom", 0x18000, 'e');
    Is(ReaderPlaceBios(game, into) && First(into / "bios.rom") == 'e', "the folder's other spelling");
    fs::remove_all(root / "Retro/bios");
    ReaderPlaceBios(game, into);
    Make(into / "bios.rom", 0x18000, 'u');
    Is(ReaderPlaceBios(game, into) && First(into / "bios.rom") == 'u', "a BIOS the user put in the core's folder stays");
    Make(bios, 0x18000, 'a');
    Is(ReaderPlaceBios(game, into) && First(into / "bios.rom") == 'u', "and is used before another");
    fs::remove_all(root);
    if (failed == 0) {
        std::puts("the BIOS is found, replaced and taken away");
    }
    return failed != 0;
}
