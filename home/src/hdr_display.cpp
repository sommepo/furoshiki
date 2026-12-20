// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hdr_display.h"

#include <vector>
#include <QWidget>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_6.h>
#endif

namespace Home {

#ifdef _WIN32

namespace {

/// The system's paper white for the display of that name ("\\.\DISPLAY1"), or 0.
float WhiteOf(const wchar_t* device) {
    UINT32 path_count = 0, mode_count = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS) {
        return 0.f;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(path_count);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(mode_count);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr) != ERROR_SUCCESS) {
        return 0.f;
    }
    paths.resize(path_count);
    for (const DISPLAYCONFIG_PATH_INFO& path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
        name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        name.header.size = sizeof(name);
        name.header.adapterId = path.sourceInfo.adapterId;
        name.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&name.header) != ERROR_SUCCESS || wcscmp(name.viewGdiDeviceName, device) != 0) {
            continue;
        }
        // DISPLAYCONFIG_SDR_WHITE_LEVEL, which older headers leave out.
        struct {
            DISPLAYCONFIG_DEVICE_INFO_HEADER header;
            ULONG level; // thousandths of 80 nits
        } white{};
        white.header.type = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(11);
        white.header.size = sizeof(white);
        white.header.adapterId = path.targetInfo.adapterId;
        white.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&white.header) == ERROR_SUCCESS && white.level > 0) {
            return static_cast<float>(white.level) / 1000.f * 80.f;
        }
    }
    return 0.f;
}

} // namespace

HdrDisplay HdrDisplayOf(const QWidget* window) {
    HdrDisplay out;
    if (window == nullptr) {
        return out;
    }
    const HMONITOR monitor = MonitorFromWindow(reinterpret_cast<HWND>(window->window()->winId()), MONITOR_DEFAULTTONEAREST);
    // dxgi.dll by hand: the program starts without it.
    const HMODULE library = LoadLibraryW(L"dxgi.dll");
    if (library == nullptr) {
        return out;
    }
    using Create = HRESULT(WINAPI*)(REFIID, void**);
    const auto create = reinterpret_cast<Create>(reinterpret_cast<void*>(GetProcAddress(library, "CreateDXGIFactory1")));
    IDXGIFactory1* factory = nullptr;
    if (create != nullptr && SUCCEEDED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
        IDXGIAdapter1* adapter = nullptr;
        for (UINT a = 0; factory->EnumAdapters1(a, &adapter) == S_OK; ++a) {
            IDXGIOutput* output = nullptr;
            for (UINT o = 0; adapter->EnumOutputs(o, &output) == S_OK; ++o) {
                IDXGIOutput6* six = nullptr;
                if (SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput6), reinterpret_cast<void**>(&six)))) {
                    DXGI_OUTPUT_DESC1 desc{};
                    if (SUCCEEDED(six->GetDesc1(&desc)) && desc.Monitor == monitor) {
                        out.on = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
                        out.peak = desc.MaxLuminance;
                        if (const float white = WhiteOf(desc.DeviceName); white > 0.f) {
                            out.white = white;
                        }
                    }
                    six->Release();
                }
                output->Release();
            }
            adapter->Release();
        }
        factory->Release();
    }
    FreeLibrary(library);
    return out;
}

#else

HdrDisplay HdrDisplayOf(const QWidget*) {
    return {};
}

#endif

} // namespace Home
