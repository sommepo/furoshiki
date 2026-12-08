// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// core.json: what a core says of itself (reader_core_info), written out so that the program can
// show the core's console, its settings and its file types without loading it
// (home/docs/cores.md, "Lazy loading, settings, and save sync"). The desktop program and the
// Android app write the same text; no Qt here.

#include <string>
#include "core_table.h"

namespace Home {

/// What core.json's format is; a reader skips a file of a newer one.
inline constexpr int CoreJsonFormat = 1;

/// The core's description as core.json. `id` is the core's own name, from its file
/// (reader_core_<id>), which can differ from its console's key ("pcsx2" plays "ps2").
[[nodiscard]] std::string CoreJson(const Core& core, const std::string& id);

/// The id in a core's file name: "pcsx2" for reader_core_pcsx2.dll, libreader_core_pcsx2.so or
/// reader_core_pcsx2.so; empty for a file that is no core.
[[nodiscard]] std::string CoreIdOfFile(const std::string& file_name);

} // namespace Home
