// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QPixmap>
#include <QRectF>
#include <QWidget>
#include "art_fetch.h"
#include "dictionary_panel.h"

class QLineEdit;
class QNetworkAccessManager;
class QTimer;

namespace Home {

/**
 * Choosing a game's box front, over the window with what is behind it blurred and dimmed (as the
 * settings' choices are, ChoicePicker). Two views:
 *  - Sources: every picture each enabled source has (Art::Lister), grouped by source with its
 *    edition, languages, year and size; one is chosen and kept.
 *  - From your browser: a search opened in the system's browser, a picture taken from the
 *    clipboard, a drop or a file, then framed to the console's case and kept.
 * What is kept is the game's chosen cover (Art::SaveChosen), which comes before every other. The
 * browser view can frame the spine instead (Art::SaveChosenSpine), from any picture: a whole
 * sleeve has it between the back and the front.
 */
class BoxArtBox : public QWidget {
public:
    struct Game {
        QString id, title, system, path;
        QString console;  ///< Its console's short name ("PS2", "PSP")
        Art::Want want;
        std::function<QPixmap()> current; ///< The cover the shelf shows now (may be null), asked as it is drawn
        QString shared;   ///< Furoshiki's shared folder
        QString step;     ///< In a run through several games: which of how many ("2 OF 7"), else empty
    };

    explicit BoxArtBox(QWidget* parent);

    void SetStyle(const DictionaryPanel::Style& style);
    /// Opened over the window for `game`; `blur`: the window behind softened. False without a look yet.
    bool Open(const Game& game, bool blur);
    [[nodiscard]] bool IsOpen() const {
        return isVisible() && !leaving;
    }
    /// A key while it is up (the program's keys and a controller's): true when it was its own.
    bool Key(int key);

    /// For page scripts: a click at a place of the box (its own units from its corner), the
    /// browser view, a picture taken as if pasted.
    void ClickAt(const QPointF& at);
    void ShowWeb();
    void TakePicture(const QImage& picture, const QString& from, const QString& where);

    /// 0 a move, 1 a choice taken, 2 back, 3 refused.
    std::function<void(int sound)> sound;
    /// A cover was kept for a game (the box may stay up for the next one).
    std::function<void(const QString& game_id)> kept;
    /// In a run: asked for the game after this one, kept or skipped; false ends the run.
    std::function<bool(Game& next)> next;
    /// Put away; `saved`: a cover was kept for the last game shown.
    std::function<void(const QString& game_id, bool saved)> closed;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Hit {
        QRectF area; ///< In the box's units
        std::function<void()> act;
        int cell{-1}; ///< A candidate's place in `shown`, for the keys
    };
    struct Shown {
        Art::Candidate candidate;
        QPixmap thumb;
        QSize thumb_target;
    };

    void Place();
    [[nodiscard]] QRectF Panel() const;
    [[nodiscard]] QPointF Box(const QPointF& at) const;
    [[nodiscard]] int HitAt(const QPointF& box) const;
    void Play(int which) const;
    void Leave(bool saved);
    void Step();
    void Search(const QString& title);
    /// The cover or the spine in hand chosen; nothing is written until Save.
    void Keep();
    /// What was chosen written, then the next game of a run, or the box goes.
    void Save();
    void Skip();
    void Advance(bool saved);
    void Load(const Game& game);
    void Paste();
    void ChooseFile();
    void OpenBrowser();
    void Download(const QUrl& url, const QString& from);
    void FitFrame();
    void MoveChoice(int dx, int dy);
    [[nodiscard]] double CaseAspect() const;
    /// The frame's shape, width to height: the front of the case, or its spine.
    [[nodiscard]] double FrameAspect() const;
    /// The browser view on the cover or the spine, the frame fitted again.
    void SetSpine(bool on);
    /// The sources' chosen picture taken into the browser view, to frame its spine.
    void SpineFromChosen();
    [[nodiscard]] QRectF CropArea() const;
    [[nodiscard]] QRectF PictureInCrop() const;
    void PaintSources(QPainter& p);
    void PaintWeb(QPainter& p);

    DictionaryPanel::Style style;
    Game game;
    Art::Lister* lister;
    QNetworkAccessManager* net;
    QLineEdit* search_edit;
    QLineEdit* web_edit;
    QTimer* ticker;
    QElapsedTimer clock;
    QPixmap behind;
    bool leaving{};
    qint64 left_at{};
    bool saved_on_leave{};
    int generation{};

    bool web{}; ///< The browser view, else the sources
    bool spine{}; ///< The browser view frames the box's spine, else its front
    QList<Shown> shown;
    int chosen{-1};
    bool picked{}; ///< Chosen by hand: the choice no longer follows the best found
    double scroll{}, scroll_max{};
    QList<Hit> hits;
    int hover_hit{-1};
    bool keys_on{};

    QImage picture; ///< The browser view's picture
    QString picture_from, picture_where;
    QRectF crop;    ///< In the picture's pixels
    bool dragging{};
    QPointF drag_from;
    QRectF crop_from;
    QString web_said; ///< A download's trouble, said in the drop area
    QImage pending_cover, pending_spine; ///< Chosen with USE THIS, written by SAVE
};

} // namespace Home
