// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A user's own list on Jiten (jiten.moe): what Furoshiki asks it to change, and when it leaves it
// alone. The requests themselves are each app's. The design and the API's rules are in
// handoff/roadmap-library/jiten.md.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace JitenAccount {

/// A title's status, by Jiten's own numbers. None is only read: setting it would delete the title
/// from the user's list.
enum class Status { None = 0, Planning = 1, Ongoing = 2, Completed = 3, Dropped = 4, Paused = 5 };

/// A key as Jiten makes them ("ak_" and letters), without the space around it; empty for
/// anything else.
[[nodiscard]] std::string Key(std::string_view typed);

/// The paths under the API's address.
[[nodiscard]] std::string StatusPath(std::int64_t deck);  ///< GET
[[nodiscard]] std::string SetStatusPath(std::int64_t deck); ///< POST
[[nodiscard]] std::string EntriesPath(std::int64_t deck); ///< GET
[[nodiscard]] std::string EntryPath(std::int64_t deck, std::int64_t entry); ///< PUT

/// The status in an answer about a deck; nothing where the answer is not one.
[[nodiscard]] std::optional<Status> StatusIn(std::string_view json);

/// The body that sets a status on the user's day ("2026-01-31"); empty for None. A
/// completed title that is ongoing or paused starts a new entry: Jiten would otherwise reopen the old
/// one, and its completion would be lost.
[[nodiscard]] std::string StatusBody(Status status, Status before, std::string_view day);

/// The characters read to be written into an entry.
struct Characters {
    std::int64_t entry{}, count{};
};
/// Whether `read` characters are to be sent, by the answer about a deck's entries: only into the
/// entry being read, only on the first time through (Furoshiki's count is of every time), and
/// never less than is there.
[[nodiscard]] std::optional<Characters> ToSend(std::string_view entries_json, std::int64_t read);
[[nodiscard]] std::string CharactersBody(std::int64_t count);

} // namespace JitenAccount
