// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A library of another program loaded at run time by its full path, its own folder searched for
// what it needs, never unloaded (its threads may still be running at the end). For the Screen AI
// and OneOCR engines. Internal to shared/ocr.

#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace Ocr::Native {

#ifdef _WIN32
inline std::wstring WidePath(const std::string& utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), size);
    std::wstring full(MAX_PATH, L'\0');
    DWORD length = GetFullPathNameW(out.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr);
    if (length >= full.size()) {
        full.resize(length);
        length = GetFullPathNameW(out.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr);
    }
    if (length == 0 || length >= full.size()) {
        return out;
    }
    full.resize(length);
    return full;
}
#endif

/// The library at `path`, or null with `error` set ("couldn't load NAME …"). `lazy`: functions it
/// takes from its host are bound when first called (off Windows), for a library that names one of
/// its host's functions on a path the program never takes.
inline void* Open(const std::string& path, const std::string& name, std::string* error, bool lazy = false) {
#ifdef _WIN32
    (void)lazy;
    const std::wstring wide = WidePath(path);
    if (GetFileAttributesW(wide.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (error) {
            *error = "couldn't load " + name + ": " + path + " is not there";
        }
        return nullptr;
    }
    HMODULE module = LoadLibraryExW(wide.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module && error) {
        *error = "couldn't load " + name + " (error " + std::to_string(GetLastError()) + ")";
    }
    return reinterpret_cast<void*>(module);
#else
    void* module = dlopen(path.c_str(), (lazy ? RTLD_LAZY : RTLD_NOW) | RTLD_LOCAL);
    if (!module && error) {
        const char* why = dlerror();
        *error = "couldn't load " + name + ": " + (why ? why : path.c_str());
    }
    return module;
#endif
}

template <typename Function>
Function Symbol(void* library, const char* name) {
#ifdef _WIN32
    return reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(library), name)));
#else
    return reinterpret_cast<Function>(dlsym(library, name));
#endif
}

} // namespace Ocr::Native
