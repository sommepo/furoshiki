// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// ONNX Runtime loaded at run time from a library file, shared by the OCR engines' models
// (meiki_ocr.cpp, vocr_reader.cpp). Internal to shared/ocr.

#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "third_party/onnxruntime/onnxruntime_c_api.h"

namespace Ocr {

#ifdef _WIN32
inline std::wstring Wide(const std::string& utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), size);
    return out;
}
#endif

/// A whole file's bytes (a UTF-8 path, also on Windows); empty when it cannot be read.
inline std::string ReadFile(const std::string& path) {
#ifdef _WIN32
    std::FILE* file = _wfopen(Wide(path).c_str(), L"rb");
#else
    std::FILE* file = std::fopen(path.c_str(), "rb");
#endif
    if (!file) {
        return {};
    }
    std::string out;
    char block[1 << 16];
    for (size_t read; (read = std::fread(block, 1, sizeof block, file)) > 0;) {
        out.append(block, read);
    }
    std::fclose(file);
    return out;
}

inline std::string Join(const std::string& folder, const char* name) {
    if (folder.empty()) {
        return name;
    }
    const char last = folder.back();
    return folder + ((last == '/' || last == '\\') ? "" : "/") + name;
}

// ---- The runtime ----

class Runtime {
public:
    /// The runtime of that library, loaded once for the life of the process (a runtime is never
    /// unloaded: its threads may still be ending).
    static std::shared_ptr<Runtime> Load(const std::string& library, std::string* error) {
        static std::mutex lock;
        static std::map<std::string, std::shared_ptr<Runtime>> loaded;
        std::lock_guard guard(lock);
        if (auto found = loaded.find(library); found != loaded.end()) {
            return found->second;
        }
        auto runtime = std::shared_ptr<Runtime>(new Runtime());
        if (!runtime->Open(library, error)) {
            return nullptr;
        }
        loaded[library] = runtime;
        return runtime;
    }

    const OrtApi* api{};
    OrtEnv* env{};
    OrtAllocator* allocator{};
    OrtMemoryInfo* memory{};

    /// A call whose failure changes nothing: its status freed.
    void Drop(OrtStatus* status) const {
        if (status) {
            api->ReleaseStatus(status);
        }
    }

    /// The message of a failed call, the status freed; empty for success.
    std::string Failed(OrtStatus* status) const {
        if (!status) {
            return {};
        }
        std::string said = api->GetErrorMessage(status);
        api->ReleaseStatus(status);
        return said.empty() ? std::string("ONNX Runtime failed") : said;
    }

private:
    bool Open(const std::string& library, std::string* error) {
        using GetBase = const OrtApiBase*(ORT_API_CALL*)();
        GetBase get = nullptr;
#ifdef _WIN32
        // Its own folder is searched for what it needs. That search is only defined for a full
        // path, so a relative one is made full first (a relative one fails with error 448).
        const std::wstring wide = Wide(library);
        std::wstring full(MAX_PATH, L'\0');
        DWORD length = GetFullPathNameW(wide.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr);
        if (length >= full.size()) {
            full.resize(length);
            length = GetFullPathNameW(wide.c_str(), static_cast<DWORD>(full.size()), full.data(), nullptr);
        }
        full.resize(length > 0 && length < full.size() ? length : 0);
        if (full.empty()) {
            full = wide;
        }
        if (GetFileAttributesW(full.c_str()) == INVALID_FILE_ATTRIBUTES) {
            if (error) {
                *error = "couldn't load ONNX Runtime: " + library + " is not there";
            }
            return false;
        }
        HMODULE module = LoadLibraryExW(full.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!module) {
            const DWORD code = GetLastError();
            if (error) {
                *error = code == ERROR_MOD_NOT_FOUND
                             ? "couldn't load ONNX Runtime: a library it needs is missing (the Microsoft Visual C++ Redistributable)"
                             : "couldn't load ONNX Runtime (error " + std::to_string(code) + ")";
            }
            return false;
        }
        get = reinterpret_cast<GetBase>(reinterpret_cast<void*>(GetProcAddress(module, "OrtGetApiBase")));
#else
        void* module = dlopen(library.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!module) {
            if (error) {
                const char* why = dlerror();
                *error = std::string("couldn't load ONNX Runtime: ") + (why ? why : library.c_str());
            }
            return false;
        }
        get = reinterpret_cast<GetBase>(dlsym(module, "OrtGetApiBase"));
#endif
        if (!get) {
            if (error) {
                *error = "the file is not ONNX Runtime";
            }
            return false;
        }
        const OrtApiBase* base = get();
        api = base ? base->GetApi(ORT_API_VERSION) : nullptr;
        if (!api) {
            if (error) {
                *error = std::string("ONNX Runtime ") + (base ? base->GetVersionString() : "?") + " is older than this program needs";
            }
            return false;
        }
        std::string failed = Failed(api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "furoshiki-ocr", &env));
        if (failed.empty()) {
            failed = Failed(api->GetAllocatorWithDefaultOptions(&allocator));
        }
        if (failed.empty()) {
            failed = Failed(api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memory));
        }
        if (failed.empty()) {
            Drop(api->DisableTelemetryEvents(env));
        }
        if (!failed.empty() && error) {
            *error = failed;
        }
        return failed.empty();
    }
};

} // namespace Ocr
