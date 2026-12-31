// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "library/discs.h"

#include <algorithm>
#include <map>
#include "../../cores/install_discs.h"
#include "library/scan_rules.h"
#include "text/unicode.h"

namespace Library {

namespace {

bool IsSpace(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

bool IsDigit(char c) {
    return c >= '0' && c <= '9';
}

struct DiscMark {
    std::size_t begin = std::string_view::npos, end = 0; ///< The mark, with the space before it
    int number = 0;
};

/// The end of the names in brackets that say again which disc it is, from `at`: "(Disk C)" and
/// "(System Disk)" after "(Disk 3 of 9)", as floppy sets have them.
std::size_t AfterDiscNames(std::string_view text, std::size_t at) {
    for (;;) {
        std::size_t open = at;
        while (open < text.size() && IsSpace(text[open])) {
            ++open;
        }
        const std::size_t close = open < text.size() && text[open] == '(' ? text.find(')', open) : std::string_view::npos;
        if (close == std::string_view::npos) {
            return at;
        }
        const std::string name = Text::Lower(text.substr(open + 1, close - open - 1));
        const auto ends = [&](std::string_view word) {
            return name.size() >= word.size() && name.compare(name.size() - word.size(), word.size(), word) == 0;
        };
        const bool lettered = name.size() == 6 && (name.starts_with("disk ") || name.starts_with("disc "));
        if (!lettered && !ends(" disk") && !ends(" disc")) {
            return at;
        }
        at = close + 1;
    }
}

/// The mark at or after `from`: "(Disc 2)", "(disk 2)", "(CD2)", "(Disc 1 of 3)", "(Disk 3 of 9)(Disk C)",
/// and "(Disk C)" for the third disk.
DiscMark FindMark(std::string_view text, std::size_t from) {
    for (std::size_t open = text.find('(', from); open != std::string_view::npos; open = text.find('(', open + 1)) {
        std::size_t at = open + 1;
        const auto word = [&](std::string_view wanted) {
            if (Text::Lower(text.substr(at, wanted.size())) != wanted) {
                return false;
            }
            at += wanted.size();
            return true;
        };
        const auto spaces = [&] {
            const std::size_t start = at;
            while (at < text.size() && IsSpace(text[at])) {
                ++at;
            }
            return at > start;
        };
        const auto digits = [&] {
            const std::size_t start = at;
            while (at < text.size() && IsDigit(text[at])) {
                ++at;
            }
            return text.substr(start, at - start);
        };
        if (!word("disc") && !word("disk") && !word("cd")) {
            continue;
        }
        spaces();
        const std::string_view number = digits();
        if (number.empty()) {
            // A letter is a floppy's ("Disk"): a CD's "(Disc A)" is a name.
            const bool floppy = Text::Lower(text.substr(open + 1, 5)) == "disk ";
            const char letter = floppy && at + 1 < text.size() && text[at + 1] == ')' ? Text::Lower(text.substr(at, 1))[0] : ' ';
            if (letter < 'a' || letter > 'z') {
                continue;
            }
            DiscMark mark{open, at + 2, letter - 'a' + 1};
            while (mark.begin > from && IsSpace(text[mark.begin - 1])) {
                --mark.begin;
            }
            return mark;
        }
        if (const std::size_t kept = at; !(spaces() && word("of") && spaces() && !digits().empty())) {
            at = kept;
        }
        if (at >= text.size() || text[at] != ')') {
            continue;
        }
        DiscMark mark{open, AfterDiscNames(text, at + 1), 0};
        while (mark.begin > from && IsSpace(text[mark.begin - 1])) {
            --mark.begin;
        }
        // A number too long for a disc's is no number.
        if (number.size() <= 9) {
            for (const char c : number) {
                mark.number = mark.number * 10 + (c - '0');
            }
        }
        return mark;
    }
    return {};
}

std::string WithoutMarks(std::string_view text) {
    std::string out;
    std::size_t at = 0;
    for (DiscMark mark = FindMark(text, 0); mark.begin != std::string_view::npos; mark = FindMark(text, at)) {
        out += text.substr(at, mark.begin - at);
        at = mark.end;
    }
    return out += text.substr(at);
}

std::string_view FileName(std::string_view path) {
    return path.substr(path.rfind('/') + 1); // the whole path when it has no '/'
}

} // namespace

int DiscNumber(std::string_view name) {
    return FindMark(name, 0).number;
}

std::string FloppyLabel(std::string_view name, int position) {
    const int named = DiscNumber(name), number = named > 0 ? named : position;
    std::string label;
    for (std::size_t open = name.find('('); open != std::string_view::npos; open = name.find('(', open + 1)) {
        const std::size_t close = name.find(')', open);
        if (close == std::string_view::npos) {
            break;
        }
        const std::string_view text = name.substr(open + 1, close - open - 1);
        const std::string lower = Text::Lower(text);
        if (lower.size() == 6 && lower.starts_with("disk ") && lower[5] >= 'a' && lower[5] <= 'z') {
            label = std::string("Disk ") + static_cast<char>(lower[5] - 'a' + 'A');
        } else if (lower.size() > 5 && lower.ends_with(" disk")) {
            label = text;
        }
    }
    if (label.empty() && number >= 1 && number <= 26) {
        label = std::string("Disk ") + static_cast<char>('A' + number - 1);
    }
    return label.empty() ? "Disk " + std::to_string(number) : label + " (" + std::to_string(number) + ")";
}

std::string WithoutDisc(std::string_view title) {
    return Text::Trimmed(WithoutMarks(title));
}

std::string DiscGroupKey(std::string_view path) {
    const std::string_view name = FileName(path);
    return Text::Lower(std::string(path.substr(0, path.size() - name.size())) + WithoutMarks(name));
}

std::vector<std::vector<std::size_t>> JoinDiscs(const std::vector<FoundDisc>& found) {
    std::vector<std::vector<std::size_t>> games;
    std::map<std::pair<std::string, std::string>, std::size_t> place; // a game's position in `games`
    for (std::size_t i = 0; i < found.size(); ++i) {
        if (DiscNumber(FileName(found[i].path)) > 0) {
            const auto [at, added] = place.try_emplace({DiscGroupKey(found[i].path), found[i].record}, games.size());
            if (!added) {
                games[at->second].push_back(i);
                continue;
            }
        }
        games.push_back({i});
    }
    for (std::vector<std::size_t>& game : games) {
        std::stable_sort(game.begin(), game.end(), [&](std::size_t a, std::size_t b) {
            return DiscNumber(FileName(found[a].path)) < DiscNumber(FileName(found[b].path));
        });
    }
    return games;
}

std::vector<std::string> DiscsBeside(const std::string& path, const std::vector<std::string>& files) {
    if (DiscNumber(FileName(path)) == 0) {
        return {path};
    }
    const std::string key = DiscGroupKey(path), type = FileType(path);
    std::vector<std::string> discs;
    for (const std::string& file : files) {
        if (FileType(file) == type && DiscNumber(FileName(file)) > 0 && DiscGroupKey(file) == key) {
            discs.push_back(file);
        }
    }
    if (std::find(discs.begin(), discs.end(), path) == discs.end()) {
        discs.push_back(path);
    }
    std::stable_sort(discs.begin(), discs.end(), [](const std::string& a, const std::string& b) {
        return DiscNumber(FileName(a)) < DiscNumber(FileName(b));
    });
    return discs;
}

std::vector<std::string> DiscsForLaunch(const std::vector<LaunchDisc>& discs, const std::string& chosen,
                                        const std::string& remembered) {
    const auto of_chosen = std::find_if(discs.begin(), discs.end(), [&](const LaunchDisc& disc) { return disc.path == chosen; });
    const LaunchDisc first = of_chosen != discs.end() ? *of_chosen : LaunchDisc{chosen, {}, {}};
    const InstallDiscs::Pair* const pair = InstallDiscs::For(first.id);
    std::string boot;
    std::vector<std::string> out;
    for (const LaunchDisc& disc : discs) {
        if (pair != nullptr) {
            if (InstallDiscs::For(disc.id) != pair) {
                continue;
            }
            if (disc.id == pair->boot) {
                boot = disc.path;
            }
        } else if (!first.record.empty() && !disc.id.empty() && disc.record != first.record) {
            continue;
        }
        out.push_back(disc.path);
    }
    if (boot.empty()) {
        boot = std::find(out.begin(), out.end(), remembered) != out.end() ? remembered : chosen;
    }
    std::erase(out, boot);
    out.insert(out.begin(), boot);
    return out;
}

} // namespace Library
