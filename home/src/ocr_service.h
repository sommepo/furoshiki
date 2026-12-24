// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Where OCR runs on this device: an engine built into the program (ocr_local.h), or an OCR
// service on another machine (ocr_client.h), with the service the device knows by itself.

#include <QString>
#include "line_titles.h"

namespace Home {

/// The OCR service the device knows by itself: Furochibi's, where a pairing named it
/// (services.h). The dev line's; a published build knows none until one is typed.
[[nodiscard]] QString KnownOcrService();
/// Where OCR runs with these settings (Lines::OcrWhere), and what a client is given then
/// (Lines::InUse): the built-in engine, or the OCR service with its source and token.
[[nodiscard]] QString OcrWhere(const Lines::OcrSettings& settings);
[[nodiscard]] Lines::OcrSettings OcrInUse(const Lines::OcrSettings& settings);

} // namespace Home
