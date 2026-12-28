// SPDX-FileCopyrightText: Readers contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QJsonObject>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QWidget>

namespace ReaderUi {

/**
 * The dictionary popup's page (shared/popup/, made into popup_page.inc by tools/popup.py) in a
 * web engine: Qt WebEngine on Linux, the system's WebView2 on Windows. The popup (LookupPopup)
 * calls the page's script (Call: "Reader.show(...)" and so on) and hears what the page says
 * (Message: its size, its buttons, a press). Calls made before the page is ready wait for it.
 *
 * Only Furoshiki builds the engines (READER_WEB_ENGINE, READER_WEB_VIEW2); in any other build,
 * and where the engine is missing (no WebView2 runtime), Create gives nothing and the popup
 * draws itself as before.
 */
class PopupWeb : public QWidget {
    Q_OBJECT

public:
    /// The engine this build and this system have, or nothing. `data_folder` is where an
    /// engine keeps its own files (WebView2's profile).
    static PopupWeb* Create(QWidget* parent, const QString& data_folder);

    /// Runs `script` in the page once it is ready.
    void Call(const QString& script);
    /// Sets the page's stylesheet of the user's own ("user"), first giving the page the fonts of
    /// the program that the stylesheet names: no page can see a font the program alone has.
    void SetUserStyle(const QString& css);
    [[nodiscard]] bool IsReady() const {
        return ready;
    }
    /**
     * Whether the page can have a see-through window over the whole game, in which it places its
     * own box (popup.js, Reader.stage), and that window can let the pointer through everywhere
     * else (SetInputArea). Only on an X display that blends windows.
     */
    [[nodiscard]] virtual bool CanCoverGame() const {
        return false;
    }
    /// The screen's pictures a second where the page has to keep that pace itself (popup.js, "The
    /// page's own clock"), or 0 where the engine's own frames are used.
    [[nodiscard]] virtual int FrameRate() const {
        return 0;
    }
    /// The only part of `window` that takes the pointer, in its own coordinates; an empty one: none.
    virtual void SetInputArea(QWidget* window, const QRect& area) {
        Q_UNUSED(window);
        Q_UNUSED(area);
    }

signals:
    /// What the page said: {"type": "size" | "add" | "book" | "dictionaries" | "ready", ...},
    /// {"type": "failed"} when the engine could not be started, or {"type": "gone"} when the
    /// process that drew the page ended: this view shows nothing more, and another has to be made.
    void Message(const QJsonObject& message);

protected:
    using QWidget::QWidget;
    /// Runs `script` in the page now.
    virtual void Run(const QString& script) = 0;
    /// A message from the page, as the JSON text it posted.
    void Received(const QString& text);
    /// The process that draws the page ended (`how`, for the log). Said once, from the event loop.
    void Ended(const QString& how);

private:
    bool ready{};
    bool ended{};
    QStringList waiting;
    QStringList fonts; ///< Given to the page already
};

} // namespace ReaderUi
