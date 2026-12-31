// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "library/console_rules.h"

#include <regex>
#include <utility>
#include <vector>
#include "text/unicode.h"

namespace Library {

std::string ConsoleOfId(std::string_view id) {
    static const std::vector<std::pair<std::string, std::regex>> rules = [] {
        const auto rule = [](const char* console, const char* pattern) {
            return std::pair<std::string, std::regex>(console, std::regex(pattern, std::regex::icase | std::regex::optimize));
        };
        return std::vector<std::pair<std::string, std::regex>>{
            rule("psp", "(?:ULJ|NPJ|UCJ|ULA).*"),
            rule("psvita", "PCS.*"),
            rule("3ds", "0004[0-9A-F]{12}"),
            rule("switch", "[0-9A-F]{16}"),
            // Sony's own Japanese discs: SCPS-10, 18, 45 and 91 are the PlayStation's, SCPS-15 to
            // 17, 19 and 5 to 7 the PlayStation 2's.
            rule("ps2", "(?:SLPS-?[27]|SLPM-?[5-7]|SCPS-?(?:1[5-79]|[5-7])).*"),
            rule("ps1", "(?:SLPS-?[0189]|SLPM-?8|SCPS-?(?:10|18|45|91)).*"),
            // T-…, HDR-…, MK-…, and Sega's own seven figures (610-7179 as 6107179).
            rule("dc", "(?:T-?[0-9]|HDR-|MK-).*|[0-9]{7}"),
            // A cartridge's game code: four letters or figures (AWIJ).
            rule("nds", "[A-Z0-9]{4}"),
        };
    }();
    for (const auto& [console, pattern] : rules) {
        if (std::regex_match(id.begin(), id.end(), pattern)) {
            return console;
        }
    }
    return {};
}

ListedGame PlaceOfGame(std::string_view id, const std::vector<ListedGame>& listed) {
    const std::string wanted = Text::Lower(id);
    for (const ListedGame& game : listed) {
        if (!game.console.empty() && game.id.size() == id.size() && Text::Lower(game.id) == wanted) {
            return game;
        }
    }
    return {ConsoleOfId(id), std::string(id)};
}

std::string ConsoleName(std::string_view console) {
    static constexpr std::pair<std::string_view, std::string_view> names[] = {
        {"psp", "PlayStation Portable"}, {"psvita", "PlayStation Vita"}, {"vita", "PlayStation Vita"},
        {"ps1", "PlayStation"},          {"ps2", "PlayStation 2"},       {"dc", "Dreamcast"},
        {"3ds", "Nintendo 3DS"},         {"nds", "Nintendo DS"},         {"switch", "Nintendo Switch"},
        {"system4", "AliceSoft System 4"}, {"bgi", "BGI / Ethornell"},   {"lucifen", "Lucifen"},
        {"kirikiri", "KiriKiri"},        {"nscripter", "NScripter"},      {"catsystem2", "CatSystem2"},
        {"siglus", "Siglus"},             {"pc98", "NEC PC-98"},
    };
    for (const auto& [key, name] : names) {
        if (key == console) {
            return std::string(name);
        }
    }
    return {};
}

bool TakesCrt(std::string_view console) {
    return console != "3ds" && console != "nds" && console != "psvita";
}

} // namespace Library
