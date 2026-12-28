// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Capture the selected window at about four frames per second.
// Forward stable OCR lines to the reader and retract partial lines when the
// reading replaces them with the complete text.

#include <QElapsedTimer>
#include <QHash>
#include <QTimer>
#include "line_titles.h"
#include "ocr_client.h"
#include "ocr_gate.h"
#include "reader/qt/reader_session.h"
#include "window_list.h"

namespace Home {

class OcrSource : public ReaderUi::ReadingSource {
    Q_OBJECT

public:
    explicit OcrSource(QObject* parent = nullptr);

    [[nodiscard]] About Describe() const override;

    /// Begins reading `title` (by "ocr": its window and area) with what `use` says (Lines::InUse). False,
    /// with `error`, when OCR is not set up or the title names no window.
    bool Start(const Lines::Title& title, const Lines::OcrSettings& use, QString& error);
    void Stop();
    /// Goes on reading the same title with another window, other text areas or another engine,
    /// as `title` and `use` now have them.
    void Change(const Lines::Title& title, const Lines::OcrSettings& use);
    /// The program whose window it is, learned while it is read: the window is found by it after
    /// its title changed.
    void SetProgram(const QString& process, const QString& path);
    [[nodiscard]] bool Running() const {
        return running;
    }
    [[nodiscard]] const QString& GameId() const {
        return title.id;
    }
    /// The title it reads, as it was started with.
    [[nodiscard]] const Lines::Title& Of() const {
        return title;
    }
    [[nodiscard]] const QString& Title() const {
        return title.title;
    }
    /// For the log and the tests: whether the window is there and what the OCR client says.
    [[nodiscard]] QString Status() const;
    /// Human-readable status sentence for the UI.
    [[nodiscard]] QString Said() const;
    /// The characters' places of the line handed over last, 0-1 of the window's picture.
    [[nodiscard]] const QList<QRectF>& Boxes() const {
        return boxes;
    }
    /// Whether that line is on the screen now, as far as OCR knows.
    [[nodiscard]] bool OnScreen() const {
        return on_screen;
    }
    /// Whether its window is open now.
    [[nodiscard]] bool WindowThere() const {
        return running && window_there;
    }
    /// The window's title now; the one it was saved with while it is not open.
    [[nodiscard]] QString WindowTitle() const {
        return window.title.isEmpty() ? title.window : window.title;
    }
    [[nodiscard]] const Windows::Entry& Window() const {
        return window;
    }
    /// Whether the window is certainly the game's: by its saved title or its program, not only by a
    /// title that begins the same.
    [[nodiscard]] bool WindowCertain() const {
        return window_certain;
    }
    /// What the system knows the window read by (a HWND on Windows); 0 for none or a stand-in.
    [[nodiscard]] quintptr WindowHandle() const {
        return window.handle;
    }
    /// Where the window's picture is on the screen now; empty where that is not known.
    [[nodiscard]] QRect Place() const {
        return place;
    }
    /// Reads the title's boxes that are read only on request, now (the key for it).
    void ReadAsked(std::function<void(bool ok, const QString& what)> then = nullptr) {
        if (running) {
            client.ReadAsked(std::move(then));
        }
    }
    [[nodiscard]] OcrClient& Client() {
        return client;
    }

signals:
    void StatusChanged();
    /// The dialogue's line was read. `again`: the line before, which was still being written.
    void Took(const QString& text, bool again);
    /// The line handed over last came onto the screen or left it, or the window moved.
    void ScreenChanged();

private:
    void Tick();
    void Pictured(const QImage& picture);
    /// Finds the window again: the same one, else by its saved title, else after its title changed.
    void Look();
    void Watch();

    OcrClient client;
    OcrGate::Gate gate;
    QTimer tick;
    Lines::Title title;
    QList<QRectF> watched;
    Windows::Entry window;
    bool running{};
    int reading{}; ///< Which start or change of the title a picture was asked for
    bool window_there{};
    bool window_certain{};
    QElapsedTimer looked; ///< Since the open windows were last searched for a renamed one
    qint64 sequence{};
    qint64 began_seen{-1};
    qint64 audio_began{-1};
    QHash<qint64, QString> handed;       ///< The client's line IDs handed over, and their text
    QHash<qint64, qint64> handed_audio;  ///< Audio start position per line ID, for replacements
    qint64 last_id{-1};
    QList<QRectF> boxes;
    bool on_screen{};
    QRect place;
};

} // namespace Home
