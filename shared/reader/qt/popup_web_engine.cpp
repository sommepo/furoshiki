// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The popup's page in Qt WebEngine (Linux). The page tells the popup what it has to say by
// writing it to its console ("reader:" and the message's JSON), which the page here reads.

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <type_traits>
#include <utility>
#include <QGuiApplication>
#include <QLibrary>
#include <QResizeEvent>
#include <QScreen>
#include <QWebEnginePage>
#include <QWebEngineSettings>
#include <QWebEngineView>
#if QT_CONFIG(xcb) && __has_include(<xcb/xcb.h>)
#define READER_POPUP_XCB
#include <xcb/xcb.h>
#endif
#include "reader/qt/popup_web.h"

namespace ReaderUi {

namespace {

#include "reader/qt/popup_page.inc"

#if defined(READER_POPUP_XCB)
xcb_connection_t* Display() {
    auto* x11 = qApp->nativeInterface<QNativeInterface::QX11Application>();
    return x11 != nullptr ? x11->connection() : nullptr;
}

/// The few calls needed of libxcb and libxcb-shape, which Qt's own X11 plugin has loaded.
struct XcbCalls {
    decltype(&xcb_intern_atom) intern_atom{};
    decltype(&xcb_intern_atom_reply) intern_atom_reply{};
    decltype(&xcb_get_selection_owner) get_selection_owner{};
    decltype(&xcb_get_selection_owner_reply) get_selection_owner_reply{};
    decltype(&xcb_flush) flush{};
    /// xcb_shape_rectangles: operation, kind, ordering, window, x, y, count, rectangles.
    xcb_void_cookie_t (*shape_rectangles)(xcb_connection_t*, uint8_t, uint8_t, uint8_t, xcb_window_t, int16_t, int16_t,
                                          uint32_t, const xcb_rectangle_t*){};

    [[nodiscard]] bool All() const {
        return intern_atom != nullptr && intern_atom_reply != nullptr && get_selection_owner != nullptr &&
               get_selection_owner_reply != nullptr && flush != nullptr && shape_rectangles != nullptr;
    }
    static const XcbCalls& Get() {
        static const XcbCalls calls = [] {
            XcbCalls made;
            static QLibrary xcb(QStringLiteral("xcb"), 1);
            static QLibrary shape(QStringLiteral("xcb-shape"), 0);
            const auto find = [](QLibrary& library, const char* name, auto& call) {
                call = reinterpret_cast<std::remove_reference_t<decltype(call)>>(library.resolve(name));
            };
            find(xcb, "xcb_intern_atom", made.intern_atom);
            find(xcb, "xcb_intern_atom_reply", made.intern_atom_reply);
            find(xcb, "xcb_get_selection_owner", made.get_selection_owner);
            find(xcb, "xcb_get_selection_owner_reply", made.get_selection_owner_reply);
            find(xcb, "xcb_flush", made.flush);
            find(shape, "xcb_shape_rectangles", made.shape_rectangles);
            return made;
        }();
        return calls;
    }
};

/// Windows are blended here: a see-through one over the game would be black otherwise.
bool Blended(xcb_connection_t* display) {
    const XcbCalls& x = XcbCalls::Get();
    const QByteArray name = "_NET_WM_CM_S0";
    auto* atom = x.intern_atom_reply(display, x.intern_atom(display, 1, static_cast<uint16_t>(name.size()), name.constData()), nullptr);
    const xcb_atom_t selection = atom != nullptr ? atom->atom : XCB_ATOM_NONE;
    std::free(atom);
    if (selection == XCB_ATOM_NONE) {
        return false;
    }
    auto* owner = x.get_selection_owner_reply(display, x.get_selection_owner(display, selection), nullptr);
    const bool owned = owner != nullptr && owner->owner != XCB_WINDOW_NONE;
    std::free(owner);
    return owned;
}
#endif

class ConsolePage : public QWebEnginePage {
public:
    ConsolePage(QObject* parent, std::function<void(const QString&)> heard_)
        : QWebEnginePage(parent), heard{std::move(heard_)} {}

protected:
    void javaScriptConsoleMessage(JavaScriptConsoleMessageLevel, const QString& message, int,
                                  const QString&) override {
        if (message.startsWith(QStringLiteral("reader:"))) {
            heard(message.mid(7));
        }
    }
    // A link in a dictionary's text does not take the popup away.
    bool acceptNavigationRequest(const QUrl&, NavigationType type, bool) override {
        return type == NavigationTypeTyped || type == NavigationTypeOther;
    }

private:
    std::function<void(const QString&)> heard;
};

double ScreenRate(const QWidget* window) {
    const QScreen* screen = window != nullptr ? window->screen() : nullptr;
    screen = screen != nullptr ? screen : QGuiApplication::primaryScreen();
    return screen != nullptr ? screen->refreshRate() : 60;
}

/// The engine was started without its limit of 60 frames a second.
bool Unlimited() {
    static const bool unlimited = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS").contains("--disable-frame-rate-limit");
    return unlimited;
}

class WebEnginePopup : public PopupWeb {
public:
    explicit WebEnginePopup(QWidget* parent) : PopupWeb(parent), view{new QWebEngineView(this)} {
        auto* page = new ConsolePage(view, [this](const QString& text) { Received(text); });
        page->setBackgroundColor(Qt::transparent);
        // A word's recording is played once the program hands it over, without a press in the page.
        page->settings()->setAttribute(QWebEngineSettings::PlaybackRequiresUserGesture, false);
        connect(page, &QWebEnginePage::renderProcessTerminated, this,
                [this](QWebEnginePage::RenderProcessTerminationStatus status, int code) {
                    Ended(QStringLiteral("status %1, exit code %2").arg(static_cast<int>(status)).arg(code));
                });
        view->setPage(page);
        view->setContextMenuPolicy(Qt::NoContextMenu);
        // Never the keyboard: the game keeps it.
        view->setFocusPolicy(Qt::NoFocus);
        setFocusPolicy(Qt::NoFocus);
        page->setHtml(QString::fromUtf8(PopupPage), QUrl(QStringLiteral("https://popup.reader/")));
    }

    [[nodiscard]] bool CanCoverGame() const override {
        return Covers();
    }
    static bool Covers() {
#if defined(READER_POPUP_XCB)
        static const bool can = [] {
            // READER_POPUP_LAYER=0: a window of the popup's own size, moved and resized with it.
            const QByteArray set = qgetenv("READER_POPUP_LAYER");
            xcb_connection_t* display = Display();
            if (set == "0" || display == nullptr || !XcbCalls::Get().All()) {
                return false;
            }
            // gamescope, which the layer over the game is made for with this one, always blends.
            return set == "1" || qEnvironmentVariableIntValue("READER_OVERLAY_UNMANAGED") != 0 || Blended(display);
        }();
        return can;
#else
        return false;
#endif
    }
    [[nodiscard]] int FrameRate() const override {
        return Unlimited() ? std::max(30, qRound(ScreenRate(window()))) : 0;
    }
    void SetInputArea(QWidget* window, const QRect& area) override {
#if defined(READER_POPUP_XCB)
        xcb_connection_t* display = Display();
        if (display == nullptr || !XcbCalls::Get().All()) {
            return;
        }
        const double ratio = window->devicePixelRatioF();
        const QRect part = QRectF(area.x() * ratio, area.y() * ratio, area.width() * ratio, area.height() * ratio).toAlignedRect();
        const xcb_rectangle_t box{static_cast<int16_t>(part.x()), static_cast<int16_t>(part.y()),
                                  static_cast<uint16_t>(part.width()), static_cast<uint16_t>(part.height())};
        constexpr uint8_t Set = 0, Input = 2; // XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT
        XcbCalls::Get().shape_rectangles(display, Set, Input, XCB_CLIP_ORDERING_UNSORTED,
                                         static_cast<xcb_window_t>(window->winId()), 0, 0, area.isEmpty() ? 0 : 1, &box);
        XcbCalls::Get().flush(display);
#else
        Q_UNUSED(window);
        Q_UNUSED(area);
#endif
    }

protected:
    void Run(const QString& script) override {
        view->page()->runJavaScript(script);
    }
    void resizeEvent(QResizeEvent* event) override {
        view->setGeometry(QRect(QPoint(0, 0), event->size()));
    }

private:
    QWebEngineView* view;
};

} // namespace

PopupWeb* MakeWebEngine(QWidget* parent) {
    // Drawn without the GPU: a popup is small, the game has the GPU, and without GL (a machine
    // whose drivers WebEngine cannot use) its GPU process would take the whole program down.
    // Read when the first page is made; whoever sets the flags has the last word.
    if (qEnvironmentVariableIsEmpty("QTWEBENGINE_CHROMIUM_FLAGS")) {
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS", "--disable-gpu --disable-gpu-compositing");
    }
    // A screen faster than the engine's 60 frames a second, where the GPU draws: the limit goes, and
    // the page keeps the screen's pace (FrameRate). A window of the popup's own size keeps the limit.
    const QByteArray flags = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS");
    if (WebEnginePopup::Covers() && !flags.contains("--disable-gpu") && !flags.contains("--disable-frame-rate-limit") &&
        ScreenRate(parent) > 65) {
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS", flags + " --disable-frame-rate-limit");
    }
    auto* popup = new WebEnginePopup(parent);
    if (const int rate = popup->FrameRate(); rate > 0) {
        popup->Call(QStringLiteral("Reader.pace(%1)").arg(rate));
    }
    return popup;
}

} // namespace ReaderUi
