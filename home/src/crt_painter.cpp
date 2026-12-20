// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "crt_painter.h"

#include <array>
#include <string>
#include <vector>
#include <QCoreApplication>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QSurfaceFormat>

namespace Home {

namespace {

constexpr GLenum Bgra = 0x80E1; // GL_BGRA, which GL ES's headers leave out
constexpr GLenum Rgba16f = 0x881A;
constexpr GLenum HalfFloat = 0x140B;

const char* const VertexText = R"(
void main() {
    vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

/// What both programs say before the shared text.
const char* const FragmentHead = R"(
uniform vec4 crt_u[8];
uniform vec4 glow_v;
uniform sampler2D source;
uniform sampler2D copy0;
uniform sampler2D copy1;
uniform sampler2D copy2;
uniform sampler2D copy3;
uniform sampler2D copy4;
out vec4 colour;
#define CRT_QUALITY 1
#define CRT_GLOW
#define CRT_GLOW_TEX0(p) texture(copy0, p)
#define CRT_GLOW_TEX1(p) texture(copy1, p)
#define CRT_GLOW_TEX2(p) texture(copy2, p)
#define CRT_GLOW_TEX3(p) texture(copy3, p)
#define CRT_GLOW_TEX4(p) texture(copy4, p)
#define CRT_GLOW_V glow_v
#define CRT_TEX(uv) textureLod(source, uv, 0.0)
#define CRT_U(i) crt_u[i]
)";

} // namespace

struct CrtPainter::Gl {
    QOffscreenSurface surface;
    QOpenGLContext context;
    QOpenGLExtraFunctions* f = nullptr;
    GLuint vertices = 0;
    GLuint picture_program = 0, glow_program = 0;
    GLuint source = 0;
    qint64 source_key = -1;
    std::array<GLuint, Reader::Crt::GlowTextures> copies{};
    std::array<QSize, Reader::Crt::GlowTextures> copy_sizes{};
    GLuint target = 0;
    QSize target_size;
    GLuint frame = 0;

    GLuint Compile(GLenum kind, const std::string& text) {
        const GLuint shader = f->glCreateShader(kind);
        const char* all = text.c_str();
        f->glShaderSource(shader, 1, &all, nullptr);
        f->glCompileShader(shader);
        GLint done = 0;
        f->glGetShaderiv(shader, GL_COMPILE_STATUS, &done);
        if (done == 0) {
            char said[2048] = {};
            f->glGetShaderInfoLog(shader, sizeof(said), nullptr, said);
            qWarning("CRT filter: a shader did not compile: %s", said);
            f->glDeleteShader(shader);
            return 0;
        }
        return shader;
    }

    GLuint Link(const std::string& head, const std::string& main) {
        const GLuint vertex = Compile(GL_VERTEX_SHADER, head + VertexText);
        const GLuint fragment = Compile(GL_FRAGMENT_SHADER, head + FragmentHead + Reader::Crt::ShaderBody() + Reader::Crt::GlowBody() + main);
        if (vertex == 0 || fragment == 0) {
            return 0;
        }
        const GLuint program = f->glCreateProgram();
        f->glAttachShader(program, vertex);
        f->glAttachShader(program, fragment);
        f->glLinkProgram(program);
        f->glDeleteShader(vertex);
        f->glDeleteShader(fragment);
        GLint done = 0;
        f->glGetProgramiv(program, GL_LINK_STATUS, &done);
        if (done == 0) {
            return 0;
        }
        f->glUseProgram(program);
        f->glUniform1i(f->glGetUniformLocation(program, "source"), 0);
        static const char* const names[] = {"copy0", "copy1", "copy2", "copy3", "copy4"};
        for (int i = 0; i < Reader::Crt::GlowCopies; ++i) {
            f->glUniform1i(f->glGetUniformLocation(program, names[i]), i + 1);
        }
        return program;
    }

    void Smooth() {
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    bool Prepare() {
        // QImage's 32 bits are a blue byte first, which only desktop OpenGL reads and writes as
        // they are; every computer the program runs on has that.
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setVersion(3, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
        context.setFormat(format);
        if (!context.create()) {
            return false;
        }
        surface.setFormat(context.format());
        surface.create();
        if (!surface.isValid() || !context.makeCurrent(&surface)) {
            return false;
        }
        const auto version = context.format().version();
        if (context.isOpenGLES() || version < std::pair<int, int>(3, 3)) {
            return false;
        }
        f = context.extraFunctions();
        const std::string head = "#version 330 core\n";
        picture_program = Link(head, "\nuniform vec2 size;\nvoid main() { colour = vec4(ReaderCrt(gl_FragCoord.xy / size), 1.0); }\n");
        glow_program = Link(head, "\nvoid main() { colour = vec4(ReaderCrtGlow(gl_FragCoord.xy), 1.0); }\n");
        if (picture_program == 0 || glow_program == 0) {
            return false;
        }
        f->glGenVertexArrays(1, &vertices);
        f->glGenFramebuffers(1, &frame);
        f->glGenTextures(1, &source);
        f->glGenTextures(1, &target);
        f->glGenTextures(static_cast<GLsizei>(copies.size()), copies.data());
        return true;
    }

    /// Draws the whole of `texture`, `size` large, with the program in use.
    bool Into(GLuint texture, QSize size) {
        f->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        if (f->glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            return false;
        }
        f->glViewport(0, 0, size.width(), size.height());
        f->glDrawArrays(GL_TRIANGLES, 0, 3);
        return true;
    }

    QImage Draw(const QImage& given, const Reader::Crt::Values& values, const Reader::Crt::Use& use, QSize size) {
        f->glBindVertexArray(vertices);
        f->glDisable(GL_BLEND);
        f->glDisable(GL_DEPTH_TEST);
        f->glDisable(GL_SCISSOR_TEST);
        f->glActiveTexture(GL_TEXTURE0);
        f->glBindTexture(GL_TEXTURE_2D, source);
        if (given.cacheKey() != source_key) {
            const QImage picture = given.format() == QImage::Format_RGB32 || given.format() == QImage::Format_ARGB32_Premultiplied
                                       ? given
                                       : given.convertToFormat(QImage::Format_RGB32);
            f->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            f->glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(picture.bytesPerLine() / 4));
            f->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, picture.width(), picture.height(), 0, Bgra, GL_UNSIGNED_BYTE, picture.constBits());
            f->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            Smooth();
            source_key = given.cacheKey();
        }
        if (size != target_size) {
            f->glBindTexture(GL_TEXTURE_2D, target);
            f->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size.width(), size.height(), 0, Bgra, GL_UNSIGNED_BYTE, nullptr);
            Smooth();
            target_size = size;
        }

        // Row 0 of an image is its top, and OpenGL's row 0 is the first it reads and writes: the
        // picture stays upright without a turn.
        Reader::Crt::Picture picture;
        picture.source_width = static_cast<float>(given.width());
        picture.source_height = static_cast<float>(given.height());
        picture.output_width = static_cast<float>(size.width());
        picture.output_height = static_cast<float>(size.height());
        float packed[Reader::Crt::UniformFloats];
        Reader::Crt::Pack(values, picture, use, packed);

        f->glBindFramebuffer(GL_FRAMEBUFFER, frame);
        f->glUseProgram(glow_program);
        f->glUniform4fv(f->glGetUniformLocation(glow_program, "crt_u"), 8, packed);
        const GLint vector = f->glGetUniformLocation(glow_program, "glow_v");
        for (const Reader::Crt::GlowStep& step : Reader::Crt::GlowPlan(picture.output_width, picture.output_height)) {
            const auto at = static_cast<std::size_t>(step.target);
            const QSize wanted(step.width, step.height);
            if (copy_sizes[at] != wanted) {
                f->glBindTexture(GL_TEXTURE_2D, copies[at]);
                f->glTexImage2D(GL_TEXTURE_2D, 0, Rgba16f, step.width, step.height, 0, GL_RGBA, HalfFloat, nullptr);
                Smooth();
                copy_sizes[at] = wanted;
            }
            f->glBindTexture(GL_TEXTURE_2D, step.input < 0 ? source : copies[static_cast<std::size_t>(step.input)]);
            f->glUniform4fv(vector, 1, step.vector);
            if (!Into(copies[at], wanted)) {
                return {};
            }
        }
        f->glUseProgram(picture_program);
        f->glUniform4fv(f->glGetUniformLocation(picture_program, "crt_u"), 8, packed);
        f->glUniform2f(f->glGetUniformLocation(picture_program, "size"), picture.output_width, picture.output_height);
        for (int i = 0; i < Reader::Crt::GlowCopies; ++i) {
            f->glActiveTexture(static_cast<GLenum>(GL_TEXTURE1 + i));
            f->glBindTexture(GL_TEXTURE_2D, copies[static_cast<std::size_t>(i)]);
        }
        f->glActiveTexture(GL_TEXTURE0);
        f->glBindTexture(GL_TEXTURE_2D, source);
        if (!Into(target, size)) {
            return {};
        }
        QImage out(size, QImage::Format_RGB32);
        f->glPixelStorei(GL_PACK_ALIGNMENT, 4);
        f->glReadPixels(0, 0, size.width(), size.height(), Bgra, GL_UNSIGNED_BYTE, out.bits());
        return out;
    }
};

CrtPainter::CrtPainter() = default;
CrtPainter::~CrtPainter() = default;

CrtPainter& CrtPainter::Instance() {
    // Never taken down: the driver and Qt's OpenGL are gone before a static's end.
    static auto* const one = new CrtPainter;
    return *one;
}

bool CrtPainter::Works() {
    if (!tried) {
        tried = true;
        QOpenGLContext* const before = QOpenGLContext::currentContext();
        QSurface* const before_surface = before != nullptr ? before->surface() : nullptr;
        gl = std::make_unique<Gl>();
        works = gl->Prepare();
        if (before != nullptr) {
            before->makeCurrent(before_surface);
        } else {
            gl->context.doneCurrent();
        }
        if (!works) {
            qWarning("CRT filter: this computer's OpenGL cannot draw the preview or the menus");
        }
    }
    return works;
}

QImage CrtPainter::Draw(const QImage& picture, const Reader::Crt::Values& values, const Reader::Crt::Use& use, QSize size) {
    if (picture.isNull() || size.isEmpty() || !Works()) {
        return {};
    }
    QOpenGLContext* const before = QOpenGLContext::currentContext();
    QSurface* const before_surface = before != nullptr ? before->surface() : nullptr;
    QImage out;
    if (gl->context.makeCurrent(&gl->surface)) {
        out = gl->Draw(picture, values, use, size);
    }
    if (before != nullptr) {
        before->makeCurrent(before_surface);
    } else {
        gl->context.doneCurrent();
    }
    return out;
}

} // namespace Home
