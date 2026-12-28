// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_overlay.h"
#include <algorithm>
#include "window_list.h"
#include "x11_windows.h"

#include <QGuiApplication>
#include <QPainter>
#include <QScreen>
#include "reader/desktop/backdrop_blur.h"
#include "reader/desktop/text_line.h"
#include "reader/qt/host.h"
#include "reader/desktop/screen_text.h"
#include "reader/qt/lookup_flow.h"
#include "reader/qt/reader_session.h"
#include "reader/qt/reader_word_mark.h"

namespace Home {

/// How long a line is up before its clean picture is taken (OcrOverlay::TakeClean): a game may
/// still be drawing its text when the line comes.
constexpr qint64 CleanAfterMs = 1000;

// On an X display (Linux) the window manager is kept out of the layer and of its popup: it lies
// over another program's window, which a window manager would place by its own rules, give a
// frame, or keep under a game shown full screen. The popup reads the same wish from the
// environment (PopupFlags in the shared reader's lookup_popup.cpp), so it is said there before
// the popup is made.
static Qt::WindowFlags LayerFlags() {
    Qt::WindowFlags flags = Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus;
#if !defined(_WIN32) && !defined(__APPLE__)
    flags |= Qt::X11BypassWindowManagerHint;
    qputenv("READER_OVERLAY_UNMANAGED", "1");
#endif
    return flags;
}

OcrOverlay::OcrOverlay(QWidget* parent) : QWidget(parent, LayerFlags()) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setWindowTitle(QStringLiteral("Furoshiki"));
    lookups = std::make_unique<ReaderUi::LookupFlow>(this);
    lookups->SetHome(this);
    lookups->mark = [this](qint64 backlog_id, int first, int last) {
        if (first < 0 || backlog_id == line.backlog_id) {
            mark_first = first;
            mark_last = last;
            update();
        }
    };
    lookups->notify = [](const QString&) {};
    lookups->open_dictionaries = [] {};
    lookups->pointer_inside_now = [this] {
        const QPoint global = ReaderUi::PointerPosition();
        if (const auto* popup = lookups->Popup(); popup != nullptr && popup->Covers(global)) {
            return true;
        }
        const int offset = OffsetAt(global);
        return offset >= 0 && offset >= mark_first && offset <= mark_last;
    };
    // The window takes no pointer events (they are the game's), so the pointer is asked for.
    pointer.setInterval(40);
    connect(&pointer, &QTimer::timeout, this, &OcrOverlay::Hover);
}

OcrOverlay::~OcrOverlay() = default;

void OcrOverlay::SetAccent(const QColor& colour) {
    accent = colour;
    update();
}

void OcrOverlay::SetLine(const ReaderApp::PresentedLine& presented, const QList<QRectF>& boxes_) {
    lookups->Close();
    away_popup = false;
    clean = QImage();
    clean_line = -1;
    line_up.start();
    backdrop_wanted = true;
    line = presented;
    boxes = boxes_;
    box_of.clear();
    const QString& text = line.line.text;
    int box = 0;
    for (int i = 0; i < text.size(); ++i) {
        box_of.append(box);
        if (!(text[i].isHighSurrogate() && i + 1 < text.size())) {
            ++box;
        }
    }
    mark_first = mark_last = -1;
    hovered = -1;
    update();
}

void OcrOverlay::SetPlace(const QRect& place, bool on_screen) {
    const bool show = place.isValid() && on_screen && !boxes.isEmpty() && !hidden;
    if (place.isValid() && geometry() != place) {
        setGeometry(place);
    }
    if (show && !isVisible()) {
        QWidget::show();
        pointer.start();
    } else if (!show && isVisible()) {
        lookups->Close();
        pointer.stop();
        hide();
        layer_joined = 0;
    }
}

void OcrOverlay::SetGame(quintptr window, quint32 steam_app) {
    if (window == game) {
        return;
    }
    game = window;
    game_app = steam_app;
    joins = window != 0 && QGuiApplication::platformName() == QStringLiteral("xcb") && X11::Gamescope();
    layer_joined = 0;
    popup_joined = 0;
    if (joins) {
        qInfo("layer: gamescope's display, so the layer and its popup are marked as the game's window %llx (Steam app %u)", static_cast<unsigned long long>(window), steam_app);
    }
}

void OcrOverlay::JoinGame() {
    if (!joins) {
        return;
    }
    if (isVisible() && layer_joined != winId()) {
        const X11::Over ended = X11::ShowOver(static_cast<quint32>(winId()), static_cast<quint32>(game), game_app, true);
        if (ended != X11::Over::Later) {
            layer_joined = winId();
        }
        if (ended == X11::Over::Never) {
            qWarning("layer: no app could be named for the game's window, so gamescope may not show the layer or the popup");
            joins = false;
        }
    }
    ReaderUi::LookupPopup* popup = lookups->Popup();
    if (popup == nullptr || !popup->IsOpen()) {
        popup_joined = 0;
        return;
    }
    const bool over = popup->Box().contains(ReaderUi::PointerPosition());
    if ((popup_joined != popup->winId() || popup_over != over) &&
        X11::ShowOver(static_cast<quint32>(popup->winId()), static_cast<quint32>(game), game_app, !over) != X11::Over::Later) {
        popup_joined = popup->winId();
        popup_over = over;
    }
}

bool OcrOverlay::PopupShown() {
    const ReaderUi::LookupPopup* popup = lookups->Popup();
    return popup != nullptr && (popup->IsOpen() || (away && away_popup));
}

void OcrOverlay::OutOfSight(bool away_) {
    if (away_ == away || (away_ && !isVisible())) {
        return;
    }
    away = away_;
    ReaderUi::LookupPopup* popup = lookups->Popup();
    if (away) {
        // The layer stays, without the word's mark.
        pointer.stop();
        away_popup = popup != nullptr && popup->IsOpen();
        if (away_popup) {
            popup->hide();
        }
        popup_joined = 0;
        update();
        return;
    }
    if (isVisible()) {
        pointer.start();
        if (away_popup && popup != nullptr) {
            popup->show();
        }
    } else {
        lookups->Close();
    }
    away_popup = false;
    update();
    JoinGame();
}

void OcrOverlay::SetHidden(bool hidden_) {
    hidden = hidden_;
    if (hidden && isVisible()) {
        lookups->Close();
        pointer.stop();
        hide();
        layer_joined = 0;
    }
}

QRectF OcrOverlay::BoxOf(int offset) const {
    if (offset < 0 || offset >= box_of.size() || box_of[offset] >= boxes.size()) {
        return {};
    }
    const QRectF box = boxes[box_of[offset]];
    if (box.width() <= 0 || box.height() <= 0) {
        return {};
    }
    return QRectF(box.x() * width(), box.y() * height(), box.width() * width(), box.height() * height());
}

int OcrOverlay::OffsetAt(const QPoint& global) const {
    const QPointF at = mapFromGlobal(global);
    for (int offset = 0; offset < box_of.size(); ++offset) {
        // A little past its edges: the gaps between characters belong to them.
        if (BoxOf(offset).adjusted(-1.5, -3, 1.5, 3).contains(at)) {
            return offset;
        }
    }
    return -1;
}

QPoint OcrOverlay::PointOf(int offset) const {
    const QRectF box = BoxOf(offset);
    return box.isEmpty() ? QPoint() : mapToGlobal(box.center().toPoint());
}

QString OcrOverlay::Describe() const {
    int placed = 0, first = -1;
    for (int offset = 0; offset < box_of.size(); ++offset) {
        if (!BoxOf(offset).isEmpty()) {
            ++placed;
            first = first < 0 ? offset : first;
        }
    }
    const QPoint middle = first < 0 ? QPoint() : mapToGlobal(BoxOf(first).center().toPoint());
    const QPoint at = ReaderUi::PointerPosition();
    const ReaderUi::LookupPopup* popup = lookups->Popup();
    const bool open = popup != nullptr && popup->IsOpen();
    const QRect box = open ? popup->Box() : QRect();
    return QStringLiteral("%1 at %2,%3 %4x%5; %6 characters placed, the first's middle at %7,%8; pointer at %9,%10 over character %11; popup %12")
        .arg(isVisible() ? QStringLiteral("shown") : QStringLiteral("hidden"))
        .arg(x()).arg(y()).arg(width()).arg(height()).arg(placed).arg(middle.x()).arg(middle.y()).arg(at.x()).arg(at.y()).arg(OffsetAt(at))
        .arg(open ? QStringLiteral("open at %1,%2 %3x%4").arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height()) : QStringLiteral("closed"));
}

bool OcrOverlay::LookUpAt(int offset, bool quiet) {
    const QRectF box = BoxOf(offset);
    if (box.isEmpty()) {
        return false;
    }
    // The popup stands clear of the whole line, beside the word, anywhere on the screen.
    QRectF text;
    for (int i = 0; i < box_of.size(); ++i) {
        text = text.united(BoxOf(i));
    }
    const QScreen* on = screen();
    const QRect area = on != nullptr ? on->availableGeometry() : QRect(mapToGlobal(QPoint(0, 0)), size());
    ReaderUi::LookupFlow::Anchor anchor;
    anchor.owner = this;
    anchor.bounds = QRect(mapFromGlobal(area.topLeft()), area.size());
    anchor.keep_clear = text.toAlignedRect().adjusted(-4, -6, 4, 6);
    anchor.near_x = static_cast<int>(box.left());
    lookups->Lookup(line, offset, anchor, quiet);
    return true;
}

void OcrOverlay::Hover() {
    if (!isVisible()) {
        return;
    }
    JoinGame();
    UpdateBackdrop();
    if (joins && game != 0 && !picturing && clean_line != line.backlog_id && line_up.isValid() &&
        line_up.elapsed() >= CleanAfterMs && mark_first < 0 && !PopupShown()) {
        TakeClean();
    }
    if (picturing) {
        return; // the popup comes once the picture is taken
    }
    // On the popup the pointer is still on what was looked up (as over a core's game): it was
    // told it had left, and the popup closed under a pointer resting on it.
    const QPoint at = ReaderUi::PointerPosition();
    const auto* popup = lookups->Popup();
    if (popup != nullptr && popup->Covers(at)) {
        lookups->PointerMoved(true);
        return;
    }
    const int offset = OffsetAt(at);
    // The word looked up is marked once it has an entry; a word with none (or with no
    // dictionaries) is the popup's word all the same, and its message stays while the pointer does.
    const bool on_word = offset >= 0 && ((offset >= mark_first && offset <= mark_last) || lookups->IsAbout(line.backlog_id, offset));
    lookups->PointerMoved(on_word);
    if (offset != hovered) {
        hovered = offset;
        if (offset >= 0 && !on_word && !lookups->IsAbout(line.backlog_id, offset)) {
            LookUpAt(offset, true);
        }
    }
}

void OcrOverlay::TakeClean() {
    picturing = true;
    const qint64 of = line.backlog_id;
    Windows::Entry window;
    window.handle = game;
    Windows::GrabLater(window, this, [this, of](const QImage& got) {
        picturing = false;
        if (!got.isNull() && of == line.backlog_id) {
            clean = got;
            clean_line = of;
        }
        hovered = -2; // the word under the pointer is looked up at the next look
    });
}

void OcrOverlay::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    if (mark_first < 0 || away) {
        return;
    }
    // The word looked up, marked as the settings say (an underline in the accent before there was
    // a choice). The text is the game's: the mark goes over it, a row at a time.
    QList<QRectF> cells;
    for (int offset = 0; offset < box_of.size(); ++offset) {
        cells.append(BoxOf(offset));
    }
    const bool vertical = ReaderApp::WordWalk::Vertical(cells);
    QList<QRectF> rows;
    for (int offset = mark_first; offset <= mark_last && offset < cells.size(); ++offset) {
        const QRectF box = cells[offset];
        if (box.isEmpty() || (!rows.isEmpty() && rows.last() == box)) {
            continue;
        }
        // The same row when the boxes stand side by side across most of their height (width, in columns).
        const bool same_row = !rows.isEmpty() &&
                              (vertical ? std::min(rows.last().right(), box.right()) - std::max(rows.last().left(), box.left()) >
                                              box.width() * 0.5
                                        : std::min(rows.last().bottom(), box.bottom()) - std::max(rows.last().top(), box.top()) >
                                              box.height() * 0.5);
        if (same_row) {
            rows.last() = rows.last().united(box);
        } else {
            rows.append(box);
        }
    }
    const ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
    ReaderUi::WordMark::Draw(p, rows, settings.WordMark(), ReaderUi::WordMark::ColourOf(settings.WordMarkColour(), accent),
                             vertical);
}

void OcrOverlay::UpdateBackdrop() {
    ReaderUi::LookupPopup* popup = lookups->Popup();
    if (popup == nullptr || !popup->IsOpen() || !popup->WantsBackdrop() || game == 0) {
        if (popup != nullptr && backdrop_at.isValid()) {
            popup->SetBackdrop(QImage());
        }
        backdrop_at = QRect();
        backdrop_wanted = backdrop_wanted || (popup != nullptr && !popup->IsOpen());
        return;
    }
    if ((backdrop_wanted || backdrop.isNull()) && !backdrop_asking) {
        backdrop_wanted = false;
        backdrop_asking = true;
        Windows::Entry window;
        window.handle = game;
        Windows::GrabLater(window, this, [this](const QImage& got) {
            backdrop_asking = false;
            if (got.isNull() || width() <= 0) {
                return;
            }
            // Small, then as strong as the page's own blur(8px) would be at the window's size.
            const QImage small = got.width() > 480 ? got.scaledToWidth(480, Qt::SmoothTransformation) : got;
            backdrop = ReaderApp::Blurred(small, 8.0 * small.width() / width());
            backdrop_at = QRect();
        });
    }
    if (popup->InLayer()) {
        // The page draws it behind its box, wherever that is.
        if (!backdrop.isNull() && backdrop_at != geometry()) {
            backdrop_at = geometry();
            popup->SetPictureBehind(ReaderUi::LookupPopup::EncodePicture(backdrop), backdrop_at);
        }
        return;
    }
    const QRect at = popup->geometry();
    if (backdrop.isNull() || at == backdrop_at) {
        return;
    }
    backdrop_at = at;
    // The layer lies on the game's picture: the popup's place in it, black outside it.
    const QRect place = geometry();
    const double sx = static_cast<double>(backdrop.width()) / place.width();
    const double sy = static_cast<double>(backdrop.height()) / place.height();
    const QRect part = QRectF((at.x() - place.x()) * sx, (at.y() - place.y()) * sy, at.width() * sx, at.height() * sy).toAlignedRect();
    QImage under(part.size().expandedTo(QSize(1, 1)), QImage::Format_RGB32);
    under.fill(Qt::black);
    const QRect inside = part.intersected(backdrop.rect());
    if (!inside.isEmpty()) {
        QPainter painter(&under);
        painter.drawImage(inside.topLeft() - part.topLeft(), backdrop, inside);
    }
    popup->SetBackdrop(under);
}

} // namespace Home
