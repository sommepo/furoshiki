// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "x11_windows.h"

#ifdef HOME_X11
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <xcb/xcb.h>
#include <QByteArray>
#include <QDateTime>
#endif

namespace Home::X11 {

#ifdef HOME_X11
namespace {

struct Display {
    xcb_connection_t* connection{};
    xcb_window_t root{};
    xcb_atom_t title{}, utf8{}, pid{}, managed{}, gamescope{}, app{}, style{}, steam{};
    qint64 tried{};
};

xcb_atom_t Atom(xcb_connection_t* connection, const char* name, bool only_if_there = false) {
    xcb_intern_atom_reply_t* reply =
        xcb_intern_atom_reply(connection, xcb_intern_atom(connection, only_if_there ? 1 : 0, static_cast<uint16_t>(strlen(name)), name), nullptr);
    const xcb_atom_t atom = reply != nullptr ? reply->atom : static_cast<xcb_atom_t>(XCB_ATOM_NONE);
    free(reply);
    return atom;
}

/// The display DISPLAY names, connected once and again after it was lost (asked for at most
/// every three seconds while there is none).
Display* Open() {
    static Display display;
    if (display.connection != nullptr) {
        if (xcb_connection_has_error(display.connection) == 0) {
            // Nothing is listened for here: what the display sent meanwhile (an error for a
            // window that closed) is thrown away.
            while (xcb_generic_event_t* sent = xcb_poll_for_event(display.connection)) {
                free(sent);
            }
            return &display;
        }
        xcb_disconnect(display.connection);
        display.connection = nullptr;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - display.tried < 3000 || qEnvironmentVariableIsEmpty("DISPLAY")) {
        return nullptr;
    }
    display.tried = now;
    int number = 0;
    xcb_connection_t* connection = xcb_connect(nullptr, &number);
    if (xcb_connection_has_error(connection) != 0) {
        xcb_disconnect(connection);
        return nullptr;
    }
    xcb_screen_iterator_t screens = xcb_setup_roots_iterator(xcb_get_setup(connection));
    for (int i = 0; i < number && screens.rem > 1; ++i) {
        xcb_screen_next(&screens);
    }
    if (screens.rem <= 0 || screens.data == nullptr) {
        xcb_disconnect(connection);
        return nullptr;
    }
    display.connection = connection;
    display.root = screens.data->root;
    display.title = Atom(connection, "_NET_WM_NAME");
    display.utf8 = Atom(connection, "UTF8_STRING");
    display.pid = Atom(connection, "_NET_WM_PID");
    display.managed = Atom(connection, "_NET_CLIENT_LIST_STACKING");
    // gamescope names this when it starts, and nothing else does: there only on its displays.
    display.gamescope = Atom(connection, "GAMESCOPE_EXTERNAL_OVERLAY", true);
    if (display.gamescope != XCB_ATOM_NONE) {
        display.app = Atom(connection, "STEAM_GAME");
        display.style = Atom(connection, "_WINE_HWND_EXSTYLE");
        display.steam = Atom(connection, "GAMESCOPECTRL_BASELAYER_APPID");
    }
    return &display;
}

QByteArray Property(xcb_connection_t* connection, xcb_get_property_cookie_t asked, xcb_atom_t* type = nullptr) {
    xcb_get_property_reply_t* reply = xcb_get_property_reply(connection, asked, nullptr);
    QByteArray value;
    if (reply != nullptr) {
        value = QByteArray(static_cast<const char*>(xcb_get_property_value(reply)), xcb_get_property_value_length(reply));
        if (type != nullptr) {
            *type = reply->type;
        }
        free(reply);
    }
    return value;
}

struct Asked {
    xcb_window_t id{};
    xcb_get_window_attributes_cookie_t attributes{};
    xcb_get_geometry_cookie_t geometry{};
    xcb_translate_coordinates_cookie_t corner{};
    xcb_get_property_cookie_t title{}, old_title{}, program{}, pid{};
};

/// Whether it is shown and a window of its own, and where its inside is on the display.
bool Shown(Display& display, const Asked& asked, QRect& place, bool& unmanaged) {
    xcb_connection_t* connection = display.connection;
    xcb_get_window_attributes_reply_t* attributes = xcb_get_window_attributes_reply(connection, asked.attributes, nullptr);
    xcb_get_geometry_reply_t* geometry = xcb_get_geometry_reply(connection, asked.geometry, nullptr);
    xcb_translate_coordinates_reply_t* corner = xcb_translate_coordinates_reply(connection, asked.corner, nullptr);
    const bool shown = attributes != nullptr && geometry != nullptr && corner != nullptr && attributes->map_state == XCB_MAP_STATE_VIEWABLE &&
                       attributes->_class == XCB_WINDOW_CLASS_INPUT_OUTPUT;
    if (shown) {
        place = QRect(corner->dst_x, corner->dst_y, geometry->width, geometry->height);
        unmanaged = attributes->override_redirect != 0;
    }
    free(attributes);
    free(geometry);
    free(corner);
    return shown;
}

} // namespace

QList<Window> Windows() {
    Display* display = Open();
    if (display == nullptr) {
        return {};
    }
    xcb_connection_t* connection = display->connection;
    // What the window manager says it manages, the lowest first; where none says (gamescope),
    // the display's own top-level windows, in the same order.
    QList<xcb_window_t> ids;
    const QByteArray managed = Property(connection, xcb_get_property(connection, 0, display->root, display->managed, XCB_ATOM_WINDOW, 0, 4096));
    for (qsizetype at = 0; at + 4 <= managed.size(); at += 4) {
        xcb_window_t id = 0;
        memcpy(&id, managed.constData() + at, 4);
        ids.append(id);
    }
    if (ids.isEmpty()) {
        if (xcb_query_tree_reply_t* tree = xcb_query_tree_reply(connection, xcb_query_tree(connection, display->root), nullptr)) {
            const xcb_window_t* children = xcb_query_tree_children(tree);
            for (int i = 0; i < xcb_query_tree_children_length(tree); ++i) {
                ids.append(children[i]);
            }
            free(tree);
        }
    }
    // Everything asked first and read after: one trip to the display for all of them.
    QList<Asked> asked;
    for (auto id = ids.crbegin(); id != ids.crend(); ++id) {
        Asked one;
        one.id = *id;
        one.attributes = xcb_get_window_attributes(connection, *id);
        one.geometry = xcb_get_geometry(connection, *id);
        one.corner = xcb_translate_coordinates(connection, *id, display->root, 0, 0);
        one.title = xcb_get_property(connection, 0, *id, display->title, XCB_GET_PROPERTY_TYPE_ANY, 0, 512);
        one.old_title = xcb_get_property(connection, 0, *id, XCB_ATOM_WM_NAME, XCB_GET_PROPERTY_TYPE_ANY, 0, 512);
        one.program = xcb_get_property(connection, 0, *id, XCB_ATOM_WM_CLASS, XCB_GET_PROPERTY_TYPE_ANY, 0, 512);
        one.pid = xcb_get_property(connection, 0, *id, display->pid, XCB_ATOM_CARDINAL, 0, 1);
        asked.append(one);
    }
    QList<Window> windows;
    const qint64 self = getpid();
    for (const Asked& one : asked) {
        Window window;
        window.id = one.id;
        bool unmanaged = false;
        const bool shown = Shown(*display, one, window.place, unmanaged);
        const QByteArray title = Property(connection, one.title);
        xcb_atom_t old_type = XCB_ATOM_NONE;
        const QByteArray old_title = Property(connection, one.old_title, &old_type);
        const QByteArray program = Property(connection, one.program);
        const QByteArray pid = Property(connection, one.pid);
        if (pid.size() >= 4) {
            quint32 number = 0;
            memcpy(&number, pid.constData(), 4);
            window.pid = number;
        }
        window.program = QString::fromUtf8(program.left(program.indexOf('\0') < 0 ? program.size() : program.indexOf('\0')));
        // The old name is Latin-1 by its type; a program that writes UTF-8 there says so.
        window.title = !title.isEmpty() ? QString::fromUtf8(title) : old_type == XCB_ATOM_STRING ? QString::fromLatin1(old_title) : QString::fromUtf8(old_title);
        window.title = window.title.trimmed();
        if (window.title.isEmpty()) {
            window.title = window.program;
        }
        if (!shown || unmanaged || window.pid == self || window.title.isEmpty() || window.place.width() < 64 || window.place.height() < 64) {
            continue;
        }
        windows.append(window);
    }
    return windows;
}

QRect Place(quint32 id) {
    Display* display = Open();
    if (display == nullptr || id == 0) {
        return {};
    }
    xcb_connection_t* connection = display->connection;
    Asked asked;
    asked.id = id;
    asked.attributes = xcb_get_window_attributes(connection, id);
    asked.geometry = xcb_get_geometry(connection, id);
    asked.corner = xcb_translate_coordinates(connection, id, display->root, 0, 0);
    QRect place;
    bool unmanaged = false;
    return Shown(*display, asked, place, unmanaged) ? place : QRect();
}

bool Gamescope() {
    const Display* display = Open();
    return display != nullptr && display->gamescope != XCB_ATOM_NONE;
}

Over ShowOver(quint32 own, quint32 game, quint32 steam_app, bool decoration) {
    Display* display = Open();
    if (display == nullptr || display->gamescope == XCB_ATOM_NONE) {
        return Over::Done;
    }
    if (own == 0 || game == 0) {
        return Over::Never;
    }
    xcb_connection_t* connection = display->connection;
    xcb_get_window_attributes_reply_t* attributes = xcb_get_window_attributes_reply(connection, xcb_get_window_attributes(connection, own), nullptr);
    const bool shown = attributes != nullptr && attributes->map_state == XCB_MAP_STATE_VIEWABLE;
    free(attributes);
    if (!shown) {
        return Over::Later;
    }
    const auto number = [&](xcb_window_t window, xcb_atom_t name, bool* there = nullptr) {
        const QByteArray value = Property(connection, xcb_get_property(connection, 0, window, name, XCB_ATOM_CARDINAL, 0, 1));
        quint32 said = 0;
        if (value.size() >= 4) {
            memcpy(&said, value.constData(), 4);
        }
        if (there != nullptr) {
            *there = value.size() >= 4;
        }
        return said;
    };
    const auto give = [&](xcb_window_t window, xcb_atom_t name, quint32 value) {
        xcb_change_property(connection, XCB_PROP_MODE_REPLACE, window, name, XCB_ATOM_CARDINAL, 32, 1, &value);
    };
    quint32 app = number(game, display->app);
    if (app == 0) {
        // Steam says which app gamescope shows by this on the display: with it there, the game's
        // app is Steam's and nothing of the game's window is changed.
        bool steam = false;
        number(display->root, display->steam, &steam);
        if (steam) {
            app = steam_app;
        } else if (steam_app != 0) {
            // Steam started the game, but that mark is on the other X display of Game Mode
            // (Steam's own): gamescope knows the game's app from its process, and its window is
            // given that app too. The window's own number there took the game away from Steam's
            // app, and Steam showed "Abort game" over a black screen (the Deck, 2026-12-03).
            app = steam_app;
            give(game, display->app, app);
        } else {
            app = game;
            give(game, display->app, app);
        }
    }
    if (app == 0) {
        return Over::Never;
    }
    give(own, display->app, app);
    if (decoration) {
        // WS_EX_LAYERED | WS_EX_TRANSPARENT, as Wine writes a window's extended style.
        give(own, display->style, 0x00080000u | 0x00000020u);
    } else {
        xcb_delete_property(connection, own, display->style);
    }
    xcb_flush(connection);
    return Over::Done;
}

#else

QList<Window> Windows() {
    return {};
}

QRect Place(quint32) {
    return {};
}

bool Gamescope() {
    return false;
}

Over ShowOver(quint32, quint32, quint32, bool) {
    return Over::Done;
}

#endif

} // namespace Home::X11
