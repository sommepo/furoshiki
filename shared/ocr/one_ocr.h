// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Windows' OneOCR as an OCR engine: the reader of Windows 11's Snipping Tool (oneocr.dll, its model
// oneocr.onemodel and the ONNX Runtime it was built with). Nothing is downloaded: the three files
// are copied from the Snipping Tool's own folder into the engine's (CopyFromSnippingTool), so a
// Snipping Tool update does not change them under a running program. The library is loaded at run
// time, once for the process. Its functions and the model's key are those AuroraWright's oneocr
// (MIT) calls. Off Windows, Open says it is not there. Plain C++, no Qt.

#include <memory>
#include <string>

#include "ocr_engine.h"

namespace Ocr {

class OneOcr : public Engine {
public:
    /// The files the engine's folder holds.
    static const char* const Files[3];
    /// The Snipping Tool's folder holding the engine, or empty (not Windows 11, no Snipping Tool,
    /// or one without OCR).
    static std::string SnippingToolFolder();
    /// The three files copied from the Snipping Tool into `folder` (made if needed). False with
    /// `error` set where the Snipping Tool or a file is not there.
    static bool CopyFromSnippingTool(const std::string& folder, std::string* error);
    /// The engine in `folder`, or null with `error` set.
    static std::unique_ptr<OneOcr> Open(const std::string& folder, std::string* error);
    ~OneOcr() override;

    std::vector<Line> Read(const Picture& picture, std::string* error = nullptr) override;

private:
    OneOcr() = default;
    int64_t pipeline{};
    int64_t process_options{};
};

} // namespace Ocr
