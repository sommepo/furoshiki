// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#if defined(_WIN32)

#include <functional>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <QCoreApplication>
#include <QMetaObject>
#include <QObject>
#include <QPointer>

#include <windows.h>
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
}

#include "reader/desktop/steam_bridge.h"

namespace ReaderUi {

/// Looks for the Steam Controller among the computer's input devices, on a thread of its own:
/// asking every device what it is takes about a third of a second with fifty of them, and one
/// that sleeps can hold up its answer for seconds.
class HidLook {
public:
    struct Found {
        std::wstring path;
        HANDLE device{INVALID_HANDLE_VALUE}; ///< Open; whoever takes it closes it
    };
    /// On the program's thread: what was found, and whether `allowed` let the look happen.
    using Take = std::function<void(std::vector<Found> found, bool allowed)>;

    /// `access`: what the devices are opened for. `allowed`, where given, is asked on the look's
    /// thread before any device is. `owner` lives on the program's thread; nothing is given once
    /// it is gone.
    HidLook(QObject* owner, DWORD access, Take take, std::function<bool()> allowed = {})
        : owner{owner}, access{access}, take{std::move(take)}, allowed{std::move(allowed)} {}

    /// Starts a look; does nothing while one is under way. `have`: the paths already open.
    void Start(std::set<std::wstring> have) {
        if (state->busy) {
            return;
        }
        state->busy = true;
        std::thread([state = state, owner = owner, access = access, take = take, allowed = allowed, have = std::move(have)] {
            const bool may = !allowed || allowed();
            std::vector<Found> found;
            if (may) {
                found = Look(have, state->others, access);
            }
            const auto close = [](const std::vector<Found>& devices) {
                for (const Found& each : devices) {
                    CloseHandle(each.device);
                }
            };
            QCoreApplication* const app = QCoreApplication::instance();
            if (app == nullptr) {
                close(found);
                return;
            }
            QMetaObject::invokeMethod(app, [state, owner, take, found, may, close] {
                state->busy = false;
                if (owner) {
                    take(found, may);
                } else {
                    close(found);
                }
            }, Qt::QueuedConnection);
        }).detach();
    }

private:
    struct State {
        bool busy{}; ///< The program's thread's alone
        /// Devices that are not the controller: not opened again at each look. Opening one can
        /// wake it or hold up its driver. The look's thread's alone, and there is one at a time.
        std::set<std::wstring> others;
    };

    static std::vector<Found> Look(const std::set<std::wstring>& have, std::set<std::wstring>& others, DWORD access) {
        std::vector<Found> found;
        GUID hid;
        HidD_GetHidGuid(&hid);
        const HDEVINFO set = SetupDiGetClassDevsW(&hid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (set == INVALID_HANDLE_VALUE) {
            return found;
        }
        SP_DEVICE_INTERFACE_DATA item{};
        item.cbSize = sizeof(item);
        std::set<std::wstring> present;
        for (DWORD index = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &hid, index, &item); ++index) {
            DWORD needed = 0;
            SetupDiGetDeviceInterfaceDetailW(set, &item, nullptr, 0, &needed, nullptr);
            if (needed == 0) {
                continue;
            }
            std::vector<char> buffer(needed);
            auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
            if (!SetupDiGetDeviceInterfaceDetailW(set, &item, detail, needed, nullptr, nullptr)) {
                continue;
            }
            const std::wstring path = detail->DevicePath;
            present.insert(path);
            if (have.count(path) != 0 || others.count(path) != 0) {
                continue;
            }
            const HANDLE device = CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                              OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
            if (device == INVALID_HANDLE_VALUE) {
                if (GetLastError() == ERROR_ACCESS_DENIED) {
                    others.insert(path); // the system's own: a keyboard, a mouse
                }
                continue;
            }
            HIDD_ATTRIBUTES attributes{};
            attributes.Size = sizeof(attributes);
            bool ours = false;
            if (HidD_GetAttributes(device, &attributes) && attributes.VendorID == ReaderApp::SteamBridge::ValveVendor) {
                for (const unsigned product : ReaderApp::SteamBridge::ValveProducts) {
                    ours = ours || attributes.ProductID == product;
                }
            }
            if (ours) {
                found.push_back({path, device});
            } else {
                CloseHandle(device);
                others.insert(path);
            }
        }
        SetupDiDestroyDeviceInfoList(set);
        std::erase_if(others, [&](const std::wstring& path) { return present.count(path) == 0; });
        return found;
    }

    QPointer<QObject> owner;
    DWORD access;
    Take take;
    std::function<bool()> allowed;
    std::shared_ptr<State> state = std::make_shared<State>();
};

} // namespace ReaderUi

#endif
