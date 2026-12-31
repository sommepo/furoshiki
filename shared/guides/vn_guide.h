// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A game's guide from VN Guide (https://github.com/kanjieater/VN-Guide, its guides are CC0): which
// guide belongs to a game, what its files say, and the place kept in it. Nothing here goes on the
// network or the disk: the app fetches the files, keeps them, and hands them over.
//
// A guide has routes, and a route is a list of steps in order: the answers to choose, when to save
// and which save to load. The place in a route is the number of its steps that are done.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace VnGuide {

/// Where the files are fetched from: a path below goes after it.
inline constexpr std::string_view Base = "https://raw.githubusercontent.com/kanjieater/VN-Guide/main/";
/// The guides' own site; a slug as Escaped gives it goes after it.
inline constexpr std::string_view Site = "https://kanjieater.github.io/VN-Guide/";

/// The guide of the VNDB entry `vndb` ("v1377") in `list` (vn_guides.json); empty when it has none.
[[nodiscard]] std::string SlugOf(std::string_view list, std::string_view vndb);

/// A name as an address has it. Empty for one that could lead out of the guide's folder.
[[nodiscard]] std::string Escaped(std::string_view name);
/// The guide's own file, and the file of one of its routes; empty for a bad name.
[[nodiscard]] std::string GuidePath(std::string_view slug);
[[nodiscard]] std::string RoutePath(std::string_view slug, std::string_view route);

struct Route {
    std::string id;
    std::string title;
    std::string after; ///< The routes to play first, by title; empty: none
};

struct Guide {
    std::string title;
    std::string edition; ///< The release it was written for; empty: not said
    std::vector<Route> routes;
};

/// guide.json read; nothing when it is none, or while a route of it is not reviewed.
[[nodiscard]] std::optional<Guide> ReadGuide(std::string_view json);

struct Step {
    std::string text;
    std::string note; ///< On one line; empty: none
};

/// route_<id>.json read; empty when it is none.
[[nodiscard]] std::vector<Step> ReadRoute(std::string_view json);

// ---- The place kept for a game, as JSON text that the app stores ----

/// The route being played: the one kept, else the guide's first.
[[nodiscard]] std::string RouteIn(std::string_view place, const Guide& guide);
/// The place with `route` as the one being played.
[[nodiscard]] std::string WithRoute(std::string_view place, std::string_view route);

/// How many steps of `route` are done. The words of the next step are kept beside the number, so
/// the place is found again when the guide has gained or lost steps before it.
[[nodiscard]] int DoneIn(std::string_view place, std::string_view route, const std::vector<Step>& steps);
/// The place with `done` steps of `route` done (kept between none and all).
[[nodiscard]] std::string WithDone(std::string_view place, std::string_view route, const std::vector<Step>& steps, int done);

} // namespace VnGuide
