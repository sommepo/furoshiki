// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// What one entry of a frequency dictionary says. Cases for both apps' tests:
// testdata/frequencies.json.

#include <optional>
#include <string>
#include <string_view>

namespace ReaderLookup {

struct FrequencyEntry {
    /// The reading it is for, as the dictionary writes it; empty: every reading.
    std::string reading;
    /// Nothing when the entry is only words ("rare").
    std::optional<double> number;
    /// What the popup shows; never empty.
    std::string display;
};

/**
 * Reads the entry's data: a number, a string, {value, displayValue}, or one of these for one
 * reading in {reading, frequency}. A number may be written as a string in any of those places,
 * as some dictionaries have it. Nothing when the data has no figure.
 */
[[nodiscard]] std::optional<FrequencyEntry> ReadFrequency(std::string_view json);

/// A number as the popup shows it: a whole one without a decimal point.
[[nodiscard]] std::string FrequencyNumber(double number);

} // namespace ReaderLookup
