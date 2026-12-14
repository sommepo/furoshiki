// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Google Lens as an OCR engine: each picture is sent to the address Chrome's Lens overlay uses, and
// its answer's lines come back with each word's box, which is shared out among the word's
// characters. **Every picture read goes to Google.** The request and the answer are the little of
// Lens's protocol buffers needed, written and read by hand, as Furoshiki for Android's
// GoogleLens.kt. The picture's encoding (PNG) and the HTTP call are the program's, handed in, so
// that this stays plain C++.

#include <functional>
#include <string>

#include "ocr_engine.h"

namespace Ocr {

class GoogleLens : public Engine {
public:
    /// PNG bytes of a picture.
    using Encode = std::function<std::string(const Picture&)>;
    /// POSTs `body` to `address` with the headers Content-Type: application/x-protobuf and
    /// X-Goog-Api-Key: Key; true with the answer's body, else false with `error` set.
    using Post = std::function<bool(const std::string& address, const std::string& body, std::string& answer, std::string& error)>;

    static constexpr const char* Address = "https://lensfrontend-pa.googleapis.com/v1/crupload";
    /// Chrome's own key for the Lens overlay, as Chrome sends it (header X-Goog-Api-Key).
    static constexpr const char* Key = "AIzaSyDr2UxVnv_U85AbhhY8XSHSIavUW0DC-sY";
    /// Lens takes pictures up to about this many pixels; larger ones are made smaller first.
    static constexpr int LargestArea = 3000000;

    GoogleLens(Encode encode, Post post) : encode(std::move(encode)), post(std::move(post)) {}

    std::vector<Line> Read(const Picture& picture, std::string* error = nullptr) override;

    /// The request for `png`, a picture `width` by `height`: one picture, Japanese. `random`: 24
    /// random bytes (the request's id and its analytics id).
    static std::string Request(const std::string& png, int width, int height, const std::string& random);
    /// The answer's lines in pixels of a picture `width` by `height`. Public for the tests.
    static std::vector<Line> Lines(const std::string& answer, int width, int height, std::string* error);

private:
    Encode encode;
    Post post;
};

} // namespace Ocr
