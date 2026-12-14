// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "one_ocr.h"

#include <algorithm>
#include <cwchar>
#include <mutex>
#include <vector>

#include "native_library.h"

namespace Ocr {

const char* const OneOcr::Files[3] = {"oneocr.dll", "oneocr.onemodel", "onnxruntime.dll"};

#ifndef _WIN32

std::string OneOcr::SnippingToolFolder() {
    return {};
}

bool OneOcr::CopyFromSnippingTool(const std::string&, std::string* error) {
    if (error) {
        *error = "OneOCR is part of Windows 11";
    }
    return false;
}

std::unique_ptr<OneOcr> OneOcr::Open(const std::string&, std::string* error) {
    if (error) {
        *error = "OneOCR is part of Windows 11";
    }
    return nullptr;
}

OneOcr::~OneOcr() = default;

std::vector<Line> OneOcr::Read(const Picture&, std::string*) {
    return {};
}

#else

namespace {

struct Image {
    int32_t type;
    int32_t width;
    int32_t height;
    int32_t reserved;
    int64_t step;
    const uint8_t* data;
};

struct Quad {
    float x1, y1, x2, y2, x3, y3, x4, y4;
};

constexpr int32_t Bgra = 3;
constexpr int SmallestSide = 50;
constexpr int LargestSide = 10000;
// The model's key, as the Snipping Tool opens it.
constexpr char ModelKey[] = "kj)TGtrK>f]b[Piow.gU+nC@s\"\"\"\"\"\"4";

struct Api {
    int64_t (*CreateOcrInitOptions)(int64_t*);
    int64_t (*OcrInitOptionsSetUseModelDelayLoad)(int64_t, char);
    int64_t (*CreateOcrPipeline)(const char*, const char*, int64_t, int64_t*);
    int64_t (*CreateOcrProcessOptions)(int64_t*);
    int64_t (*OcrProcessOptionsSetMaxRecognitionLineCount)(int64_t, int64_t);
    int64_t (*RunOcrPipeline)(int64_t, const Image*, int64_t, int64_t*);
    int64_t (*GetOcrLineCount)(int64_t, int64_t*);
    int64_t (*GetOcrLine)(int64_t, int64_t, int64_t*);
    int64_t (*GetOcrLineBoundingBox)(int64_t, const Quad**);
    int64_t (*GetOcrLineWordCount)(int64_t, int64_t*);
    int64_t (*GetOcrWord)(int64_t, int64_t, int64_t*);
    int64_t (*GetOcrWordContent)(int64_t, const char**);
    int64_t (*GetOcrWordBoundingBox)(int64_t, const Quad**);
    int64_t (*GetOcrWordConfidence)(int64_t, float*);
    void (*ReleaseOcrResult)(int64_t);
    void (*ReleaseOcrPipeline)(int64_t);
    void (*ReleaseOcrProcessOptions)(int64_t);
};

std::mutex lock;
Api* api{};
std::string api_folder;

std::string Join(const std::string& folder, const char* name) {
    std::string path = folder;
    if (!path.empty() && path.back() != '\\' && path.back() != '/') {
        path += '\\';
    }
    return path + name;
}

std::string Narrow(const std::wstring& wide) {
    if (wide.empty()) {
        return {};
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), size, nullptr, nullptr);
    return out;
}

template <typename T>
bool Bind(void* library, const char* name, T& slot) {
    slot = Native::Symbol<T>(library, name);
    return slot != nullptr;
}

bool Load(const std::string& folder, std::string* error) {
    if (api) {
        if (api_folder != folder && error) {
            *error = "OneOCR was loaded from another folder: start Furoshiki again";
        }
        return api_folder == folder;
    }
    // oneocr.dll takes the ONNX Runtime already in the process by its name, which is meikiocr's
    // where that was read with in this run: the two versions do not mix.
    if (HMODULE runtime = GetModuleHandleW(L"onnxruntime.dll")) {
        wchar_t path[MAX_PATH * 2] = {};
        GetModuleFileNameW(runtime, path, MAX_PATH * 2);
        std::wstring there(path);
        const std::wstring own = Native::WidePath(Join(folder, "onnxruntime.dll"));
        if (_wcsicmp(there.c_str(), own.c_str()) != 0) {
            if (error) {
                *error = "OneOCR can't start after meikiocr read in this run: start Furoshiki again";
            }
            return false;
        }
    }
    void* library = Native::Open(Join(folder, "oneocr.dll"), "OneOCR", error);
    if (!library) {
        return false;
    }
    auto* made = new Api{};
    const bool ok = Bind(library, "CreateOcrInitOptions", made->CreateOcrInitOptions) &&
                    Bind(library, "OcrInitOptionsSetUseModelDelayLoad", made->OcrInitOptionsSetUseModelDelayLoad) &&
                    Bind(library, "CreateOcrPipeline", made->CreateOcrPipeline) &&
                    Bind(library, "CreateOcrProcessOptions", made->CreateOcrProcessOptions) &&
                    Bind(library, "OcrProcessOptionsSetMaxRecognitionLineCount", made->OcrProcessOptionsSetMaxRecognitionLineCount) &&
                    Bind(library, "RunOcrPipeline", made->RunOcrPipeline) && Bind(library, "GetOcrLineCount", made->GetOcrLineCount) &&
                    Bind(library, "GetOcrLine", made->GetOcrLine) && Bind(library, "GetOcrLineBoundingBox", made->GetOcrLineBoundingBox) &&
                    Bind(library, "GetOcrLineWordCount", made->GetOcrLineWordCount) && Bind(library, "GetOcrWord", made->GetOcrWord) &&
                    Bind(library, "GetOcrWordContent", made->GetOcrWordContent) &&
                    Bind(library, "GetOcrWordBoundingBox", made->GetOcrWordBoundingBox) &&
                    Bind(library, "GetOcrWordConfidence", made->GetOcrWordConfidence) &&
                    Bind(library, "ReleaseOcrResult", made->ReleaseOcrResult) &&
                    Bind(library, "ReleaseOcrPipeline", made->ReleaseOcrPipeline) &&
                    Bind(library, "ReleaseOcrProcessOptions", made->ReleaseOcrProcessOptions);
    if (!ok) {
        delete made;
        if (error) {
            *error = "this oneocr.dll is not the one Furoshiki knows: copy it from the Snipping Tool again";
        }
        return false;
    }
    api = made;
    api_folder = folder;
    return true;
}

} // namespace

std::string OneOcr::SnippingToolFolder() {
    using ByFamily = LONG(WINAPI*)(PCWSTR, UINT32*, PWSTR*, UINT32*, WCHAR*);
    using PathOf = LONG(WINAPI*)(PCWSTR, UINT32*, PWSTR);
    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    auto by_family = reinterpret_cast<ByFamily>(reinterpret_cast<void*>(GetProcAddress(kernel, "GetPackagesByPackageFamily")));
    auto path_of = reinterpret_cast<PathOf>(reinterpret_cast<void*>(GetProcAddress(kernel, "GetPackagePathByFullName")));
    if (!by_family || !path_of) {
        return {};
    }
    const wchar_t* family = L"Microsoft.ScreenSketch_8wekyb3d8bbwe";
    UINT32 count = 0, length = 0;
    if (by_family(family, &count, nullptr, &length, nullptr) != ERROR_INSUFFICIENT_BUFFER || count == 0) {
        return {};
    }
    std::vector<PWSTR> names(count);
    std::vector<WCHAR> buffer(length);
    if (by_family(family, &count, names.data(), &length, buffer.data()) != ERROR_SUCCESS) {
        return {};
    }
    for (UINT32 i = 0; i < count; ++i) {
        UINT32 size = 0;
        if (path_of(names[i], &size, nullptr) != ERROR_INSUFFICIENT_BUFFER) {
            continue;
        }
        std::wstring path(size, L'\0');
        if (path_of(names[i], &size, path.data()) != ERROR_SUCCESS) {
            continue;
        }
        path.resize(wcslen(path.c_str()));
        const std::string folder = Join(Narrow(path), "SnippingTool");
        if (GetFileAttributesW(Native::WidePath(Join(folder, "oneocr.dll")).c_str()) != INVALID_FILE_ATTRIBUTES) {
            return folder;
        }
    }
    return {};
}

bool OneOcr::CopyFromSnippingTool(const std::string& folder, std::string* error) {
    const std::string from = SnippingToolFolder();
    if (from.empty()) {
        if (error) {
            *error = "Couldn't find OneOCR: it comes with the Snipping Tool of Windows 11. Update the Snipping Tool in the Microsoft Store and try again";
        }
        return false;
    }
    CreateDirectoryW(Native::WidePath(folder).c_str(), nullptr);
    for (const char* name : Files) {
        if (!CopyFileW(Native::WidePath(Join(from, name)).c_str(), Native::WidePath(Join(folder, name)).c_str(), FALSE)) {
            if (error) {
                *error = std::string("Couldn't copy ") + name + " from the Snipping Tool (error " + std::to_string(GetLastError()) + ")";
            }
            return false;
        }
    }
    return true;
}

std::unique_ptr<OneOcr> OneOcr::Open(const std::string& folder, std::string* error) {
    std::lock_guard guard(lock);
    if (!Load(folder, error)) {
        return nullptr;
    }
    int64_t init = 0;
    if (api->CreateOcrInitOptions(&init) != 0 || api->OcrInitOptionsSetUseModelDelayLoad(init, 0) != 0) {
        if (error) {
            *error = "OneOCR didn't start";
        }
        return nullptr;
    }
    auto engine = std::unique_ptr<OneOcr>(new OneOcr());
    const std::string model = Join(folder, "oneocr.onemodel");
    const int64_t made = api->CreateOcrPipeline(model.c_str(), ModelKey, init, &engine->pipeline);
    if (made != 0) {
        if (error) {
            *error = "OneOCR couldn't open its model (code " + std::to_string(made) + "): copy it from the Snipping Tool again";
        }
        return nullptr;
    }
    if (api->CreateOcrProcessOptions(&engine->process_options) != 0) {
        if (error) {
            *error = "OneOCR didn't start";
        }
        return nullptr;
    }
    api->OcrProcessOptionsSetMaxRecognitionLineCount(engine->process_options, 1000);
    return engine;
}

OneOcr::~OneOcr() {
    if (api) {
        if (process_options) {
            api->ReleaseOcrProcessOptions(process_options);
        }
        if (pipeline) {
            api->ReleaseOcrPipeline(pipeline);
        }
    }
}

std::vector<Line> OneOcr::Read(const Picture& picture, std::string* error) {
    std::vector<Line> out;
    if (!api || picture.width <= 0 || picture.height <= 0) {
        return out;
    }
    if (picture.width > LargestSide || picture.height > LargestSide) {
        if (error) {
            *error = "the picture is too large for OneOCR";
        }
        return out;
    }
    // At least 50 pixels a side: a smaller picture is set in a frame of its corner's colour.
    const int width = std::max(picture.width, SmallestSide);
    const int height = std::max(picture.height, SmallestSide);
    std::vector<uint32_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height), picture.At(0, 0) | 0xFF000000u);
    for (int y = 0; y < picture.height; ++y) {
        for (int x = 0; x < picture.width; ++x) {
            pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] = picture.At(x, y) | 0xFF000000u;
        }
    }
    const Image image{Bgra, width, height, 0, static_cast<int64_t>(width) * 4, reinterpret_cast<const uint8_t*>(pixels.data())};
    int64_t result = 0;
    if (api->RunOcrPipeline(pipeline, &image, process_options, &result) != 0) {
        if (error) {
            *error = "OneOCR couldn't read the picture";
        }
        return out;
    }
    int64_t lines = 0;
    api->GetOcrLineCount(result, &lines);
    for (int64_t i = 0; i < lines; ++i) {
        int64_t line = 0;
        if (api->GetOcrLine(result, i, &line) != 0) {
            continue;
        }
        Line made;
        const Quad* box = nullptr;
        if (api->GetOcrLineBoundingBox(line, &box) == 0 && box) {
            const float w = std::max({box->x1, box->x2, box->x3, box->x4}) - std::min({box->x1, box->x2, box->x3, box->x4});
            const float h = std::max({box->y1, box->y2, box->y3, box->y4}) - std::min({box->y1, box->y2, box->y3, box->y4});
            made.upright = h > w * 1.5f;
        }
        int64_t words = 0;
        api->GetOcrLineWordCount(line, &words);
        for (int64_t k = 0; k < words; ++k) {
            int64_t word = 0;
            const char* text = nullptr;
            const Quad* place = nullptr;
            if (api->GetOcrWord(line, k, &word) != 0 || api->GetOcrWordContent(word, &text) != 0 || !text ||
                api->GetOcrWordBoundingBox(word, &place) != 0 || !place) {
                continue;
            }
            float confidence = 1.0f;
            api->GetOcrWordConfidence(word, &confidence);
            const double left = std::min({place->x1, place->x2, place->x3, place->x4});
            const double right = std::max({place->x1, place->x2, place->x3, place->x4});
            const double top = std::min({place->y1, place->y2, place->y3, place->y4});
            const double bottom = std::max({place->y1, place->y2, place->y3, place->y4});
            ShareBox(Utf32(text), std::min<double>(left, picture.width), std::min<double>(top, picture.height),
                     std::min<double>(right, picture.width), std::min<double>(bottom, picture.height), made.upright, confidence,
                     made.glyphs);
        }
        if (!made.glyphs.empty()) {
            out.push_back(std::move(made));
        }
    }
    api->ReleaseOcrResult(result);
    std::stable_sort(out.begin(), out.end(), [](const Line& a, const Line& b) {
        if (a.upright && b.upright) {
            return a.glyphs.front().right > b.glyphs.front().right;
        }
        return a.glyphs.front().top < b.glyphs.front().top;
    });
    return out;
}

#endif

} // namespace Ocr
