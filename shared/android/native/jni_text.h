// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Text between Java and C++. JNI's own "UTF" functions use a changed UTF-8 that is wrong for
// characters past U+FFFF (𠮟, emoji), so text crosses as UTF-16.

#include <jni.h>
#include <exception>
#include <string>
#include <string_view>
#include <vector>
#include "text/unicode.h"

namespace Jni {

inline std::u16string Units(JNIEnv* env, jstring text) {
    std::u16string units(text == nullptr ? 0 : static_cast<std::size_t>(env->GetStringLength(text)), u'\0');
    if (!units.empty()) {
        env->GetStringRegion(text, 0, static_cast<jsize>(units.size()), reinterpret_cast<jchar*>(units.data()));
    }
    return units;
}

inline std::string FromJava(JNIEnv* env, jstring text) {
    return Text::ToUtf8(Units(env, text));
}

inline jstring ToJava(JNIEnv* env, const std::u16string& units) {
    return env->NewString(reinterpret_cast<const jchar*>(units.data()), static_cast<jsize>(units.size()));
}

inline jstring ToJava(JNIEnv* env, std::string_view text) {
    return ToJava(env, Text::ToUtf16(text));
}

inline std::vector<std::string> FromJava(JNIEnv* env, jobjectArray texts) {
    std::vector<std::string> out;
    const jsize count = texts == nullptr ? 0 : env->GetArrayLength(texts);
    out.reserve(static_cast<std::size_t>(count));
    for (jsize i = 0; i < count; ++i) {
        const auto text = static_cast<jstring>(env->GetObjectArrayElement(texts, i));
        out.push_back(FromJava(env, text));
        env->DeleteLocalRef(text);
    }
    return out;
}

inline jobjectArray ToJava(JNIEnv* env, const std::vector<std::string>& texts) {
    const jobjectArray out = env->NewObjectArray(static_cast<jsize>(texts.size()), env->FindClass("java/lang/String"), nullptr);
    for (std::size_t i = 0; out != nullptr && i < texts.size(); ++i) {
        const jstring text = ToJava(env, texts[i]);
        env->SetObjectArrayElement(out, static_cast<jsize>(i), text);
        env->DeleteLocalRef(text);
    }
    return out;
}

/// A byte array as it is; a null one is empty.
inline std::string Bytes(JNIEnv* env, jbyteArray bytes) {
    std::string out(bytes == nullptr ? 0 : static_cast<std::size_t>(env->GetArrayLength(bytes)), '\0');
    if (!out.empty()) {
        env->GetByteArrayRegion(bytes, 0, static_cast<jsize>(out.size()), reinterpret_cast<jbyte*>(out.data()));
    }
    return out;
}

/// Runs `body`, and throws a C++ exception on as a Java one: one that left the bridge would end
/// the process.
template <typename Body>
auto Guarded(JNIEnv* env, Body&& body) -> decltype(body()) {
    try {
        return body();
    } catch (const std::exception& e) {
        env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), e.what());
    } catch (...) {
        env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), "an error in native code");
    }
    return decltype(body())();
}

} // namespace Jni
