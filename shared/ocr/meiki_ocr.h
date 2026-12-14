// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// OCR on this computer: meikiocr (rtr46, https://github.com/rtr46/meikiocr, Apache-2.0; its
// models LGPL-3.0), the pipeline of meikiocr/ocr.py 0.3.5 over ONNX Runtime, as Furoshiki for
// Android has it in MeikiOcr.kt. The text lines are found by a detector at 960x544, then each is
// read by a model that answers its characters with their places: lying lines by one model,
// upright lines by another.
//
// ONNX Runtime is not linked: its library is loaded from the engine's folder the first time an
// engine is opened (only its C API's one exported function is used), so the program starts and
// runs without it. The engine's folder (engines.json, "meikiocr") holds detect.onnx, read.onnx,
// read-upright.onnx and the runtime's library (onnxruntime.dll, libonnxruntime.so).
//
// Plain C++, no Qt. One read at a time per engine.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ocr_engine.h"

namespace Ocr {

class Runtime;

class MeikiOcr : public Engine {
public:
    /// The engine in `folder`, or null with `error` set (a file missing, a runtime that does
    /// not load, a model that is not meikiocr's). `threads`: processor threads a read may use.
    static std::unique_ptr<MeikiOcr> Open(const std::string& folder, std::string* error, int threads = 2);
    /// The runtime's library in `folder` (`runtime` empty) or `runtime` itself, if it loads.
    static bool RuntimeLoads(const std::string& folder, std::string* error, const std::string& runtime = {});
    /// The file name of the runtime's library on this system.
    static const char* RuntimeFile();
    ~MeikiOcr() override;
    MeikiOcr(const MeikiOcr&) = delete;
    MeikiOcr& operator=(const MeikiOcr&) = delete;

    /// The lines of text in `picture`, from the top. Empty with `error` set when a model failed.
    std::vector<Line> Read(const Picture& picture, std::string* error = nullptr) override;
    /// The boxes of the text lines ({left, top, right, bottom}, pixels), from the top.
    std::vector<std::array<int, 4>> Detect(const Picture& picture, std::string* error = nullptr);

private:
    struct Session;
    MeikiOcr();
    bool ReadLine(const Picture& picture, const std::array<int, 4>& box, Line& out, std::string* error);
    bool ReadUprightLine(const Picture& picture, const std::array<int, 4>& box, Line& out, std::string* error);

    std::shared_ptr<Runtime> runtime;
    std::unique_ptr<Session> detector, reader, upright;
    std::string folder;
    int threads{2};
};

} // namespace Ocr
