// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QRectF>
#include <QStringList>
#include "crt_layers.h"
#include "play_settings.h"
#include "side_page.h"

class QTimer;

namespace Home {

/**
 * The CRT filter's page (Settings, Display, CRT filter): a game's picture drawn live through the
 * filter over most of the window, and the settings beside it. For all consoles, one console or
 * the game playing, kept in the program's layers (crt_layers.h) at each change, so that a game
 * under the page has it at once.
 */
class CrtPage : public SidePage {
public:
    struct Target {
        QString name;    ///< "All consoles", "PS2", the game's title
        QString console; ///< Empty for all consoles
        QString game;    ///< Only for the game playing
    };
    /// What the preview shows.
    struct Source {
        QImage picture;
        double aspect{4.0 / 3.0};
        int lines{480}; ///< The console's own
        bool screenshots{}; ///< Another screenshot can be asked for
        bool loading{}, failed{};
    };

    CrtPage(QWidget* parent, PlaySettings& play);

    /// Over the whole window, at the settings `at` names. False without a style yet.
    bool Open(const QList<Target>& targets, int at);
    /// The preview's picture is another now: asked for again.
    void SourceChanged();
    /// Whether the display has HDR on, which shows the HDR row.
    void SetHdrDisplay(bool on);

    std::function<Source(const Target& target)> source_of;
    std::function<void()> changed;            ///< A value was kept
    std::function<bool()> in_menus;           ///< Show in menus
    std::function<void(bool on)> set_in_menus;
    std::function<void(const Target& target)> another; ///< Another screenshot for the preview
    std::function<bool()> nsfw;               ///< Whether it may be one not rated safe
    std::function<void(bool on)> set_nsfw;

protected:
    [[nodiscard]] int Count() const override;
    [[nodiscard]] Line LineOf(int row) const override;
    void Move(int step) override;
    void Take() override;
    void Slide(int row, double along) override;
    void PaintPreview(QPainter& p) override;
    void Resized() override;
    void Left() override;

private:
    struct Row {
        enum Kind { Scope, Param, Menus, Adjust, Reset, Another, Nsfw } kind;
        int param{-1}; ///< Its place in Reader::Crt::Params()
    };

    void Refresh();          ///< The layer's values read again, the rows and the picture made again
    void ReadSource();
    void Store();
    void RenderPicture();
    void RenderFrame();
    [[nodiscard]] QList<Row> Rows() const;
    [[nodiscard]] bool OwnValues() const;
    [[nodiscard]] QString Label(const Row& row) const;
    [[nodiscard]] QString ValueOf(const Row& row) const;
    /// How far along a slider is, or -1 for another kind of row.
    [[nodiscard]] double Along(const Row& row) const;
    [[nodiscard]] QRectF PictureArea() const;              ///< Where the whole screen stands, in the window's pixels

    PlaySettings& play;
    QList<Target> targets;
    int target{};
    CrtLayers::Values values;
    Source source;
    QList<Row> rows;
    bool adjust{};
    bool hdr{};

    QImage shown;            ///< The preview, filtered, at the screen's pixels
    bool stale{true};
    QImage frame;            ///< The case round it
    std::shared_ptr<int> frame_wanted = std::make_shared<int>(0);
    QTimer* ticker;
};

} // namespace Home
