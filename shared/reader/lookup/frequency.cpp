// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/lookup/frequency.h"

#include <cmath>
#include <utility>
#include <nlohmann/json.hpp>

namespace ReaderLookup {
namespace {

using Json = nlohmann::json;

/// The number a text is, whatever the locale: JSON's own form, and leading zeros or a plus sign.
std::optional<double> NumberIn(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == text.npos) {
        return std::nullopt;
    }
    text = text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    if (text.starts_with('+') && text.size() > 1 && text[1] != '-') {
        text.remove_prefix(1);
    }
    while (text.size() > 1 && text[0] == '0' && text[1] >= '0' && text[1] <= '9') {
        text.remove_prefix(1);
    }
    const Json value = Json::parse(text, nullptr, false);
    return value.is_number() ? std::optional(value.get<double>()) : std::nullopt;
}

/// A number, or a string that is one. Anything else has none.
std::optional<double> NumberOf(const Json& value) {
    if (value.is_number()) {
        return value.get<double>();
    }
    return value.is_string() ? NumberIn(value.get_ref<const std::string&>()) : std::nullopt;
}

std::string TextOf(const Json& value) {
    if (value.is_string()) {
        return value.get<std::string>();
    }
    return value.is_number() ? FrequencyNumber(value.get<double>()) : std::string();
}

} // namespace

std::string FrequencyNumber(double number) {
    if (number == std::floor(number) && std::abs(number) < 9.0e15) {
        return std::to_string(static_cast<long long>(number));
    }
    return Json(number).dump();
}

std::optional<FrequencyEntry> ReadFrequency(std::string_view json) {
    Json value = Json::parse(json, nullptr, false);
    FrequencyEntry out;
    if (value.is_object() && value.contains("frequency")) {
        if (const auto of = value.find("reading"); of != value.end()) {
            out.reading = of->is_string() ? of->get<std::string>() : std::string();
        }
        Json inner = std::move(value["frequency"]);
        value = std::move(inner);
    }
    if (value.is_object()) {
        if (const auto number = value.find("value"); number != value.end()) {
            out.number = NumberOf(*number);
        }
        if (const auto display = value.find("displayValue"); display != value.end()) {
            out.display = TextOf(*display);
        }
        if (out.display.empty() && out.number) {
            out.display = FrequencyNumber(*out.number);
        }
    } else {
        out.number = NumberOf(value);
        out.display = TextOf(value);
    }
    if (out.display.empty()) {
        return std::nullopt;
    }
    return out;
}

} // namespace ReaderLookup
