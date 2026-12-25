// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "anki/refusals.h"

namespace Anki {

Advice RefusalAdvice(std::string_view said, std::string_view deck, std::string_view note_type) {
    const auto missing = [said](std::string_view start, std::string_view known, Refusal kind) -> Advice {
        const std::size_t at = said.find(start);
        if (at == std::string_view::npos) {
            return {};
        }
        std::string_view name = said.substr(at + start.size());
        while (!name.empty() && (name.front() == ' ' || name.front() == ':')) {
            name.remove_prefix(1);
        }
        while (!name.empty() && (name.back() == ' ' || name.back() == '\n' || name.back() == '\r')) {
            name.remove_suffix(1);
        }
        return {kind, std::string(name.empty() ? known : name)};
    };
    if (const Advice found = missing("deck was not found", deck, Refusal::MissingDeck); found.kind != Refusal::Other) {
        return found;
    }
    if (const Advice found = missing("model was not found", note_type, Refusal::MissingNoteType); found.kind != Refusal::Other) {
        return found;
    }
    if (said.find("note because it is empty") != std::string_view::npos) {
        return {Refusal::EmptyFirstField, {}};
    }
    return {};
}

} // namespace Anki
