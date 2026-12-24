// SPDX-FileCopyrightText: Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <jni.h>
#include <algorithm>
#include <string>
#include "reader/core/crt.h"

/**
 * The CRT filter for the Android apps: what the Kotlin side (reader/ui/CrtSettings.kt) asks of
 * the native one. An app's own bridge file names its Java package once:
 *
 *     READER_CRT_JNI(org_example_app)   // for the class org.example.app.reader.ui.CrtNative
 *
 * No Android app draws the case around the screen, nor an HDR picture: those rows are left out.
 */
namespace Reader::Crt::Jni {

/// A number as JSON writes it, whatever the system's language.
inline std::string Number(float value) {
    const long thousandths = static_cast<long>(value * 1000.f + (value < 0 ? -0.5f : 0.5f));
    const long size = thousandths < 0 ? -thousandths : thousandths;
    return (thousandths < 0 ? "-" : "") + std::to_string(size / 1000) + "." +
           std::to_string(1000 + size % 1000).substr(1);
}

/// The table as JSON, a row each: key, name, kind ("slider", "choice", "toggle"), low, high,
/// step, first, adjust, choices (the names in order of their values) and screens (the kinds of
/// screen the row has an effect with).
inline std::string Table() {
    std::string text = "[";
    for (int i = 0; i < kCount; ++i) {
        const Param& param = Params()[static_cast<std::size_t>(i)];
        if (param.frame || param.display || param.hidden) {
            continue;
        }
        const char* kind = param.kind == Kind::Toggle ? "toggle" : param.kind == Kind::Choice ? "choice" : "slider";
        text += text.size() > 1 ? "," : "";
        text += std::string("{\"key\":\"") + param.key + "\",\"name\":\"" + param.name + "\",\"kind\":\"" + kind +
                "\",\"low\":" + Number(param.low) + ",\"high\":" + Number(param.high) + ",\"step\":" + Number(param.step) +
                ",\"first\":" + Number(param.initial) + ",\"adjust\":" + (param.adjust ? "true" : "false") + ",\"choices\":[";
        const std::string choices = param.choices != nullptr ? param.choices : "";
        for (std::size_t at = 0; at < choices.size();) {
            const std::size_t end = std::min(choices.find('|', at), choices.size());
            const std::size_t name = choices.find('=', at) + 1;
            text += (at > 0 ? ",\"" : "\"") + choices.substr(name, end - name) + "\"";
            at = end + 1;
        }
        text += "],\"screens\":[";
        bool first = true;
        for (int screen = ScreenOff; screen < ScreenCount; ++screen) {
            if (Applies(i, screen)) {
                text += (first ? "" : ",") + std::to_string(screen);
                first = false;
            }
        }
        text += "]}";
    }
    return text + "]";
}

/// What a page that draws the filter itself needs: the shader's text with the glass's copies'
/// (as `[shader, copies]` in one JSON array would need escaping, the two are apart by a line
/// "//----").
inline std::string Shader() {
    return std::string(ShaderBody()) + "\n//----\n" + GlowBody();
}

inline std::string Text(JNIEnv* env, jstring text) {
    if (text == nullptr) {
        return {};
    }
    const char* chars = env->GetStringUTFChars(text, nullptr);
    std::string result = chars != nullptr ? chars : "";
    if (chars != nullptr) {
        env->ReleaseStringUTFChars(text, chars);
    }
    return result;
}

} // namespace Reader::Crt::Jni

#define READER_CRT_JNI(package)                                                                    \
    extern "C" {                                                                                   \
    JNIEXPORT jstring JNICALL Java_##package##_reader_ui_CrtNative_table(JNIEnv* env, jobject) {   \
        return env->NewStringUTF(Reader::Crt::Jni::Table().c_str());                               \
    }                                                                                              \
    JNIEXPORT void JNICALL Java_##package##_reader_ui_CrtNative_apply(JNIEnv* env, jobject,        \
                                                                      jstring text) {              \
        Reader::Crt::Deserialize(Reader::Crt::Jni::Text(env, text));                               \
    }                                                                                              \
    JNIEXPORT jstring JNICALL Java_##package##_reader_ui_CrtNative_values(JNIEnv* env, jobject) {  \
        return env->NewStringUTF(Reader::Crt::Serialize().c_str());                                \
    }                                                                                              \
    JNIEXPORT jstring JNICALL Java_##package##_reader_ui_CrtNative_fromOld(JNIEnv* env, jobject,   \
                                                                           jstring text) {         \
        return env->NewStringUTF(Reader::Crt::FromOld(Reader::Crt::Jni::Text(env, text)).c_str()); \
    }                                                                                              \
    JNIEXPORT jstring JNICALL Java_##package##_reader_ui_CrtNative_shader(JNIEnv* env, jobject) {  \
        return env->NewStringUTF(Reader::Crt::Jni::Shader().c_str());                              \
    }                                                                                              \
    JNIEXPORT jfloatArray JNICALL Java_##package##_reader_ui_CrtNative_pack(                       \
        JNIEnv* env, jobject, jstring text, jint sw, jint sh, jint ow, jint oh, jint lines,        \
        jboolean menu) {                                                                           \
        Reader::Crt::Picture picture;                                                              \
        picture.source_width = static_cast<float>(sw);                                             \
        picture.source_height = static_cast<float>(sh);                                            \
        picture.output_width = static_cast<float>(ow);                                             \
        picture.output_height = static_cast<float>(oh);                                            \
        float values[Reader::Crt::UniformFloats];                                                  \
        Reader::Crt::Pack(Reader::Crt::Read(Reader::Crt::Jni::Text(env, text)), picture,           \
                          {lines, menu == JNI_TRUE}, values);                                      \
        jfloatArray out = env->NewFloatArray(Reader::Crt::UniformFloats);                          \
        if (out != nullptr) {                                                                      \
            env->SetFloatArrayRegion(out, 0, Reader::Crt::UniformFloats, values);                  \
        }                                                                                          \
        return out;                                                                                \
    }                                                                                              \
    JNIEXPORT jfloatArray JNICALL Java_##package##_reader_ui_CrtNative_curve(                      \
        JNIEnv* env, jobject, jstring text, jboolean menu) {                                       \
        float values[2] = {0.f, 0.f};                                                              \
        const Reader::Crt::Values now = Reader::Crt::Read(Reader::Crt::Jni::Text(env, text));      \
        if (now[Reader::Crt::kScreen] >= 0.5f) {                                                   \
            Reader::Crt::Curve(now, menu == JNI_TRUE, values);                                     \
        }                                                                                          \
        jfloatArray out = env->NewFloatArray(2);                                                   \
        if (out != nullptr) {                                                                      \
            env->SetFloatArrayRegion(out, 0, 2, values);                                           \
        }                                                                                          \
        return out;                                                                                \
    }                                                                                              \
    JNIEXPORT jint JNICALL Java_##package##_reader_ui_CrtNative_revision(JNIEnv*, jobject) {       \
        return static_cast<jint>(Reader::Crt::Revision());                                         \
    }                                                                                              \
    }
