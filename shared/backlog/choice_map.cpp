// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "backlog/choice_map.h"

#include <algorithm>
#include <array>
#include <map>
#include <unordered_map>
#include <utility>

namespace ChoiceMap {

namespace {

constexpr std::string_view WideSpace = "\xE3\x80\x80";

std::string_view Trimmed(std::string_view text) {
    const auto cut = [&text](std::string_view what) {
        bool any = false;
        while (text.starts_with(what)) {
            text.remove_prefix(what.size());
            any = true;
        }
        while (text.ends_with(what)) {
            text.remove_suffix(what.size());
            any = true;
        }
        return any;
    };
    while (cut(" ") || cut("\t") || cut("\r") || cut("\n") || cut(WideSpace)) {
    }
    return text;
}

/// Without the brackets round what somebody says.
std::string_view Said(std::string_view text) {
    constexpr std::array<std::pair<std::string_view, std::string_view>, 5> Pairs{{
        {"\xE3\x80\x8C", "\xE3\x80\x8D"}, // 「」
        {"\xE3\x80\x8E", "\xE3\x80\x8F"}, // 『』
        {"\xEF\xBC\x88", "\xEF\xBC\x89"}, // （）
        {"(", ")"},
        {"\"", "\""},
    }};
    text = Trimmed(text);
    for (const auto& [open, close] : Pairs) {
        if (text.size() >= open.size() + close.size() && text.starts_with(open) && text.ends_with(close)) {
            text.remove_prefix(open.size());
            text.remove_suffix(close.size());
            return Trimmed(text);
        }
    }
    return text;
}

/// A visit once it is known which choice it is of.
struct Placed {
    Visit visit;
    int node{};
    int parent{-1}; ///< The visit it followed
};

struct Edge {
    int from{}, answer{}, to{};
    bool now{};
};

/// Whether `to` is reached from `from` along `edges`.
bool Reaches(const std::vector<std::vector<int>>& next, int from, int to) {
    std::vector<char> seen(next.size());
    std::vector<int> open{from};
    while (!open.empty()) {
        const int at = open.back();
        open.pop_back();
        if (at == to) {
            return true;
        }
        if (std::exchange(seen[at], 1) != 0) {
            continue;
        }
        open.insert(open.end(), next[at].begin(), next[at].end());
    }
    return false;
}

/// Every stop above those its lines lead to, the first way that was taken before the later ones.
std::vector<int> Order(const std::vector<std::vector<int>>& next) {
    std::vector<int> out;
    std::vector<char> seen(next.size());
    for (int root = static_cast<int>(next.size()) - 1; root >= 0; --root) {
        if (seen[root] != 0) {
            continue;
        }
        seen[root] = 1;
        std::vector<std::pair<int, std::size_t>> path{{root, next[root].size()}};
        while (!path.empty()) {
            auto& [at, left] = path.back();
            if (left == 0) {
                out.push_back(at);
                path.pop_back();
                continue;
            }
            const int to = next[at][--left];
            if (std::exchange(seen[to], 1) == 0) {
                path.emplace_back(to, next[to].size());
            }
        }
    }
    std::reverse(out.begin(), out.end());
    return out;
}

} // namespace

std::vector<std::string> Answers(std::string_view text) {
    std::vector<std::string> out;
    std::size_t from = 0;
    while (from <= text.size()) {
        const std::size_t end = std::min(text.find('\n', from), text.size());
        out.emplace_back(Trimmed(text.substr(from, end - from)));
        from = end + 1;
    }
    while (!out.empty() && out.back().empty()) {
        out.pop_back();
    }
    return out;
}

bool Grew(const std::vector<std::string>& before, const std::vector<std::string>& after) {
    if (before.size() > after.size()) {
        return false;
    }
    for (std::size_t i = 0; i < before.size(); ++i) {
        if (!after[i].starts_with(before[i])) {
            return false;
        }
    }
    return true;
}

int AnswerFromNext(const std::vector<std::string>& answers, std::string_view next) {
    const std::string_view said = Said(next);
    if (said.empty()) {
        return -1;
    }
    int found = -1;
    for (std::size_t i = 0; i < answers.size(); ++i) {
        if (Said(answers[i]) == said) {
            if (found >= 0) {
                return -1;
            }
            found = static_cast<int>(i);
        }
    }
    return found;
}

int AnswerLeft(const std::vector<std::string>& answers, const std::vector<std::string>& now) {
    if (answers.size() < 2 || now.size() != 1 || std::count(answers.begin(), answers.end(), now[0]) != 1) {
        return -1;
    }
    return static_cast<int>(std::find(answers.begin(), answers.end(), now[0]) - answers.begin());
}

Map Draw(const std::vector<Visit>& visits) {
    // Which choice each visit is of. The stops are numbered as they were first met.
    std::vector<Placed> placed;
    std::vector<Stop> stops;
    std::vector<std::vector<std::string>> texts; // each stop's answers
    std::vector<std::string> sources;
    std::unordered_map<std::int64_t, int> by_id; // a visit's place in `placed`
    std::map<std::string, int> by_key;
    const auto at = [&by_id](std::int64_t id) {
        const auto found = by_id.find(id);
        return found == by_id.end() ? -1 : found->second;
    };
    const auto key_of = [](const Visit& v) {
        std::string key = v.source;
        for (const std::string& answer : v.answers) {
            key += '\n' + answer;
        }
        return key + '\0' + v.speaker + '\0' + v.before;
    };
    for (const Visit& visit : visits) {
        if (visit.answers.empty()) {
            continue;
        }
        const int last = static_cast<int>(placed.size()) - 1;
        const int origin = at(visit.origin);
        // The same list, met while its answers were still coming up.
        if (visit.came == Came::On && last >= 0 && placed[last].visit.given < 0 && placed[last].visit.before_line == visit.before_line &&
            placed[last].visit.answers != visit.answers &&
            (Grew(placed[last].visit.answers, visit.answers) || Grew(visit.answers, placed[last].visit.answers))) {
            Placed& kept = placed[last];
            by_id[visit.id] = last;
            if (Grew(kept.visit.answers, visit.answers)) {
                kept.visit.answers = visit.answers;
                kept.visit.source = visit.source;
                if (std::count_if(placed.begin(), placed.end(), [&kept](const Placed& p) { return p.node == kept.node; }) == 1) {
                    const auto known = by_key.try_emplace(key_of(kept.visit), kept.node);
                    if (known.second) {
                        texts[kept.node] = visit.answers;
                        sources[kept.node] = visit.source;
                    } else {
                        // It has become a choice that is on the map already. Its own stop was the last one made.
                        if (kept.node == static_cast<int>(stops.size()) - 1) {
                            stops.pop_back();
                            texts.pop_back();
                            sources.pop_back();
                            std::erase_if(by_key, [&kept](const auto& entry) { return entry.second == kept.node; });
                        }
                        kept.node = known.first->second;
                    }
                }
            }
            kept.visit.id = visit.id;
            kept.visit.given = visit.given;
            kept.visit.state = visit.state.empty() ? kept.visit.state : visit.state;
            continue;
        }
        int node = -1;
        if (visit.came == Came::Back && origin >= 0 && texts[placed[origin].node] == visit.answers) {
            node = placed[origin].node;
        } else if (visit.before.empty()) {
            // Nothing was read before it, as after a state made while it was asked: the newest with its answers.
            for (int i = static_cast<int>(stops.size()) - 1; i >= 0 && node < 0; --i) {
                node = sources[i] == visit.source && texts[i] == visit.answers ? i : -1;
            }
        }
        const std::string key = key_of(visit);
        if (node < 0) {
            const auto found = by_key.find(key);
            node = found == by_key.end() ? -1 : found->second;
        }
        if (node < 0 && !visit.before.empty()) {
            // The other way round: first met from such a state, and now with the line before it.
            for (int i = static_cast<int>(stops.size()) - 1; i >= 0 && node < 0; --i) {
                node = stops[i].before.empty() && sources[i] == visit.source && texts[i] == visit.answers ? i : -1;
            }
            if (node >= 0) {
                stops[node].speaker = visit.speaker;
                stops[node].before = visit.before;
                by_key.emplace(key, node);
            }
        }
        const bool is_new = node < 0;
        if (is_new) {
            node = static_cast<int>(stops.size());
            by_key.emplace(key, node);
            Stop stop;
            stop.visit = visit.id;
            stop.speaker = visit.speaker;
            stop.before = visit.before;
            stops.push_back(std::move(stop));
            texts.push_back(visit.answers);
            sources.push_back(visit.source);
        }
        // Asked again before it was answered (a menu opened and closed, a state loaded): one visit.
        const int same = visit.came == Came::Loaded || visit.came == Came::Started ? last : origin;
        if (same >= 0 && placed[same].node == node && placed[same].visit.given < 0 && same == last) {
            Placed& kept = placed[same];
            by_id[visit.id] = same;
            kept.visit.id = visit.id;
            kept.visit.given = visit.given;
            kept.visit.state = visit.state.empty() ? kept.visit.state : visit.state;
            continue;
        }
        int parent = -1;
        switch (visit.came) {
        case Came::On:
            // Where the line of the choice before is gone from the backlog, the one before that is taken.
            parent = visit.origin == 0 ? -1 : origin >= 0 ? origin : last;
            break;
        case Came::Started:
            // On from where the player stopped, unless this choice was met before: then an older save
            // was loaded, or the story was begun again.
            parent = is_new ? origin : -1;
            break;
        case Came::Loaded:
            break;
        case Came::Back:
            parent = origin >= 0 ? placed[origin].parent : -1;
            break;
        }
        if (parent >= 0 && placed[parent].node == node && placed[parent].visit.given < 0) {
            parent = placed[parent].parent;
        }
        by_id[visit.id] = static_cast<int>(placed.size());
        placed.push_back({visit, node, parent});
    }
    Map map;
    if (placed.empty()) {
        return map;
    }
    for (std::size_t i = 0; i < stops.size(); ++i) {
        for (const std::string& text : texts[i]) {
            stops[i].answers.push_back({text});
        }
    }
    // The answers given, and the lines. One that would lead back up is noted at its answer instead.
    const auto given_of = [&](const Placed& p) {
        return p.visit.given >= 0 && p.visit.given < static_cast<int>(stops[p.node].answers.size()) ? p.visit.given : -1;
    };
    std::vector<Edge> edges;
    std::vector<std::vector<int>> next(stops.size());
    for (const Placed& p : placed) {
        Stop& stop = stops[p.node];
        stop.visit = p.visit.id;
        if (!p.visit.state.empty()) {
            stop.state = p.visit.state;
            stop.state_visit = p.visit.id;
        }
        if (const int given = given_of(p); given >= 0) {
            stop.answers[given].given = true;
        }
        if (p.parent < 0) {
            continue;
        }
        const Placed& from = placed[p.parent];
        const int answer = given_of(from);
        const auto known = std::find_if(edges.begin(), edges.end(), [&](const Edge& e) {
            return e.from == from.node && e.answer == answer && e.to == p.node;
        });
        if (known != edges.end()) {
            continue;
        }
        if (Reaches(next, p.node, from.node)) {
            if (answer >= 0) {
                stops[from.node].answers[answer].returns = p.node;
            }
            continue;
        }
        edges.push_back({from.node, answer, p.node});
        next[from.node].push_back(p.node);
    }
    // The way to where the player is.
    stops[placed.back().node].here = true;
    for (int i = static_cast<int>(placed.size()) - 1; i >= 0; i = placed[i].parent) {
        if (const int given = given_of(placed[i]); given >= 0) {
            stops[placed[i].node].answers[given].now = true;
        }
        if (placed[i].parent >= 0) {
            const Placed& from = placed[placed[i].parent];
            for (Edge& e : edges) {
                e.now = e.now || (e.from == from.node && e.answer == given_of(from) && e.to == placed[i].node);
            }
        }
    }
    const std::vector<int> order = Order(next);
    std::vector<int> row(stops.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        row[order[i]] = static_cast<int>(i);
    }
    for (const int node : order) {
        map.stops.push_back(std::move(stops[node]));
    }
    for (Stop& stop : map.stops) {
        for (Answer& answer : stop.answers) {
            answer.returns = answer.returns >= 0 ? row[answer.returns] : -1;
        }
    }
    // The lanes, from the top down: each lane has the row its line goes to, or -1 while it is free.
    std::vector<int> lanes;
    const auto free_lane = [&lanes](int from) {
        for (std::size_t i = static_cast<std::size_t>(from); i < lanes.size(); ++i) {
            if (lanes[i] < 0) {
                return static_cast<int>(i);
            }
        }
        lanes.push_back(-1);
        return static_cast<int>(lanes.size()) - 1;
    };
    for (int r = 0; r < static_cast<int>(map.stops.size()); ++r) {
        Stop& stop = map.stops[r];
        for (int& lane : lanes) {
            lane = lane == r ? -1 : lane;
        }
        // As far left as there is room, so that a way that goes on alone comes back to the first lane.
        stop.lane = free_lane(0);
        lanes[stop.lane] = r;
        bool own = false; // the stop's own lane is taken by a line down from it
        const auto take = [&] {
            const int lane = std::exchange(own, true) ? free_lane(stop.lane + 1) : stop.lane;
            map.lanes = std::max(map.lanes, lane + 1);
            return lane;
        };
        for (const Edge& e : edges) {
            if (row[e.from] == r) {
                const int lane = take();
                lanes[lane] = row[e.to];
                map.lines.push_back({r, e.answer, row[e.to], lane, e.now});
                if (e.answer >= 0 && stop.answers[e.answer].lane < 0) {
                    stop.answers[e.answer].lane = lane;
                }
            }
        }
        // Answers that led nowhere yet have a lane for their own height only.
        std::vector<int> ends;
        for (Answer& answer : stop.answers) {
            if (answer.given && answer.lane < 0) {
                answer.lane = take();
                lanes[answer.lane] = r;
                ends.push_back(answer.lane);
            }
        }
        for (const int lane : ends) {
            lanes[lane] = -1;
        }
        if (!own) {
            lanes[stop.lane] = -1;
        }
        map.lanes = std::max(map.lanes, stop.lane + 1);
    }
    return map;
}

} // namespace ChoiceMap
