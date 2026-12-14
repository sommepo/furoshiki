// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-FileCopyrightText: vita-vn-ocr contributors (https://github.com/bee-san/vita-vn-ocr)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// VOCR6 as an engine of its own: vita-vn-ocr's line spotter (textspot.h) finds the lines and its
// recognizer (vocr_reader.h) reads the horizontal ones, as that project's reference pipeline reads
// a region a player draws (vocr_onnx.py, read_region). A picture cut from a larger frame is read at
// the frame's scale: the frame fitted into 1280x720 (never made larger), then halved where the
// spotter halves a frame of that size. Vertical lines are left out: VOCR6 reads horizontal text
// only.
//
// The engine's folder (engines.json, "vocr") holds textspot8_exact.onnx, VOCR6.2_L_fast.onnx and
// ONNX Runtime's library, loaded at run time as meikiocr's is (meiki_ocr.h). Plain C++, no Qt. One
// read at a time per engine.

#include <memory>
#include <string>
#include <vector>

#include "ocr_engine.h"

namespace Ocr {

class Runtime;
class Spotter;
class VocrReader;

class Vocr : public Engine {
public:
    /// The files of the engine's folder.
    static constexpr const char* SpotterFile = "textspot8_exact.onnx";
    static constexpr const char* ReaderFile = "VOCR6.2_L_fast.onnx";
    /// The size a frame is fitted into before it is read.
    static constexpr int FitWidth = 1280;
    static constexpr int FitHeight = 720;

    /// The engine in `folder`, or null with `error` set. `threads`: processor threads a read may use.
    static std::unique_ptr<Vocr> Open(const std::string& folder, std::string* error, int threads = 2);
    ~Vocr() override;
    Vocr(const Vocr&) = delete;
    Vocr& operator=(const Vocr&) = delete;

    /// The horizontal lines in `picture`, in reading order.
    std::vector<Line> Read(const Picture& picture, std::string* error = nullptr) override;

private:
    Vocr();
    std::shared_ptr<Runtime> runtime;
    std::unique_ptr<Spotter> spotter;
    std::unique_ptr<VocrReader> reader;
};

} // namespace Ocr
