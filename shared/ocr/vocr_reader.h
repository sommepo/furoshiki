// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-FileCopyrightText: vita-vn-ocr contributors (https://github.com/bee-san/vita-vn-ocr)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// VOCR6, vita-vn-ocr's recognizer for horizontal lines of visual-novel dialogue, read through
// ONNX Runtime from its published ONNX file (release v0.5.1-onnx.2). A port of that release's
// reference pipeline (vocr_onnx.py, GPL-3.0): the line's preparation (integer grey, the dark-text
// inversion, OpenCV's fixed-point INTER_LINEAR resize to 32 rows), greedy CTC decoding and each
// character's cell along the line (the calibrated frame centres, cut halfway between
// neighbours). The model's weights are vita-vn-ocr's, for non-commercial use only; they are
// downloaded from its release, never packaged.

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "meiki_ocr.h"

namespace Ocr {

class VocrReader {
public:
    /// The recognizer in the ONNX file at `path`, run by `runtime`; null with `error` set.
    static std::unique_ptr<VocrReader> Open(const std::shared_ptr<Runtime>& runtime, const std::string& path, int threads,
                                            std::string* error);
    ~VocrReader();
    VocrReader(const VocrReader&) = delete;
    VocrReader& operator=(const VocrReader&) = delete;

    /// The horizontal line in `box` ({left, top, right, bottom}, pixels) of `picture`, its
    /// characters placed in the picture. False with `error` set when the model failed.
    bool Read(const Picture& picture, const std::array<int, 4>& box, Line& out, std::string* error);
    /// The horizontal line that is the whole grey picture `grey` (width by height), inverted
    /// first where `dark`; its characters placed in that picture.
    bool ReadGrey(const std::vector<uint8_t>& grey, int width, int height, bool dark, Line& out, std::string* error);

    /// Whether the text in the grey picture `grey` (width by height) is darker than its
    /// ground (the release's line_dark rule): such a line is inverted before it is read.
    static bool Dark(const std::vector<uint8_t>& grey, int width, int height);
    /// The model's input for a grey line: 32 rows, the width a multiple of the stride. Its
    /// resized width (before the padding) in `resized`.
    [[nodiscard]] std::vector<uint8_t> Prepare(const std::vector<uint8_t>& grey, int width, int height, bool invert, int& resized) const;

private:
    struct Model;
    VocrReader();
    std::unique_ptr<Model> model;
};

} // namespace Ocr
