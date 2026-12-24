// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The popup's page in WebView2, the Edge engine Windows 10 and 11 carry (Windows). The page
// tells the popup what it has to say with chrome.webview.postMessage. WebView2Loader.dll, which
// finds the installed engine, ships beside the program (Microsoft's WebView2 SDK, BSD licence)
// and is loaded when the first popup is made: without it, or without the engine, there is no
// web popup and the popup draws itself (the log says why).

#if defined(_WIN32)

#include <atomic>
#include <functional>
#include <utility>
#include <QDir>
#include <QPointer>
#include <QResizeEvent>
#include <QTimer>
#include <windows.h>
#include "WebView2.h"
#include "reader/qt/popup_web.h"

namespace ReaderUi {

namespace {

#include "reader/qt/popup_page.inc"

/// A COM object answering one of WebView2's callbacks with a function.
template <typename Interface, typename... Args>
class Callback final : public Interface {
public:
    explicit Callback(std::function<HRESULT(Args...)> call_) : call{std::move(call_)} {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, Iid())) {
            *object = static_cast<Interface*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return ++references;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references;
        if (left == 0) {
            delete this;
        }
        return left;
    }
    HRESULT STDMETHODCALLTYPE Invoke(Args... args) override {
        return call(args...);
    }

private:
    static REFIID Iid();
    std::atomic<ULONG> references{1};
    std::function<HRESULT(Args...)> call;
};

using EnvironmentDone =
    Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>;
using ControllerDone =
    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>;
using MessageHeard =
    Callback<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>;
using ProcessFailed = Callback<ICoreWebView2ProcessFailedEventHandler, ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*>;
using ScriptDone = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>;

template <>
REFIID EnvironmentDone::Iid() {
    return IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler;
}
template <>
REFIID ControllerDone::Iid() {
    return IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler;
}
template <>
REFIID MessageHeard::Iid() {
    return IID_ICoreWebView2WebMessageReceivedEventHandler;
}
template <>
REFIID Callback<ICoreWebView2FocusChangedEventHandler, ICoreWebView2Controller*, IUnknown*>::Iid() {
    return IID_ICoreWebView2FocusChangedEventHandler;
}
template <>
REFIID ProcessFailed::Iid() {
    return IID_ICoreWebView2ProcessFailedEventHandler;
}
template <>
REFIID ScriptDone::Iid() {
    return IID_ICoreWebView2ExecuteScriptCompletedHandler;
}

using CreateEnvironment = HRESULT(STDAPICALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                                   ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);

/// The loader's entry point, or nothing where the loader or the engine is missing.
CreateEnvironment Loader() {
    static const CreateEnvironment create = [] {
        HMODULE module = LoadLibraryW(L"WebView2Loader.dll");
        if (!module) {
            return CreateEnvironment{};
        }
        auto* function = GetProcAddress(module, "CreateCoreWebView2EnvironmentWithOptions");
        return reinterpret_cast<CreateEnvironment>(reinterpret_cast<void*>(function));
    }();
    return create;
}

class WebView2Popup : public PopupWeb {
public:
    WebView2Popup(QWidget* parent, const QString& data_folder) : PopupWeb(parent) {
        // The engine draws into a window of its own inside this one.
        setAttribute(Qt::WA_NativeWindow);
        setFocusPolicy(Qt::NoFocus);
        const HWND window = reinterpret_cast<HWND>(winId());
        QDir().mkpath(data_folder);
        const std::wstring folder = QDir::toNativeSeparators(data_folder).toStdWString();
        QPointer<WebView2Popup> self(this);
        auto* env_done = new EnvironmentDone([self, window](HRESULT result, ICoreWebView2Environment* environment) {
            if (!self) {
                return S_OK;
            }
            if (FAILED(result) || !environment) {
                self->Fail(QStringLiteral("no WebView2 engine (0x%1)").arg(static_cast<quint32>(result), 8, 16, QLatin1Char('0')));
                return result;
            }
            auto* ctrl_done = new ControllerDone([self](HRESULT made, ICoreWebView2Controller* made_controller) {
                if (!self) {
                    if (made_controller) {
                        made_controller->Close();
                    }
                    return S_OK;
                }
                if (SUCCEEDED(made) && made_controller) {
                    self->Start(made_controller);
                } else {
                    self->Fail(QStringLiteral("WebView2 could not make its view (0x%1)").arg(static_cast<quint32>(made), 8, 16, QLatin1Char('0')));
                }
                return made;
            });
            const HRESULT hr = environment->CreateCoreWebView2Controller(window, ctrl_done);
            ctrl_done->Release();
            return hr;
        });
        // A word's recording is played by the page once the program hands it over, also where
        // words are said as the popup opens: no press in the page is asked for first.
        if (qEnvironmentVariableIsEmpty("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS")) {
            qputenv("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", "--autoplay-policy=no-user-gesture-required");
        }
        // Without the WebView2 runtime the loader is there but the call fails at once, and its
        // handler is not called: the popup would stay an empty box.
        const HRESULT started = Loader()(nullptr, folder.c_str(), nullptr, env_done);
        env_done->Release();
        if (FAILED(started)) {
            QMetaObject::invokeMethod(
                this,
                [self, started] {
                    if (self) {
                        self->Fail(QStringLiteral("the WebView2 runtime is not installed or could not start (0x%1)")
                                       .arg(static_cast<quint32>(started), 8, 16, QLatin1Char('0')));
                    }
                },
                Qt::QueuedConnection);
            return;
        }
        // An engine that neither starts nor fails would leave the box empty too.
        QTimer::singleShot(StartLimitMs, this, [self] {
            if (self && !self->controller) {
                self->Fail(QStringLiteral("WebView2 did not start within %1 s").arg(StartLimitMs / 1000));
            }
        });
    }

    ~WebView2Popup() override {
        if (webview && has_message_token) {
            webview->remove_WebMessageReceived(message_token);
        }
        if (webview && has_ended_token) {
            webview->remove_ProcessFailed(ended_token);
        }
        if (controller && has_focus_token) {
            controller->remove_GotFocus(focus_token);
        }
        if (controller) {
            controller->Close();
            controller->Release();
        }
        if (webview) {
            webview->Release();
        }
    }

protected:
    void Run(const QString& script) override {
        if (webview) {
            const std::wstring text = script.toStdWString();
            webview->ExecuteScript(text.c_str(), nullptr);
        }
    }
    void resizeEvent(QResizeEvent*) override {
        Place();
    }

private:
    static constexpr int StartLimitMs = 15000;

    /// Gives up on the engine: the popup draws itself from now on, and the log says why.
    void Fail(const QString& why) {
        if (failed) {
            return;
        }
        failed = true;
        qWarning("popup: %s; the popup uses the simple look", qUtf8Printable(why));
        Received(QStringLiteral("{\"type\":\"failed\"}"));
    }

    void Start(ICoreWebView2Controller* made) {
        if (failed) {
            made->Close();
            return;
        }
        controller = made;
        controller->AddRef();
        controller->get_CoreWebView2(&webview);
        // See-through where the page draws nothing: a theme's rounded corners.
        ICoreWebView2Controller2* second = nullptr;
        if (SUCCEEDED(controller->QueryInterface(IID_ICoreWebView2Controller2,
                                                 reinterpret_cast<void**>(&second))) &&
            second) {
            second->put_DefaultBackgroundColor(COREWEBVIEW2_COLOR{0, 0, 0, 0});
            second->Release();
        }
        ICoreWebView2Settings* settings = nullptr;
        if (SUCCEEDED(webview->get_Settings(&settings)) && settings) {
            settings->put_AreDefaultContextMenusEnabled(FALSE);
            settings->put_AreDevToolsEnabled(FALSE);
            settings->put_IsStatusBarEnabled(FALSE);
            settings->put_IsZoomControlEnabled(FALSE);
            settings->Release();
        }
        // A click in the page gives it the keyboard; the game keeps the keyboard: it goes back to
        // the window under the popup at once.
        using FocusHeard = Callback<ICoreWebView2FocusChangedEventHandler, ICoreWebView2Controller*, IUnknown*>;
        QPointer<WebView2Popup> self(this);
        auto* focus_handler = new FocusHeard([self](ICoreWebView2Controller*, IUnknown*) {
            if (!self) {
                return S_OK;
            }
            QMetaObject::invokeMethod(
                self,
                [self] {
                    if (!self) {
                        return;
                    }
                    QWidget* popup = self->window();
                    QWidget* owner = popup ? popup->parentWidget() : nullptr;
                    // A page that is part of a window (a preview) gives it back to that window.
                    if (!owner && popup && popup != self && popup->windowType() == Qt::Window) {
                        owner = popup;
                    }
                    if (owner) {
                        QWidget* host = owner->window();
                        const Qt::WindowFlags f = host ? host->windowFlags() : Qt::WindowFlags{};
                        // Only return focus to a normal host window (such as an emulator window),
                        // not a floating or click-through overlay over an external game.
                        if (host && !(f & Qt::WindowTransparentForInput) && !(f & Qt::WindowDoesNotAcceptFocus)) {
                            const HWND game = reinterpret_cast<HWND>(host->winId());
                            SetForegroundWindow(game);
                            ::SetFocus(game);
                        }
                    }
                },
                Qt::QueuedConnection);
            return S_OK;
        });
        has_focus_token = SUCCEEDED(controller->add_GotFocus(focus_handler, &focus_token));
        focus_handler->Release();
        auto* msg_handler = new MessageHeard([self](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
            if (!self) {
                return S_OK;
            }
            LPWSTR text = nullptr;
            if (SUCCEEDED(args->TryGetWebMessageAsString(&text)) && text) {
                self->Received(QString::fromWCharArray(text));
                CoTaskMemFree(text);
            }
            return S_OK;
        });
        has_message_token = SUCCEEDED(webview->add_WebMessageReceived(msg_handler, &message_token));
        msg_handler->Release();
        // The engine's browser process or the page's own ended: the view is closed or shows an
        // error page. Its other processes (GPU, utility) come back by themselves.
        auto* ended_handler = new ProcessFailed([self](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) {
            COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
            if (self && SUCCEEDED(args->get_ProcessFailedKind(&kind)) &&
                (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED ||
                 kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED)) {
                self->Ended(kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED ? QStringLiteral("WebView2's browser")
                                                                                          : QStringLiteral("WebView2's page"));
            }
            return S_OK;
        });
        has_ended_token = SUCCEEDED(webview->add_ProcessFailed(ended_handler, &ended_token));
        ended_handler->Release();
        Place();
        controller->put_IsVisible(TRUE);
        const std::wstring page = QString::fromUtf8(PopupPage).toStdWString();
        webview->NavigateToString(page.c_str());
    }

    void Place() {
        if (!controller) {
            return;
        }
        const qreal ratio = devicePixelRatioF();
        const RECT bounds{0, 0, static_cast<LONG>(width() * ratio), static_cast<LONG>(height() * ratio)};
        controller->put_Bounds(bounds);
    }

    ICoreWebView2Controller* controller{};
    ICoreWebView2* webview{};
    EventRegistrationToken focus_token{};
    EventRegistrationToken message_token{};
    EventRegistrationToken ended_token{};
    bool has_focus_token{};
    bool has_message_token{};
    bool has_ended_token{};
    bool failed{};
};

} // namespace

PopupWeb* MakeWebView2(QWidget* parent, const QString& data_folder) {
    if (!Loader()) {
        return nullptr;
    }
    return new WebView2Popup(parent, data_folder);
}

} // namespace ReaderUi

#endif
