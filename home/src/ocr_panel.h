// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QList>
#include <QPixmap>
#include <QPointF>
#include <QPointer>
#include <QRectF>
#include <QHash>
#include <QStringList>
#include <QWidget>
#include <memory>
#include <QTimer>
#include "hook_fetch.h"
#include "dictionary_panel.h"
#include "line_titles.h"

class QLineEdit;
class QPainter;

namespace Home {

namespace OcrEngines {
class Download;
}

/**
 * Settings › OCR, drawn as the Game scripts and Saves pages are. Games: every game set up for OCR
 * (a core's game in sources.json's "games", a window read by OCR in its "titles"), with its switch,
 * its text areas and its removal. Engines: where OCR runs (the built-in meikiocr, downloaded and
 * removed here; on the dev line the OCR service with its engine), one chosen.
 * Everything is read from and written to program/sources.json (line_titles.h); the library's names,
 * pictures and the OCR service's settings window are the page's callbacks.
 */
class OcrPanel : public QWidget {
public:
    enum Tab { Games, Engines, TextHooks };

    explicit OcrPanel(QWidget* parent);
    ~OcrPanel() override;

    void SetStyle(const DictionaryPanel::Style& style);
    void SetActive(bool active);
    /// Reads sources.json and the engines' folders again.
    void Reload();
    bool Key(int key);
    [[nodiscard]] QList<QPair<QString, int>> KeyHints() const;
    void ChooseTab(int tab);
    void Search(const QString& text);
    void ClickAt(const QPointF& sheet);

    std::function<void(const QString& title, const QStringList& said, int now, std::function<void(int)> take, const QString& note)> ask;
    std::function<void(int sound)> sound;
    std::function<void()> entered;
    std::function<void(const QString&)> say;
    /// The front of a game's box as the library shows it (null where it has none).
    std::function<QPixmap(const QString& id)> cover;
    /// What the list calls a console, by its key ("ps2" is "PS2"; a window of the PC is "PC").
    std::function<QString(const QString& console)> system_of;
    /// A game's name as the library shows it, where the library has it.
    std::function<QString(const QString& id, const QString& title)> name_of;
    /// The wizard's step that chooses the engine (1), or the OCR service's (2): address, source, token.
    std::function<void(int which)> open_settings;
    /// sources.json was changed here (a game's switch, areas or removal; where OCR runs), or an
    /// engine was downloaded or removed. `titles`: a window read by OCR was taken off the list,
    /// so the library's file of those titles is written again.
    std::function<void(bool titles)> changed;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /// A line of the Games list: a core's game, or a window read by OCR.
    struct GameRow {
        QString id, title, console;
        bool window{};
        QString window_title;
        QRectF area;
        QList<Lines::Box> more;
        bool on{true};
    };
    /// A line of the Engines list.
    /// A line of the Text hooks list: a tool that gets a PC game's text (hook_fetch.h).
    struct Tool {
        QString key, name, line, state;
        bool there{};
    };
    enum Engine { BuiltIn, Vocr, ScreenAi, OneOcr, Lens, Service };
    enum Filter { AllGames, CoreGames, WindowGames, Off };
    struct Hit {
        QRectF area;
        std::function<void()> act;
    };

    /// What can be done to the row in hand: the foot's buttons and the actions' list.
    struct Do {
        QString label;
        bool strong{}, enabled{true};
        std::function<void()> act;
    };
    using Button = std::function<double(double x_right, double y, const QString& text, bool strong, bool enabled, std::function<void()> act)>;
    using Chip = std::function<double(double x, double y, const QString& text, bool on, std::function<void()> act)>;

    void FilterGames();
    [[nodiscard]] QList<Engine> EnginesShown() const;
    [[nodiscard]] const GameRow* Current() const;
    void SetCurrent(int index);
    void Keep();
    [[nodiscard]] QList<Do> GameDoes(const GameRow& row);
    void GameActions();
    void SetOn(const QString& id, bool on);
    /// Back to the lower third: a core's game has no area then, a window has the lower third.
    void ClearAreas(const QString& id);
    void AskRemove(const QString& id);
    void SetAuto(bool on);
    [[nodiscard]] QList<Do> EngineDoes(Engine engine);
    void EngineActions();
    [[nodiscard]] QList<Do> ToolDoes(const Tool& tool);
    void ToolActions();
    void FetchTool(const QString& key);
    void AskRemoveTool(const Tool& tool);
    void PaintTools(QPainter& p, const Button& button);
    /// The rows of the tab that is shown.
    [[nodiscard]] int Rows() const;
    /// OCR runs on that engine from now on; one with nothing set up asks for its settings.
    void Use(Engine engine);
    /// Downloads an engine of engines.json (meikiocr first where VOCR6 needs it).
    void Download(const QString& id);
    void CancelDownload();
    void AskRemoveEngine(Engine engine);
    void ChooseServiceEngine();
    /// The id of a built-in engine in OcrEngines and in Lines::OcrSettings::builtin_engine.
    [[nodiscard]] static QString IdOf(Engine engine);
    /// Whether the engine can read now (downloaded, copied, or Google Lens).
    [[nodiscard]] bool Ready(Engine engine) const;
    /// OneOCR's files copied from the Snipping Tool.
    void CopyOneOcr();
    [[nodiscard]] QString EngineState(Engine engine) const;
    [[nodiscard]] QString EngineName(Engine engine) const;
    [[nodiscard]] bool InUse(Engine engine) const;
    /// The OCR service's address: the one set, else the one the device knows by itself.
    [[nodiscard]] QString ServiceAddress() const;
    bool Save(const Lines::Sources& changed_sources, bool titles);
    void PaintGames(QPainter& p, const Button& button, const Chip& chip);
    void PaintEngines(QPainter& p, const Button& button);
    void Play(int which) const;
    [[nodiscard]] int ListRows() const;
    [[nodiscard]] double FootTall() const;
    [[nodiscard]] int RowAt(double y) const;
    [[nodiscard]] QPointF Sheet(const QPointF& at) const;
    void PlaceSearch();
    [[nodiscard]] double Width() const;
    [[nodiscard]] double Height() const;
    [[nodiscard]] QPixmap CoverOf(const QString& id) const;

    DictionaryPanel::Style style;
    QLineEdit* search;
    bool active{};
    int tab{Games};
    Lines::Sources sources;
    QList<GameRow> games;
    QList<int> shown;
    QString current;          ///< The game in hand, by its ID
    int engine_at{};          ///< The engine in hand: an index into EnginesShown()
    Filter filter{AllGames};
    int first{};
    QList<Hit> hits;
    int hover_hit{-1};
    int hover_row{-1};
    // The built-in engine as the disk has it, read by Reload.
    /// A built-in engine's download: in this system's list, there, its version and size.
    struct Downloadable {
        bool listed{}, installed{};
        QString version;
        qint64 size{};
    };
    Downloadable builtin, vocr, screen_ai;
    bool one_ocr_installed{};
    QPointer<OcrEngines::Download> download;
    qint64 download_done{}, download_total{};
    QList<Tool> tools;
    int tool_at{};
    std::unique_ptr<Hooks::Fetch> tool_fetch;
    QTimer tool_tick;      ///< Draws a tool's download as it goes on
    QString download_id;   ///< The engine downloading
    QStringList download_next; ///< Engines to download after it
    mutable QHash<QString, QPixmap> covers;
};

} // namespace Home
