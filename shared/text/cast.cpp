// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "text/cast.h"

#include <algorithm>
#include <set>
#include <nlohmann/json.hpp>
#include "text/unicode.h"

namespace Cast {

namespace {

using Json = nlohmann::json;

std::string StringOf(const Json& object, const char* key) {
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

/// A name without its spaces and without the brackets a game puts around a speaker.
std::string Plain(std::string_view name) {
    static const std::u32string left_out = U" \t\r\n\u3000・=＝【】「」『』〈〉《》[]［］";
    std::string out;
    for (std::size_t at = 0; at < name.size();) {
        const char32_t c = Text::Next(name, at);
        if (left_out.find(c) == std::u32string::npos) {
            Text::Append(out, Text::Lower(c));
        }
    }
    return out;
}

/// Whether nothing of a name can be read: ？？？, ・・・, ――.
bool IsHidden(const std::string& plain) {
    static const std::u32string marks = U"?？…‥・●○◯■□＊*×✕-－ー―─_＿!！.．。";
    for (std::size_t at = 0; at < plain.size();) {
        if (marks.find(Text::Next(plain, at)) == std::u32string::npos) {
            return false;
        }
    }
    return true;
}

} // namespace

bool Book::ReadCast(std::string_view json) {
    actors.clear();
    voices.clear();
    const Json root = Json::parse(json, nullptr, false);
    if (!root.is_object() || !root.contains("actors") || !root["actors"].is_object() || !root.contains("titles") ||
        !root["titles"].is_object()) {
        return false;
    }
    for (const auto& [id, name] : root["actors"].items()) {
        if (name.is_string()) {
            actors.emplace(id, name.get<std::string>());
        }
    }
    for (const auto& [title, cast] : root["titles"].items()) {
        if (!cast.is_object()) {
            continue;
        }
        for (const auto& [person, actor] : cast.items()) {
            if (actor.is_string() && actors.contains(actor.get<std::string>())) {
                voices[title].emplace(person, actor.get<std::string>());
            }
        }
    }
    return !voices.empty();
}

void Book::ReadNames(const std::string& title, std::string_view json) {
    const Json root = Json::parse(json, nullptr, false);
    std::vector<Person>& out = people[title];
    out.clear();
    if (!root.is_object() || !root.contains("entries") || !root["entries"].is_array()) {
        return;
    }
    for (const Json& entry : root["entries"]) {
        if (!entry.is_object() || StringOf(entry, "kind") != "person") {
            continue;
        }
        Person person{StringOf(entry, "id"), StringOf(entry, "name"), StringOf(entry, "family"), StringOf(entry, "given"), {}, false};
        if (person.id.empty() || person.name.empty()) {
            continue;
        }
        if (const auto spoiler = entry.find("spoiler"); spoiler != entry.end() && spoiler->is_number()) {
            person.spoiler = spoiler->get<double>() > 0;
        }
        if (const auto aliases = entry.find("aliases"); aliases != entry.end() && aliases->is_array()) {
            for (const Json& alias : *aliases) {
                if (alias.is_object()) {
                    person.aliases.push_back(StringOf(alias, "text"));
                }
            }
        }
        out.push_back(std::move(person));
    }
}

std::vector<std::string> Book::SharingVoices(const std::string& title) const {
    std::vector<std::string> out;
    const auto own = voices.find(title);
    if (own == voices.end()) {
        return out;
    }
    std::set<std::string> here;
    for (const auto& [person, actor] : own->second) {
        here.insert(actor);
    }
    for (const auto& [other, cast] : voices) {
        if (other != title && std::any_of(cast.begin(), cast.end(), [&](const auto& one) { return here.contains(one.second); })) {
            out.push_back(other);
        }
    }
    return out;
}

bool Book::HasVoice(const std::string& title, const std::string& id) const {
    const auto cast = voices.find(title);
    return cast != voices.end() && cast->second.contains(id);
}

std::optional<Book::Found> Book::PersonOf(const std::string& title, std::string_view speaker) const {
    const auto cast = people.find(title);
    const std::string wanted = Plain(speaker);
    if (cast == people.end() || wanted.empty() || IsHidden(wanted)) {
        return std::nullopt;
    }
    // The clearest way of writing somebody first. Where two people share it, it names neither.
    const auto one = [&](auto&& written_so) -> std::pair<int, const Person*> {
        const Person* found = nullptr;
        int count = 0;
        for (const Person& person : cast->second) {
            if (written_so(person)) {
                found = &person;
                ++count;
            }
        }
        return {count, found};
    };
    const auto is = [&wanted](const std::string& name) { return !name.empty() && Plain(name) == wanted; };
    std::pair<int, const Person*> found = one([&](const Person& p) { return is(p.name); });
    bool by_alias = false;
    if (found.first == 0) {
        found = one([&](const Person& p) { return is(p.family) || is(p.given); });
    }
    if (found.first == 0) {
        by_alias = true;
        found = one([&](const Person& p) { return std::any_of(p.aliases.begin(), p.aliases.end(), is); });
    }
    if (found.first != 1 || found.second->spoiler) {
        return std::nullopt;
    }
    return Found{found.second, by_alias};
}

bool Book::OnlyVoice(const std::string& title, const std::string& id) const {
    const auto cast = voices.find(title);
    if (cast == voices.end()) {
        return false;
    }
    const auto spoken = cast->second.find(id);
    return spoken != cast->second.end() && std::count_if(cast->second.begin(), cast->second.end(), [&](const auto& one) {
                                               return one.second == spoken->second;
                                           }) == 1;
}

std::optional<Voice> Book::Answer(const std::string& title, const Person& person, const std::vector<Met>& met) const {
    const auto cast = voices.find(title);
    if (cast == voices.end()) {
        return std::nullopt;
    }
    const auto spoken = cast->second.find(person.id);
    // Two people of the game with one voice: the answer would tell who a masked person is, or
    // that two of them are one (voices_told in tools/titles.py has the same rule).
    if (spoken == cast->second.end() || !OnlyVoice(title, person.id)) {
        return std::nullopt;
    }
    const std::string own_name = Plain(person.name);
    struct Candidate {
        Heard heard;
        std::int64_t lines{};
        std::int64_t last{};
    };
    std::map<std::string, Candidate> by_title;
    for (const Met& one : met) {
        const auto other = voices.find(one.title);
        if (one.title == title || other == voices.end()) {
            continue;
        }
        const std::optional<Found> who = PersonOf(one.title, one.speaker);
        if (!who || who->person->id == person.id || Plain(who->person->name) == own_name) {
            continue;
        }
        const auto voice = other->second.find(who->person->id);
        if (voice == other->second.end() || voice->second != spoken->second || !OnlyVoice(one.title, who->person->id)) {
            continue;
        }
        // The one of that title who was read most.
        const auto kept = by_title.find(one.title);
        if (kept == by_title.end() || one.lines > kept->second.lines) {
            by_title[one.title] = Candidate{Heard{one.title, one.speaker, who->person->id}, one.lines, one.last};
        }
    }
    if (by_title.empty()) {
        return std::nullopt;
    }
    std::vector<Candidate> found;
    for (auto& [key, candidate] : by_title) {
        found.push_back(std::move(candidate));
    }
    std::stable_sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) { return a.last > b.last; });
    Voice voice{actors.at(spoken->second), person.id, false, {}};
    for (Candidate& candidate : found) {
        // One character of two games (a sequel and its original) is one answer: the game read last.
        const bool again = std::any_of(voice.heard.begin(), voice.heard.end(), [&](const Heard& had) {
            return had.id == candidate.heard.id || Plain(had.speaker) == Plain(candidate.heard.speaker);
        });
        if (!again && voice.heard.size() < MostHeard) {
            voice.heard.push_back(std::move(candidate.heard));
        }
    }
    return voice;
}

std::optional<Voice> Book::VoiceOf(const std::string& title, std::string_view speaker, const std::vector<Met>& met) const {
    const std::optional<Found> who = PersonOf(title, speaker);
    if (!who) {
        return std::nullopt;
    }
    std::optional<Voice> voice = Answer(title, *who->person, met);
    if (voice) {
        voice->by_alias = who->by_alias;
    }
    return voice;
}

std::optional<Voice> Book::VoiceOfPerson(const std::string& title, const std::string& id, const std::vector<Met>& met) const {
    const auto cast = people.find(title);
    if (cast == people.end()) {
        return std::nullopt;
    }
    const auto person = std::find_if(cast->second.begin(), cast->second.end(), [&](const Person& p) { return p.id == id; });
    return person == cast->second.end() || person->spoiler ? std::nullopt : Answer(title, *person, met);
}

} // namespace Cast
