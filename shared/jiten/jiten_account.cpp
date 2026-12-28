// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "jiten_account.h"

#include <algorithm>
#include <nlohmann/json.hpp>

namespace JitenAccount {

using nlohmann::json;

namespace {

/// Jiten takes no more in one entry.
constexpr std::int64_t MostCharacters = 100'000'000;
constexpr std::string_view Base = "/api/user/";

std::int64_t Number(const json& object, const char* name) {
    const auto at = object.find(name);
    return at != object.end() && at->is_number_integer() ? at->get<std::int64_t>() : 0;
}

bool Letter(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-';
}

} // namespace

std::string Key(std::string_view typed) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!typed.empty() && space(typed.front())) {
        typed.remove_prefix(1);
    }
    while (!typed.empty() && space(typed.back())) {
        typed.remove_suffix(1);
    }
    // Nothing else may go into a request's header.
    const bool good = typed.starts_with("ak_") && typed.size() >= 10 && typed.size() <= 200 && std::all_of(typed.begin(), typed.end(), Letter);
    return good ? std::string(typed) : std::string();
}

std::string StatusPath(std::int64_t deck) {
    return std::string(Base) + "deck-preferences/" + std::to_string(deck);
}

std::string SetStatusPath(std::int64_t deck) {
    return StatusPath(deck) + "/status";
}

std::string EntriesPath(std::int64_t deck) {
    return std::string(Base) + "media-list/entries/" + std::to_string(deck);
}

std::string EntryPath(std::int64_t deck, std::int64_t entry) {
    return EntriesPath(deck) + "/" + std::to_string(entry);
}

std::optional<Status> StatusIn(std::string_view text) {
    const json answer = json::parse(text, nullptr, false);
    if (!answer.is_object() || !answer.contains("status") || !answer["status"].is_number_integer()) {
        return std::nullopt;
    }
    const std::int64_t status = answer["status"].get<std::int64_t>();
    return status >= 0 && status <= 5 ? std::optional(static_cast<Status>(status)) : std::nullopt;
}

std::string StatusBody(Status status, Status before, std::string_view day) {
    if (status == Status::None) {
        return {};
    }
    json body{{"status", static_cast<int>(status)}, {"date", day}};
    if (before == Status::Completed && (status == Status::Ongoing || status == Status::Paused)) {
        body["newEntry"] = true;
    }
    return body.dump();
}

std::optional<Characters> ToSend(std::string_view text, std::int64_t read) {
    const json answer = json::parse(text, nullptr, false);
    if (read <= 0 || read > MostCharacters || !answer.is_object() || StatusIn(text) != Status::Ongoing) {
        return std::nullopt;
    }
    const auto entries = answer.find("entries");
    if (entries == answer.end() || !entries->is_array() || entries->size() != 1) {
        return std::nullopt;
    }
    const json& entry = entries->front();
    if (!entry.is_object() || entry.value("isCurrent", json()) != json(true) || Number(entry, "id") <= 0 ||
        Number(entry, "charactersRead") >= read) {
        return std::nullopt;
    }
    return Characters{Number(entry, "id"), read};
}

std::string CharactersBody(std::int64_t count) {
    return json{{"charactersRead", count}}.dump();
}

} // namespace JitenAccount
