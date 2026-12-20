// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <QImage>
#include <QSize>
#include "reader/core/crt.h"

namespace Home {

/**
 * The CRT filter over a picture that no core draws: the CRT page's preview and the program's own
 * pages. The shared shader (../shared/reader/core/crt_shader.glsl) with the glass's blurred
 * copies, drawn by the graphics card out of sight. The window's thread only; one for the program.
 */
class CrtPainter {
public:
    static CrtPainter& Instance();

    /// Whether this computer's OpenGL can draw it; asked the first time, which prepares it.
    [[nodiscard]] bool Works();
    /// `picture` as the screen of `values` shows it, `size` pixels large. Null when it cannot be
    /// drawn. A picture given again (QImage::cacheKey) is not sent to the card again.
    [[nodiscard]] QImage Draw(const QImage& picture, const Reader::Crt::Values& values, const Reader::Crt::Use& use, QSize size);

    CrtPainter(const CrtPainter&) = delete;
    CrtPainter& operator=(const CrtPainter&) = delete;

private:
    CrtPainter();
    ~CrtPainter();

    struct Gl;
    std::unique_ptr<Gl> gl;
    bool tried = false;
    bool works = false;
};

} // namespace Home
