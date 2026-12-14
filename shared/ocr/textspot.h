// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-FileCopyrightText: vita-vn-ocr contributors (https://github.com/bee-san/vita-vn-ocr)
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// textspot8, vita-vn-ocr's line spotter: the boxes of the text lines in a grey picture, each with
// its orientation, whether its text is darker than its ground, its kind (dialogue, name, choice,
// interface) and its block, in reading order. VOCR6 (vocr_reader.h) was trained on the lines it
// cuts. Read through ONNX Runtime from the published ONNX file (release v0.5.1-onnx.2); everything
// after the network is a port of that release's reference pipeline (vocr_onnx.py, GPL-3.0): the
// decode of the network's maps into boxes, the dark-text rule, and the grouping into blocks and
// reading order. The weights are vita-vn-ocr's, for non-commercial use only; they are downloaded
// from its release, never packaged.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Ocr {

class Runtime;

class Spotter {
public:
    struct Box {
        int x{}, y{}, w{}, h{};
        bool vertical{};
        int conf{};
        bool dark{};
        int block{};
        int tag{}; ///< 0 dialogue, 1 name, 2 choice, 3 interface
        int tconf{};
    };

    /// The spotter in the ONNX file at `path`, run by `runtime`; null with `error` set.
    static std::unique_ptr<Spotter> Open(const std::shared_ptr<Runtime>& runtime, const std::string& path, int threads,
                                         std::string* error);
    ~Spotter();
    Spotter(const Spotter&) = delete;
    Spotter& operator=(const Spotter&) = delete;

    /// 2 where a frame of this size is halved before the network, else 1. A part of a frame is
    /// read at its frame's scale.
    [[nodiscard]] int ScaleOf(int frame_width, int frame_height) const;
    /// The boxes in the grey picture `grey` (width by height, 1 to 2048 pixels a side), in its
    /// pixels and in reading order. `scale`: ScaleOf the frame it is part of. False with `error`
    /// set when the network failed.
    bool Spot(const std::vector<uint8_t>& grey, int width, int height, int scale, std::vector<Box>& out, std::string* error);

    /// The largest side the spotter takes.
    static constexpr int MaxSide = 2048;

    // The steps after the network, apart for the tests.
    /// The 2 x 2 mean (rounded) of a grey picture, its sides halved upwards.
    static std::vector<uint8_t> Halve(const std::vector<uint8_t>& grey, int width, int height, int& half_width, int& half_height);
    /// Boxes (in `boxes`' order) grouped into blocks and put in reading order, each given its block.
    static void GroupAndOrder(std::vector<Box>& boxes);

private:
    struct Model;
    Spotter();
    std::unique_ptr<Model> model;
};

} // namespace Ocr
