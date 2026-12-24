// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_service.h"
#include "services.h"

namespace Home {

QString KnownOcrService() {
#ifndef HOME_PUBLIC
    return Lines::CleanServiceAddress(Services::Of(QStringLiteral("furochibi")));
#else
    return {};
#endif
}

QString OcrWhere(const Lines::OcrSettings& settings) {
    return Lines::OcrWhere(settings, KnownOcrService());
}

Lines::OcrSettings OcrInUse(const Lines::OcrSettings& settings) {
    return Lines::InUse(settings, KnownOcrService());
}

} // namespace Home
