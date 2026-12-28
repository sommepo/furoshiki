// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Share log's rules, for the desktop and Android: what is taken out of a log before it is
// written for somebody else, and how its length is kept down. Text is UTF-8.

#include <set>
#include <string>
#include <string_view>

namespace Logs {

/// The secrets in the text of a settings file, whichever of the forms it has: `name=value` lines
/// (INI), `"name": "value"` (JSON) and `<string name="name">value</string>` (Android's). These are
/// the values kept under a name like a password's, a token's or a key's, and the hosts (and the
/// passwords) of the addresses kept under a name like an address's. This computer's own address
/// is no secret.
[[nodiscard]] std::set<std::string> SecretsIn(std::string_view text);

/// Whether a setting of this name keeps something private: a password, a token, a key, or an
/// address. In any case.
[[nodiscard]] bool PrivateName(std::string_view name);

/// The text with `secrets`, and what reads as a password, a token or a key in it, written "[hidden]".
[[nodiscard]] std::string Redact(std::string_view text, const std::set<std::string>& secrets);

/// The last `count` lines, with a line that says how many were left out before them. Empty lines
/// at the end are not kept.
[[nodiscard]] std::string LastLines(std::string_view text, int count);

/// The text with only the last `keep` of a line that keeps coming (the same words after the
/// time): a note stands where the first of the earlier ones was, and the end lists how many of
/// each were left out.
[[nodiscard]] std::string Folded(std::string_view text, int keep);

} // namespace Logs
