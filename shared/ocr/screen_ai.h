// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Chrome's Screen AI as an OCR engine: the library Chrome downloads for reading text in pictures
// (chrome_screen_ai.dll, libchromescreenai.so), with its models, from Chrome's package server
// (engines.json, "screenai"). Its folder is the package's resources folder. The library is loaded
// at run time, once for the process, and asks for its model files through two callbacks; its answer
// is a protocol buffer (chrome_screen_ai.proto's VisualAnnotation) with each character's box.
// Plain C++, no Qt.

#include <memory>
#include <string>

#include "ocr_engine.h"

namespace Ocr {

class ScreenAi : public Engine {
public:
    /// The engine in `folder`, or null with `error` set. Only one folder a process: a second
    /// folder after the first is refused.
    static std::unique_ptr<ScreenAi> Open(const std::string& folder, std::string* error);
    /// The library's file name on this system.
    static const char* LibraryFile();

    std::vector<Line> Read(const Picture& picture, std::string* error = nullptr) override;
    /// The lines of an answer the library gave for a picture made `scale` times the size of the one
    /// asked about, in that one's pixels. Public for the tests.
    static std::vector<Line> Lines(const std::string& answer, double scale, std::string* error);

private:
    ScreenAi() = default;
    unsigned max_side{};
};

} // namespace Ocr
