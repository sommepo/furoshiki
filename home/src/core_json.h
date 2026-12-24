// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// core.json: what a core says of itself (reader_core_info), written out so that the program can
// show the core's console, its settings and its file types without loading it. The desktop program and the
// Android app write the same text; no Qt here.

#include <string>
#include "core_table.h"

namespace Home {

/// The core's description as core.json. `id` is the core's own name, from its file
/// (reader_core_<id>), which can differ from its console's key ("pcsx2" plays "ps2").
[[nodiscard]] std::string CoreJson(const Core& core, const std::string& id);

} // namespace Home
