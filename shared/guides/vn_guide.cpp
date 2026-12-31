// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "vn_guide.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <nlohmann/json.hpp>

namespace VnGuide {

using nlohmann::json;

namespace {

json Parsed(std::string_view text) {
    return json::parse(text, nullptr, false);
}

std::string Text(const json& object, const char* name) {
    if (!object.is_object()) {
        return {};
    }
    const auto at = object.find(name);
    return at != object.end() && at->is_string() ? at->get<std::string>() : std::string();
}

std::string_view Trimmed(std::string_view text) {
    constexpr std::string_view space = " \t\r\n";
    const size_t first = text.find_first_not_of(space);
    return first == std::string_view::npos ? std::string_view() : text.substr(first, text.find_last_not_of(space) - first + 1);
}

/// The lines of `text` on one line. A place set as a heading ("--- Coast ---") loses its dashes.
std::string OneLine(std::string_view text) {
    std::string out;
    while (!text.empty()) {
        const size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = Trimmed(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
        if (line.size() > 6 && line.starts_with("---") && line.ends_with("---")) {
            line = Trimmed(line.substr(3, line.size() - 6));
        }
        if (!line.empty()) {
            out += (out.empty() ? "" : " · ") + std::string(line);
        }
    }
    return out;
}

/// The place's object, with its "routes": an empty one for anything else.
json PlaceOf(std::string_view text) {
    json place = Parsed(text);
    if (!place.is_object()) {
        place = json::object();
    }
    if (!place.contains("routes") || !place["routes"].is_object()) {
        place["routes"] = json::object();
    }
    return place;
}

/// Words cut inside a character would not be written: they are replaced.
std::string Written(const json& place) {
    return place.dump(-1, ' ', false, json::error_handler_t::replace);
}

} // namespace

std::string SlugOf(std::string_view list, std::string_view vndb) {
    const json all = Parsed(list);
    return vndb.empty() || !all.is_object() ? std::string() : Text(all.value("guides", json::object()), std::string(vndb).c_str());
}

std::string Escaped(std::string_view name) {
    if (name.empty() || name.front() == '.' || name.find_first_of("/\\") != std::string_view::npos) {
        return {};
    }
    std::string out;
    for (const char c : name) {
        const auto byte = static_cast<unsigned char>(c);
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.') {
            out += c;
        } else {
            constexpr std::string_view digits = "0123456789ABCDEF";
            out += '%';
            out += digits[byte >> 4];
            out += digits[byte & 15];
        }
    }
    return out;
}

std::string GuidePath(std::string_view slug) {
    const std::string folder = Escaped(slug);
    return folder.empty() ? std::string() : folder + "/guide.json";
}

std::string RoutePath(std::string_view slug, std::string_view route) {
    const std::string folder = Escaped(slug), file = Escaped(route);
    return folder.empty() || file.empty() ? std::string() : folder + "/route_" + file + ".json";
}

std::optional<Guide> ReadGuide(std::string_view text) {
    const json read = Parsed(text);
    if (!read.is_object() || !read.contains("routes") || !read["routes"].is_array() || read["routes"].empty()) {
        return std::nullopt;
    }
    Guide guide{Text(read, "title"), Text(read.value("guide_target", json()), "label"), {}};
    std::map<std::string, std::string> titles;
    for (const json& each : read["routes"]) {
        const Route route{Text(each, "id"), Text(each, "title"), {}};
        const auto reviewed = each.is_object() ? each.find("reviewed") : each.end();
        if (Escaped(route.id).empty() || reviewed == each.end() || *reviewed != json(true)) {
            return std::nullopt;
        }
        titles[route.id] = route.title.empty() ? route.id : route.title;
        guide.routes.push_back({route.id, titles[route.id], {}});
    }
    for (size_t i = 0; i < guide.routes.size(); ++i) {
        const json first = read["routes"][i].value("prerequisites", json());
        for (const json& id : first.is_array() ? first : json::array()) {
            if (id.is_string()) {
                const auto known = titles.find(id.get<std::string>());
                guide.routes[i].after += (guide.routes[i].after.empty() ? "" : "、") + (known != titles.end() ? known->second : id.get<std::string>());
            }
        }
    }
    return guide;
}

std::vector<Step> ReadRoute(std::string_view text) {
    std::vector<Step> steps;
    const json read = Parsed(text);
    if (!read.is_array()) {
        return steps;
    }
    for (const json& each : read) {
        Step step{OneLine(Text(each, "simpleJp")), OneLine(Text(each, "enGuide"))};
        if (step.text.empty()) {
            continue;
        }
        // A choice on the way to a bad ending, after which a save is loaded.
        if (const std::string ending = OneLine(Text(each, "badEndPath")); !ending.empty()) {
            step.note += (step.note.empty() ? "" : " · ") + ("→ " + ending);
        }
        steps.push_back(std::move(step));
    }
    return steps;
}

std::string RouteIn(std::string_view place, const Guide& guide) {
    const std::string kept = Text(Parsed(place), "route");
    const auto is = [&](const Route& route) { return route.id == kept; };
    return std::any_of(guide.routes.begin(), guide.routes.end(), is) ? kept : guide.routes.empty() ? std::string() : guide.routes.front().id;
}

std::string WithRoute(std::string_view text, std::string_view route) {
    json place = PlaceOf(text);
    place["route"] = std::string(route);
    return Written(place);
}

int DoneIn(std::string_view text, std::string_view route, const std::vector<Step>& steps) {
    const json place = PlaceOf(text);
    const auto kept = place["routes"].find(std::string(route));
    const int size = static_cast<int>(steps.size());
    if (kept == place["routes"].end() || !kept->is_object()) {
        return 0;
    }
    const auto number = kept->find("done");
    const int done = number != kept->end() && number->is_number_integer() ? std::clamp(number->get<int>(), 0, size) : 0;
    const std::string next = Text(*kept, "next");
    if (next.empty()) {
        // All were done, or the place is an old one. Steps added at the end are still to do.
        return done;
    }
    if (done < size && steps[static_cast<size_t>(done)].text == next) {
        return done;
    }
    int found = done;
    for (int i = 0, nearest = size + 1; i < size; ++i) {
        if (steps[static_cast<size_t>(i)].text == next && std::abs(i - done) < nearest) {
            nearest = std::abs(i - done);
            found = i;
        }
    }
    return found;
}

std::string WithDone(std::string_view text, std::string_view route, const std::vector<Step>& steps, int done) {
    json place = PlaceOf(text);
    const int now = std::clamp(done, 0, static_cast<int>(steps.size()));
    place["route"] = std::string(route);
    place["routes"][std::string(route)] = {
        {"done", now}, {"next", now < static_cast<int>(steps.size()) ? steps[static_cast<size_t>(now)].text : std::string()}};
    return Written(place);
}

} // namespace VnGuide
