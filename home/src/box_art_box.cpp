// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "box_art_box.h"
#include "play_settings.h"

#include <algorithm>
#include <cmath>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QWheelEvent>

namespace Home {

namespace {

constexpr double BoxW = 1120, BoxH = 640;
constexpr double Edge = 32;
constexpr double HeadH = 100, FootTop = 576;
constexpr double AsideW = 264;       ///< The sources view's left column
constexpr double CellW = 112, CellH = 158, CellGap = 22, CellText = 46;
constexpr double WebAside = 764;     ///< Where the browser view's right column begins
constexpr qint64 OpenTime = 190, CloseTime = 120;

double EaseOut(double t) {
    t = std::clamp(t, 0.0, 1.0);
    return 1 - std::pow(1 - t, 3);
}

QColor Faded(QColor colour, double alpha) {
    colour.setAlphaF(colour.alphaF() * alpha);
    return colour;
}

QColor Mix(const QColor& a, const QColor& b, double t) {
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t, a.alphaF() + (b.alphaF() - a.alphaF()) * t);
}

QFont Sized(QFont font, double px, int weight = -1) {
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(px))));
    if (weight > 0) {
        font.setWeight(static_cast<QFont::Weight>(weight));
    }
    return font;
}

/// Text at a baseline, left (0), right (1) or centred (2) on x; its width.
double Put(QPainter& p, const QFont& font, double x, double y, const QString& text, const QColor& colour, int align = 0) {
    p.setFont(font);
    p.setPen(colour);
    const double wide = QFontMetricsF(font).horizontalAdvance(text);
    p.drawText(QPointF(align == 1 ? x - wide : align == 2 ? x - wide / 2 : x, y), text);
    return wide;
}

QString Fit(const QString& text, const QFont& font, double room) {
    return QFontMetricsF(font).elidedText(text, Qt::ElideRight, room);
}

/// Drawn small and back again twice, which reads as a blur (as ChoicePicker's).
QImage Softened(QImage image) {
    const QSize full = image.size();
    for (const int by : {6, 14}) {
        const QSize small(std::max(1, full.width() / by), std::max(1, full.height() / by));
        image = image.scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).scaled(full, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return image;
}

/// `size` fitted inside `room`, in its middle.
QRectF Fitted(const QSizeF& size, const QRectF& room) {
    if (size.isEmpty()) {
        return room;
    }
    const double k = std::min(room.width() / size.width(), room.height() / size.height());
    const QSizeF out(size.width() * k, size.height() * k);
    return QRectF(room.center().x() - out.width() / 2, room.center().y() - out.height() / 2, out.width(), out.height());
}

/// Whether text has kana or kanji.
bool Japanese(const QString& text) {
    for (const QChar c : text) {
        if ((c.unicode() >= 0x3040 && c.unicode() <= 0x30ff) || (c.unicode() >= 0x4e00 && c.unicode() <= 0x9fff)) {
            return true;
        }
    }
    return false;
}

} // namespace

BoxArtBox::BoxArtBox(QWidget* parent)
    : QWidget(parent), lister(new Art::Lister(this)), net(new QNetworkAccessManager(this)), search_edit(new QLineEdit(this)),
      web_edit(new QLineEdit(this)), ticker(new QTimer(this)) {
    hide();
    setMouseTracking(true);
    setAcceptDrops(true);
    setFocusPolicy(Qt::NoFocus); // the window keeps the keys and hands them on (Key)
    parent->installEventFilter(this);
    for (QLineEdit* edit : {search_edit, web_edit}) {
        edit->setFrame(false);
        edit->hide();
        edit->installEventFilter(this);
    }
    connect(search_edit, &QLineEdit::returnPressed, this, [this] {
        Search(search_edit->text().trimmed());
        parentWidget()->setFocus();
    });
    connect(web_edit, &QLineEdit::returnPressed, this, [this] { OpenBrowser(); });
    ticker->setInterval(16);
    connect(ticker, &QTimer::timeout, this, [this] { Step(); });
    connect(lister, &Art::Lister::Found, this, [this](const Art::Candidate& candidate) {
        Shown one{candidate, {}};
        // Grouped by source in the order the sources were asked, each its best first.
        const QList<QPair<QString, QString>> states = lister->SourceStates();
        const auto order = [&states](const QString& source) {
            for (int i = 0; i < states.size(); ++i) {
                if (states[i].first == source) {
                    return i;
                }
            }
            return static_cast<int>(states.size());
        };
        qsizetype at = shown.size();
        for (qsizetype i = 0; i < shown.size(); ++i) {
            const int a = order(candidate.source), b = order(shown[i].candidate.source);
            if (a < b || (a == b && candidate.rank > shown[i].candidate.rank)) {
                at = i;
                break;
            }
        }
        const QString was = chosen >= 0 && chosen < shown.size() ? shown[chosen].candidate.url : QString();
        shown.insert(at, one);
        chosen = -1;
        for (qsizetype i = 0; i < shown.size(); ++i) {
            if (shown[i].candidate.url == was) {
                chosen = static_cast<int>(i);
            }
        }
        if (chosen < 0 || !picked) {
            chosen = 0; // the best so far, until one is chosen by hand
        }
        update();
    });
    connect(lister, &Art::Lister::Changed, this, [this] { update(); });
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        // A picture copied in the browser while the browser view is up comes in at once.
        if (IsOpen() && web) {
            Paste();
        }
    });
}

void BoxArtBox::SetStyle(const DictionaryPanel::Style& style_) {
    style = style_;
    QFont font = style.row;
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(14 * style.scale))));
    for (QLineEdit* edit : {search_edit, web_edit}) {
        edit->setFont(font);
        edit->setStyleSheet(QStringLiteral("QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: %5px; padding: 0 %4px; "
                                           "selection-background-color: %3; selection-color: %1; }")
                                .arg(style.ground.name(), style.ink.name(), style.accent.name(), QString::number(std::lround(10 * style.scale)),
                                     QString::number(std::lround(6 * style.scale))));
        QPalette palette = edit->palette();
        palette.setColor(QPalette::PlaceholderText, style.muted);
        edit->setPalette(palette);
    }
    for (Shown& one : shown) {
        one.thumb = QPixmap();
        one.thumb_target = {};
    }
    Place();
    update();
}

bool BoxArtBox::Open(const Game& game_, bool blur) {
    if (style.scale <= 0 || !style.ink.isValid()) {
        return false;
    }
    behind = QPixmap();
    if (blur) {
        const QPixmap shot = parentWidget()->grab();
        if (!shot.isNull()) {
            behind = QPixmap::fromImage(Softened(shot.toImage()));
            behind.setDevicePixelRatio(shot.devicePixelRatio());
        }
    }
    leaving = false;
    saved_on_leave = false;
    Load(game_);
    show();
    raise();
    clock.start();
    ticker->start();
    return true;
}

void BoxArtBox::Load(const Game& game_) {
    ++generation;
    game = game_;
    web = false;
    spine = false;
    shown.clear();
    chosen = -1;
    picked = false;
    scroll = 0;
    picture = QImage();
    picture_from.clear();
    picture_where.clear();
    web_said.clear();
    pending_cover = QImage();
    pending_spine = QImage();
    hover_hit = -1;
    keys_on = true;
    search_edit->setText(game.title);
    web_edit->setText(game.title + QLatin1Char(' ') + game.console + (Japanese(game.title) ? QStringLiteral(" パッケージ") : QStringLiteral(" box art")));
    search_edit->setCursorPosition(0);
    web_edit->setCursorPosition(0);
    Place();
    lister->Start(game.want);
    update();
}

void BoxArtBox::Search(const QString& title) {
    if (title.isEmpty()) {
        return;
    }
    Art::Want want = game.want;
    if (title != game.title) {
        // Another name: looked for by that name alone, not the record's.
        want.title = title;
        want.english.clear();
        want.vndb.clear();
    }
    shown.clear();
    chosen = -1;
    picked = false;
    scroll = 0;
    lister->Start(want);
    Play(1);
    update();
}

void BoxArtBox::Play(int which) const {
    if (sound) {
        sound(which);
    }
}

void BoxArtBox::Leave(bool saved) {
    if (leaving || !isVisible()) {
        return;
    }
    ++generation;
    leaving = true;
    saved_on_leave = saved;
    left_at = clock.elapsed();
    lister->Stop();
    search_edit->hide();
    web_edit->hide();
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    parentWidget()->setFocus();
    ticker->start();
}

void BoxArtBox::Step() {
    const qint64 t = clock.elapsed();
    if (leaving && t - left_at >= CloseTime) {
        ticker->stop();
        hide();
        setAttribute(Qt::WA_TransparentForMouseEvents, false);
        leaving = false;
        behind = QPixmap();
        shown.clear();
        picture = QImage();
        if (closed) {
            closed(game.id, saved_on_leave);
        }
        return;
    }
    if (!leaving && t >= OpenTime) {
        ticker->stop();
        Place(); // the lines go in once the card stands still
    }
    update();
}

double BoxArtBox::CaseAspect() const {
    // The front of each console's case, width to height.
    const QString& s = game.system;
    if (s == QStringLiteral("PlayStation 2")) {
        return 135.0 / 190;
    }
    if (s == QStringLiteral("PlayStation Portable")) {
        return 101.0 / 172;
    }
    if (s == QStringLiteral("PlayStation Vita")) {
        return 105.0 / 135;
    }
    if (s == QStringLiteral("Nintendo Switch")) {
        return 105.0 / 170;
    }
    if (s == QStringLiteral("Nintendo DS") || s == QStringLiteral("Nintendo 3DS")) {
        return 125.0 / 137;
    }
    if (s == QStringLiteral("PlayStation") || s == QStringLiteral("Dreamcast")) {
        return 1.0; // a jewel case's front
    }
    if (s == QStringLiteral("PlayStation 3")) {
        return 135.0 / 170;
    }
    if (s == QStringLiteral("Game Boy Advance") || s == QStringLiteral("PC Engine")) {
        return 1.0;
    }
    if (IsPcSystem(s)) {
        return 2.0 / 3;
    }
    return 135.0 / 190;
}

double BoxArtBox::FrameAspect() const {
    // A spine is drawn upright on the shelf: a narrow strip, about one fourteenth of its height.
    return spine ? 1.0 / 14 : CaseAspect();
}

void BoxArtBox::SetSpine(bool on) {
    if (spine == on) {
        return;
    }
    spine = on;
    if (!picture.isNull()) {
        FitFrame();
    }
    update();
}

void BoxArtBox::SpineFromChosen() {
    if (chosen < 0 || chosen >= shown.size() || shown[chosen].candidate.picture.isNull()) {
        Play(3);
        return;
    }
    const Art::Candidate& c = shown[chosen].candidate;
    spine = true;
    TakePicture(c.picture, c.source, c.label);
}

void BoxArtBox::Keep() {
    if (web) {
        if (picture.isNull()) {
            Play(3);
            return;
        }
        (spine ? pending_spine : pending_cover) = picture.copy(crop.toAlignedRect());
        Play(1);
        if (spine) {
            // The cover may still be wanted from the same picture.
            SetSpine(false);
        }
        update();
        return;
    }
    if (chosen < 0 || chosen >= shown.size()) {
        Play(3);
        return;
    }
    pending_cover = shown[chosen].candidate.picture;
    Play(1);
    update();
}

void BoxArtBox::Save() {
    if (pending_cover.isNull() && pending_spine.isNull()) {
        Play(3);
        return;
    }
    if (!pending_cover.isNull()) {
        if (!Art::SaveChosen(game.shared, game.id, pending_cover)) {
            Play(3);
            web_said = QStringLiteral("Couldn't save the cover. Check that Furoshiki's data folder can be written");
            update();
            return;
        }
        qInfo("box art: %s: cover chosen (%dx%d)", qUtf8Printable(game.id), pending_cover.width(), pending_cover.height());
        pending_cover = QImage();
    }
    if (!pending_spine.isNull()) {
        if (!Art::SaveChosenSpine(game.shared, game.id, pending_spine)) {
            Play(3);
            web_said = QStringLiteral("Couldn't save the spine. Check that Furoshiki's data folder can be written");
            update();
            return;
        }
        qInfo("box art: %s: spine chosen (%dx%d)", qUtf8Printable(game.id), pending_spine.width(), pending_spine.height());
        pending_spine = QImage();
    }
    Play(1);
    if (kept) {
        kept(game.id);
    }
    Advance(true);
}

void BoxArtBox::Skip() {
    Play(0);
    Advance(false);
}

void BoxArtBox::Advance(bool saved) {
    // In a run the box stays up and shows the next game; at its end, or alone, it goes.
    Game following;
    if (next && next(following)) {
        lister->Stop();
        Load(following);
        return;
    }
    Leave(saved);
}

void BoxArtBox::ShowWeb() {
    web = true;
    hover_hit = -1;
    Place();
    update();
}

void BoxArtBox::OpenBrowser() {
    const QString query = web_edit->text().trimmed();
    if (query.isEmpty()) {
        Play(3);
        return;
    }
    QUrl url(QStringLiteral("https://www.google.com/search"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("tbm"), QStringLiteral("isch"));
    q.addQueryItem(QStringLiteral("q"), query);
    url.setQuery(q);
    QDesktopServices::openUrl(url);
    Play(1);
}

void BoxArtBox::TakePicture(const QImage& picture_, const QString& from, const QString& where) {
    if (picture_.isNull() || picture_.width() < 40 || picture_.height() < 40) {
        return;
    }
    picture = picture_.height() > 2400 ? picture_.scaledToHeight(2400, Qt::SmoothTransformation) : picture_;
    picture_from = from;
    picture_where = where;
    web_said.clear();
    web = true;
    FitFrame();
    Place();
    update();
}

void BoxArtBox::Paste() {
    const QMimeData* data = QGuiApplication::clipboard()->mimeData();
    if (data == nullptr) {
        return;
    }
    if (data->hasImage()) {
        const QImage image = qvariant_cast<QImage>(data->imageData());
        QString where;
        if (data->hasUrls() && !data->urls().isEmpty()) {
            where = data->urls().first().toString();
        }
        TakePicture(image, QStringLiteral("From the clipboard"), where);
        return;
    }
    if (data->hasUrls() && !data->urls().isEmpty()) {
        const QUrl url = data->urls().first();
        if (url.isLocalFile()) {
            TakePicture(QImage(url.toLocalFile()), QStringLiteral("From the clipboard"), QFileInfo(url.toLocalFile()).fileName());
        } else {
            Download(url, QStringLiteral("From the clipboard"));
        }
        return;
    }
    const QUrl url(data->text().trimmed());
    if (url.scheme() == QStringLiteral("https") || url.scheme() == QStringLiteral("http")) {
        Download(url, QStringLiteral("From the clipboard"));
    }
}

void BoxArtBox::Download(const QUrl& url, const QString& from) {
    if (url.scheme() != QStringLiteral("https") && url.scheme() != QStringLiteral("http")) {
        return;
    }
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "Furoshiki");
    request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    web_said = QStringLiteral("Downloading…");
    update();
    const int gen = generation;
    QNetworkReply* reply = net->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, from, gen] {
        reply->deleteLater();
        if (gen != generation || leaving || !isVisible()) {
            return;
        }
        QImage image;
        if (reply->error() == QNetworkReply::NoError) {
            const QByteArray bytes = reply->read(20ll * 1024 * 1024 + 1);
            if (bytes.size() <= 20ll * 1024 * 1024) {
                image.loadFromData(bytes);
            }
        }
        if (image.isNull()) {
            web_said = QStringLiteral("Couldn't download a picture from %1").arg(url.host());
            Play(3);
            update();
            return;
        }
        TakePicture(image, from, url.host() + url.path());
    });
}

void BoxArtBox::ChooseFile() {
    const QString start = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString file = QFileDialog::getOpenFileName(window(), QStringLiteral("Choose a picture"), start,
                                                      QStringLiteral("Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
    parentWidget()->setFocus();
    if (file.isEmpty()) {
        return;
    }
    const QImage image(file);
    if (image.isNull()) {
        web_said = QStringLiteral("Couldn't read %1 as a picture").arg(QFileInfo(file).fileName());
        Play(3);
        update();
        return;
    }
    TakePicture(image, QStringLiteral("From a file"), QFileInfo(file).fileName());
}

void BoxArtBox::FitFrame() {
    // The largest frame of the case's shape inside the picture, in its middle; the whole picture
    // when it is that shape already.
    const QSizeF size = picture.size();
    const double aspect = FrameAspect(), own = size.width() / size.height();
    if (std::fabs(own - aspect) / aspect < 0.04) {
        crop = QRectF(QPointF(0, 0), size);
        return;
    }
    const QSizeF frame = own > aspect ? QSizeF(size.height() * aspect, size.height()) : QSizeF(size.width(), size.width() / aspect);
    // A wide picture is most often a whole sleeve, back, spine and front: the front is at the
    // right and the spine in the middle.
    const double x = !spine && own > aspect * 1.6 ? size.width() - frame.width() : (size.width() - frame.width()) / 2;
    crop = QRectF(QPointF(x, (size.height() - frame.height()) / 2), frame);
}

QRectF BoxArtBox::CropArea() const {
    return QRectF(WebAside + Edge, 144, BoxW - WebAside - 2 * Edge, 330);
}

QRectF BoxArtBox::PictureInCrop() const {
    return Fitted(picture.size(), CropArea().adjusted(8, 8, -8, -8));
}

void BoxArtBox::Place() {
    if (parentWidget() != nullptr) {
        setGeometry(parentWidget()->rect());
    }
    const QRectF panel = Panel();
    const double s = std::max(0.01, style.scale);
    const auto put = [&](QLineEdit* edit, const QRectF& at, bool on) {
        if (!on || !isVisible() || leaving || clock.elapsed() < OpenTime) {
            edit->hide();
            return;
        }
        edit->setGeometry(QRectF(panel.left() + at.left() * s, panel.top() + at.top() * s, at.width() * s, at.height() * s).toRect());
        edit->show();
    };
    put(search_edit, QRectF(Edge, 380, AsideW - 2 * Edge, 34), !web);
    put(web_edit, QRectF(Edge, 124, 520, 38), web);
}

QRectF BoxArtBox::Panel() const {
    const double s = std::max(0.01, style.scale);
    return QRectF((width() - BoxW * s) / 2, (height() - BoxH * s) / 2, BoxW * s, BoxH * s);
}

QPointF BoxArtBox::Box(const QPointF& at) const {
    const QRectF panel = Panel();
    const double s = std::max(0.01, style.scale);
    return QPointF((at.x() - panel.left()) / s, (at.y() - panel.top()) / s);
}

int BoxArtBox::HitAt(const QPointF& box) const {
    for (int i = static_cast<int>(hits.size()) - 1; i >= 0; --i) {
        if (hits[i].area.contains(box)) {
            return i;
        }
    }
    return -1;
}

void BoxArtBox::ClickAt(const QPointF& at) {
    const int hit = HitAt(at);
    if (hit >= 0 && hits[hit].act) {
        const auto act = hits[hit].act;
        act();
    } else if (!QRectF(0, 0, BoxW, BoxH).contains(at)) {
        Play(2);
        Leave(false); // a click outside the card
    }
    update();
}

void BoxArtBox::MoveChoice(int dx, int dy) {
    // To the nearest candidate in that direction, as drawn.
    QRectF from;
    for (const Hit& hit : hits) {
        if (hit.cell == chosen) {
            from = hit.area;
        }
    }
    if (from.isNull()) {
        chosen = shown.isEmpty() ? -1 : 0;
        return;
    }
    int best = -1;
    double best_score = 1e18;
    for (const Hit& hit : hits) {
        if (hit.cell < 0 || hit.cell == chosen) {
            continue;
        }
        const QPointF d = hit.area.center() - from.center();
        const double along = dx != 0 ? d.x() * dx : d.y() * dy, across = dx != 0 ? std::fabs(d.y()) : std::fabs(d.x());
        if (along <= 1) {
            continue;
        }
        const double score = along + across * 3;
        if (score < best_score) {
            best_score = score;
            best = hit.cell;
        }
    }
    if (best < 0) {
        Play(3);
        return;
    }
    chosen = best;
    picked = true;
    Play(0);
    // Kept in sight.
    for (const Hit& hit : hits) {
        if (hit.cell == chosen) {
            if (hit.area.top() < HeadH + 20) {
                scroll = std::max(0.0, scroll - (HeadH + 20 - hit.area.top()));
            } else if (hit.area.bottom() > FootTop - 10) {
                scroll = std::min(scroll_max, scroll + hit.area.bottom() - (FootTop - 10));
            }
        }
    }
}

bool BoxArtBox::Key(int key) {
    if (!IsOpen()) {
        return false;
    }
    keys_on = true;
    hover_hit = -1;
    switch (key) {
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        Play(2);
        if (web) {
            web = false;
            Place();
        } else {
            Leave(false);
        }
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        // Ctrl+Enter saves what was chosen; Enter chooses the cover or spine in hand.
        if (QGuiApplication::keyboardModifiers() & Qt::ControlModifier) {
            Save();
        } else {
            Keep();
        }
        break;
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
        if (!web) {
            MoveChoice(key == Qt::Key_Left ? -1 : key == Qt::Key_Right ? 1 : 0, key == Qt::Key_Up ? -1 : key == Qt::Key_Down ? 1 : 0);
        } else if (!picture.isNull()) {
            // The frame moved a little on the picture.
            const double step = picture.height() / 60.0;
            crop.translate(key == Qt::Key_Left ? -step : key == Qt::Key_Right ? step : 0, key == Qt::Key_Up ? -step : key == Qt::Key_Down ? step : 0);
            crop.moveLeft(std::clamp(crop.left(), 0.0, picture.width() - crop.width()));
            crop.moveTop(std::clamp(crop.top(), 0.0, picture.height() - crop.height()));
        }
        break;
    case Qt::Key_W:
    case Qt::Key_Tab:
        Play(1);
        if (web) {
            web = false;
            Place();
        } else {
            ShowWeb();
        }
        break;
    case Qt::Key_Q:
        // The browser view between the cover and the spine; from the sources, the chosen
        // picture's spine.
        Play(1);
        if (web) {
            SetSpine(!spine);
        } else {
            SpineFromChosen();
        }
        break;
    case Qt::Key_S:
        if (!game.step.isEmpty()) {
            Skip();
        }
        break;
    case Qt::Key_V:
        if (web) {
            Paste();
        }
        break;
    case Qt::Key_Slash:
        (web ? web_edit : search_edit)->setFocus();
        (web ? web_edit : search_edit)->selectAll();
        break;
    default:
        break;
    }
    update();
    return true; // every key is its own while it is up
}

bool BoxArtBox::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        Place();
    }
    if ((watched == search_edit || watched == web_edit) && event->type() == QEvent::KeyPress) {
        const auto* press = static_cast<QKeyEvent*>(event);
        if (press->key() == Qt::Key_Escape) {
            parentWidget()->setFocus();
            return true;
        }
        if (watched == web_edit && press->matches(QKeySequence::Paste) && QGuiApplication::clipboard()->mimeData() != nullptr &&
            QGuiApplication::clipboard()->mimeData()->hasImage()) {
            Paste(); // a picture pasted where the search is typed is still the picture
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void BoxArtBox::mousePressEvent(QMouseEvent* event) {
    event->accept(); // nothing under the box takes a click while it is up
    if (event->button() == Qt::BackButton) {
        Key(Qt::Key_Escape);
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    keys_on = false;
    const QPointF at = Box(event->position());
    if (web && !picture.isNull() && PictureInCrop().contains(at)) {
        dragging = true;
        drag_from = at;
        crop_from = crop;
        return;
    }
    const int hit = HitAt(at);
    if (hit >= 0 && hits[hit].act && hits[hit].cell < 0) {
        Play(1);
    }
    ClickAt(at);
}

void BoxArtBox::mouseMoveEvent(QMouseEvent* event) {
    const QPointF at = Box(event->position());
    if (dragging) {
        const QRectF shown_at = PictureInCrop();
        const double k = picture.width() / std::max(1.0, shown_at.width());
        QRectF moved = crop_from.translated((at - drag_from) * k);
        moved.moveLeft(std::clamp(moved.left(), 0.0, picture.width() - moved.width()));
        moved.moveTop(std::clamp(moved.top(), 0.0, picture.height() - moved.height()));
        crop = moved;
        update();
        return;
    }
    const int hit = HitAt(at);
    if (hit != hover_hit || keys_on) {
        hover_hit = hit;
        keys_on = false;
        update();
    }
    const bool on_picture = web && !picture.isNull() && PictureInCrop().contains(at);
    setCursor(on_picture ? Qt::SizeAllCursor : hit >= 0 && hits[hit].act ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void BoxArtBox::mouseReleaseEvent(QMouseEvent* event) {
    dragging = false;
    event->accept();
}

void BoxArtBox::wheelEvent(QWheelEvent* event) {
    event->accept();
    const double turn = event->angleDelta().y() / 120.0;
    const QPointF at = Box(event->position());
    if (web && !picture.isNull() && PictureInCrop().contains(at)) {
        // The frame made smaller or larger round its middle, its shape kept.
        const QPointF middle = crop.center();
        const double most = std::min(picture.width() / crop.width(), picture.height() / crop.height()) * crop.width();
        const double wide = std::clamp(crop.width() * std::pow(0.92, turn), most * 0.25, most);
        QRectF next(0, 0, wide, wide * crop.height() / crop.width());
        next.moveCenter(middle);
        next.moveLeft(std::clamp(next.left(), 0.0, picture.width() - next.width()));
        next.moveTop(std::clamp(next.top(), 0.0, picture.height() - next.height()));
        crop = next;
    } else if (!web) {
        scroll = std::clamp(scroll - turn * 60, 0.0, scroll_max);
        hover_hit = -1;
    }
    update();
}

void BoxArtBox::dragEnterEvent(QDragEnterEvent* event) {
    if (IsOpen() && (event->mimeData()->hasImage() || event->mimeData()->hasUrls())) {
        event->acceptProposedAction();
    }
}

void BoxArtBox::dropEvent(QDropEvent* event) {
    const QMimeData* data = event->mimeData();
    if (data->hasImage()) {
        TakePicture(qvariant_cast<QImage>(data->imageData()), QStringLiteral("Dropped"),
                    data->hasUrls() && !data->urls().isEmpty() ? data->urls().first().toString() : QString());
    } else if (data->hasUrls() && !data->urls().isEmpty()) {
        const QUrl url = data->urls().first();
        if (url.isLocalFile()) {
            TakePicture(QImage(url.toLocalFile()), QStringLiteral("Dropped"), QFileInfo(url.toLocalFile()).fileName());
        } else {
            web = true;
            Download(url, QStringLiteral("Dropped"));
        }
    }
    event->acceptProposedAction();
    Place();
}

void BoxArtBox::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const qint64 t = clock.elapsed();
    const double shown_k = leaving ? 1 - EaseOut(static_cast<double>(t - left_at) / CloseTime) : EaseOut(static_cast<double>(t) / OpenTime);
    // What is behind, softened and dimmed.
    p.setOpacity(shown_k);
    if (!behind.isNull()) {
        p.drawPixmap(rect(), behind);
    }
    p.fillRect(rect(), QColor(0, 0, 0, behind.isNull() ? 145 : 110));
    const double s = std::max(0.01, style.scale);
    QRectF panel = Panel();
    panel.translate(0, (1 - shown_k) * 14 * s);
    // Its shadow, then the card.
    for (int i = 4; i >= 1; --i) {
        QPainterPath shadow;
        shadow.addRoundedRect(panel.adjusted(-i * 3 * s, -i * 2 * s, i * 3 * s, i * 5 * s), (10 + i * 3) * s, (10 + i * 3) * s);
        p.fillPath(shadow, QColor(0, 0, 0, 22));
    }
    QPainterPath card;
    card.addRoundedRect(panel, 10 * s, 10 * s);
    p.fillPath(card, style.ground);
    p.setClipPath(card);
    p.fillRect(QRectF(panel.left(), panel.top(), panel.width(), 3 * s), style.accent);

    p.translate(panel.topLeft());
    p.scale(s, s);
    hits.clear();

    // The head: what this is for, the game, its console and ID, and the way out.
    const QFont caption = style.head, title = Sized(style.row, 24, QFont::DemiBold);
    Put(p, caption, Edge, 34, game.step.isEmpty() ? QStringLiteral("BOX ART") : QStringLiteral("BOX ART · ") + game.step, style.muted);
    Put(p, title, Edge, 66, Fit(game.title, title, BoxW - 2 * Edge - (game.step.isEmpty() ? 140 : 250)), style.ink);
    QString where = game.console;
    if (!game.id.isEmpty() && !game.id.startsWith(QStringLiteral("LINES-"))) {
        where += QStringLiteral(" · ") + game.id;
    }
    Put(p, style.mono, Edge, 88, where.toUpper(), style.ink);
    const auto button = [&](const QRectF& area, const QString& said, bool filled, std::function<void()> act) {
        const int index = static_cast<int>(hits.size());
        const bool over = index == hover_hit && !keys_on;
        QPainterPath path;
        path.addRoundedRect(area.adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
        if (filled) {
            p.fillPath(path, over ? Mix(style.accent, style.ink, 0.15) : style.accent);
            Put(p, style.mono, area.center().x(), area.center().y() + 4, said, style.ground, 2);
        } else {
            p.fillPath(path, over ? Faded(style.ink, 0.08) : Qt::transparent);
            p.setPen(QPen(over ? style.ink : Faded(style.ink, 0.4), 1));
            p.drawPath(path);
            Put(p, style.mono, area.center().x(), area.center().y() + 4, said, style.ink, 2);
        }
        hits.append({area, std::move(act), -1});
    };
    button(QRectF(BoxW - Edge - 96, 26, 96, 34), QStringLiteral("CLOSE"), false, [this] { Leave(false); });
    if (!game.step.isEmpty()) {
        button(QRectF(BoxW - Edge - 96 - 10 - 96, 26, 96, 34), QStringLiteral("SKIP"), false, [this] { Skip(); });
    }
    p.setPen(QPen(style.rule, 1));
    p.drawLine(QPointF(0, HeadH), QPointF(BoxW, HeadH));
    p.drawLine(QPointF(0, FootTop), QPointF(BoxW, FootTop));

    if (web) {
        PaintWeb(p);
        button(QRectF(Edge, FootTop + 14, 140, 38), QStringLiteral("‹ SOURCES"), false, [this] {
            web = false;
            Place();
        });
        const QRectF area = CropArea();
        button(QRectF(area.left(), FootTop - 58, area.width(), 40), spine ? QStringLiteral("USE THIS SPINE") : QStringLiteral("USE THIS COVER"), false, [this] { Keep(); });
        if (picture.isNull()) {
            hits.last().act = nullptr;
            p.fillRect(hits.last().area, Faded(style.ground, 0.55));
        }
    } else {
        PaintSources(p);
        // The foot: what is chosen, the other way, and keeping it.
        if (chosen >= 0 && chosen < shown.size()) {
            const Art::Candidate& c = shown[chosen].candidate;
            Put(p, style.row, Edge, FootTop + (pending_cover.isNull() && pending_spine.isNull() ? 38 : 30), Fit(c.label + QStringLiteral(" from ") + c.source, style.row, BoxW - 2 * Edge - 830), style.ink);
        }
        button(QRectF(BoxW - Edge - 690, FootTop + 14, 180, 38), QStringLiteral("SPINE"), false, [this] { SpineFromChosen(); });
        if (chosen < 0) {
            hits.last().act = nullptr;
            p.fillRect(hits.last().area, Faded(style.ground, 0.55));
        }
        button(QRectF(BoxW - Edge - 500, FootTop + 14, 180, 38), QStringLiteral("SEARCH THE WEB"), false, [this] { ShowWeb(); });
        button(QRectF(BoxW - Edge - 310, FootTop + 14, 180, 38), QStringLiteral("USE THIS COVER"), false, [this] { Keep(); });
        if (chosen < 0) {
            hits.last().act = nullptr;
            p.fillRect(hits.last().area, Faded(style.ground, 0.55));
        }
    }
    // What USE THIS chose, and SAVE, which writes it.
    const QString staged = !pending_cover.isNull() && !pending_spine.isNull() ? QStringLiteral("COVER AND SPINE CHOSEN")
                           : !pending_cover.isNull()                        ? QStringLiteral("COVER CHOSEN")
                           : !pending_spine.isNull()                        ? QStringLiteral("SPINE CHOSEN")
                                                                            : QString();
    if (!staged.isEmpty()) {
        // Beside ‹ SOURCES in the browser view; under the chosen picture's name in the sources.
        Put(p, style.mono, web ? Edge + 160 : Edge, web ? FootTop + 38 : FootTop + 54, staged, style.accent);
    }
    button(QRectF(BoxW - Edge - 120, FootTop + 14, 120, 38), QStringLiteral("SAVE"), true, [this] { Save(); });
    if (pending_cover.isNull() && pending_spine.isNull()) {
        hits.last().act = nullptr;
        p.fillRect(hits.last().area, Faded(style.ground, 0.55));
    }
}

void BoxArtBox::PaintSources(QPainter& p) {
    const double s = std::max(0.01, style.scale);
    // The left column: the cover on the shelf now, the name searched for, each source's state.
    p.fillRect(QRectF(0, HeadH, AsideW, FootTop - HeadH), style.raised.alpha() > 0 ? style.raised : style.ground);
    p.setPen(QPen(style.rule, 1));
    p.drawLine(QPointF(AsideW, HeadH), QPointF(AsideW, FootTop));
    Put(p, style.head, Edge, HeadH + 30, QStringLiteral("ON THE SHELF NOW"), style.muted);
    const QRectF now_room(Edge, HeadH + 42, 150, 196);
    const QPixmap current = game.current ? game.current() : QPixmap();
    if (!current.isNull()) {
        const QRectF at = Fitted(current.size(), now_room);
        p.drawPixmap(at, current, current.rect());
    } else {
        p.setPen(QPen(Faded(style.ink, 0.3), 1, Qt::DashLine));
        p.drawRoundedRect(now_room, 6, 6);
        Put(p, style.mono_small, now_room.center().x(), now_room.center().y() + 4, QStringLiteral("NONE"), style.muted, 2);
    }
    Put(p, style.head, Edge, 370, QStringLiteral("SEARCH FOR"), style.muted);
    if (search_edit->isHidden()) {
        QPainterPath field;
        field.addRoundedRect(QRectF(Edge, 380, AsideW - 2 * Edge, 34), 6, 6);
        p.fillPath(field, style.ground);
        p.setPen(QPen(style.accent, 1));
        p.drawPath(field);
        Put(p, style.row, Edge + 10, 402, Fit(search_edit->text(), style.row, AsideW - 2 * Edge - 20), style.ink);
    }
    Put(p, style.head, Edge, 446, QStringLiteral("SOURCES"), style.muted);
    double y = 468;
    for (const auto& [name, state] : lister->SourceStates()) {
        if (y > FootTop - 10) {
            break;
        }
        const bool idle = state == QStringLiteral("needs an account") || state == QStringLiteral("off") || state == QStringLiteral("not a Steam game");
        // The state beside the source's name, or under it where both do not fit.
        const QFontMetricsF metrics(style.mono_small);
        const double room = AsideW - 2 * Edge;
        const bool apart = metrics.horizontalAdvance(name.toUpper()) + metrics.horizontalAdvance(state.toUpper()) + 12 > room;
        Put(p, style.mono_small, Edge, y, Fit(name.toUpper(), style.mono_small, room), idle ? style.muted : style.ink);
        if (apart) {
            y += 16;
        }
        const bool found = state.endsWith(QStringLiteral("found")) && !state.startsWith(QStringLiteral("nothing"));
        Put(p, style.mono_small, AsideW - Edge, y, state.toUpper(), found ? style.ink : style.muted, 1);
        y += 22;
    }

    // The pictures, by source.
    const QRectF room(AsideW, HeadH, BoxW - AsideW, FootTop - HeadH);
    p.save();
    p.setClipRect(room);
    const double left = AsideW + Edge, right = BoxW - Edge;
    const int columns = std::max(1, static_cast<int>((right - left + CellGap) / (CellW + CellGap)));
    y = HeadH + 30 - scroll;
    QString source;
    int column = 0;
    const int dpr_w = static_cast<int>(std::lround(CellW * s * devicePixelRatioF())), dpr_h = static_cast<int>(std::lround(CellH * s * devicePixelRatioF()));
    for (int i = 0; i < shown.size(); ++i) {
        Shown& one = shown[i];
        if (one.candidate.source != source) {
            if (!source.isEmpty()) {
                y += CellH + CellText + 28;
            }
            source = one.candidate.source;
            int count = 0;
            for (const Shown& other : shown) {
                count += other.candidate.source == source ? 1 : 0;
            }
            Put(p, style.head, left, y, QStringLiteral("%1 · %2").arg(source.toUpper()).arg(count), style.muted);
            y += 14;
            column = 0;
        } else if (column == columns) {
            column = 0;
            y += CellH + CellText + 16;
        }
        const QRectF cell(left + column * (CellW + CellGap), y, CellW, CellH);
        ++column;
        const QSize target_px(dpr_w, dpr_h);
        if (one.thumb.isNull() || one.thumb_target != target_px) {
            QImage scaled = one.candidate.picture.scaled(dpr_w, dpr_h, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            one.thumb = QPixmap::fromImage(scaled);
            one.thumb.setDevicePixelRatio(devicePixelRatioF() * s);
            one.thumb_target = target_px;
        }
        const QSizeF size(one.thumb.width() / (devicePixelRatioF() * s), one.thumb.height() / (devicePixelRatioF() * s));
        const QRectF art = Fitted(size, cell);
        const int index = static_cast<int>(hits.size());
        const bool over = index == hover_hit && !keys_on;
        p.setOpacity(i == chosen || over ? 1.0 : 0.82);
        p.drawPixmap(art.topLeft(), one.thumb);
        p.setOpacity(1);
        if (i == chosen) {
            p.setPen(QPen(style.ink, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(art.adjusted(-4, -4, 4, 4), 5, 5);
        } else if (over) {
            p.setPen(QPen(Faded(style.ink, 0.4), 1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(art.adjusted(-4, -4, 4, 4), 5, 5);
        }
        Put(p, style.mono_small, cell.left(), cell.bottom() + 20, Fit(one.candidate.label, style.mono_small, CellW + CellGap - 6), style.ink);
        Put(p, style.mono_small, cell.left(), cell.bottom() + 36, Fit(one.candidate.meta.toUpper(), style.mono_small, CellW + CellGap - 6), style.muted);
        hits.append({cell.adjusted(-4, -4, 4, CellText), [this, i] {
            chosen = i;
            picked = true;
        }, i});
    }
    const double bottom = shown.isEmpty() ? y : y + CellH + CellText + 10;
    scroll_max = std::max(0.0, bottom + scroll - (FootTop - 10));
    scroll = std::clamp(scroll, 0.0, scroll_max);
    if (shown.isEmpty()) {
        const QString said = lister->Busy() ? QStringLiteral("Looking in every source…") : QStringLiteral("No source has a cover for this game");
        Put(p, style.row, room.center().x(), room.center().y(), said, style.muted, 2);
    } else if (lister->Busy()) {
        Put(p, style.mono_small, right, HeadH + 30, QStringLiteral("LOOKING…"), style.muted, 1);
    }
    p.restore();
}

void BoxArtBox::PaintWeb(QPainter& p) {
    const auto button = [&](const QRectF& area, const QString& said, std::function<void()> act) {
        const int index = static_cast<int>(hits.size());
        const bool over = index == hover_hit && !keys_on;
        QPainterPath path;
        path.addRoundedRect(area.adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
        p.fillPath(path, over ? Faded(style.ink, 0.08) : Qt::transparent);
        p.setPen(QPen(over ? style.ink : Faded(style.ink, 0.4), 1));
        p.drawPath(path);
        Put(p, style.mono, area.center().x(), area.center().y() + 4, said, style.ink, 2);
        hits.append({area, std::move(act), -1});
    };
    // The search, and where it is opened.
    if (web_edit->isHidden()) {
        QPainterPath field;
        field.addRoundedRect(QRectF(Edge, 124, 520, 38), 6, 6);
        p.fillPath(field, style.ground);
        p.setPen(QPen(style.accent, 1));
        p.drawPath(field);
        Put(p, style.row, Edge + 10, 148, Fit(web_edit->text(), style.row, 500), style.ink);
    }
    button(QRectF(Edge + 532, 124, WebAside - 2 * Edge - 532, 38), QStringLiteral("OPEN IN BROWSER"), [this] { OpenBrowser(); });
    Put(p, style.row, Edge, 198, QStringLiteral("Copy a picture in your browser, or drop one here"), style.muted);

    // The picture taken, or the place for one.
    const QRectF drop(Edge, 214, WebAside - 2 * Edge, FootTop - 214 - 24);
    p.setPen(QPen(Faded(style.ink, 0.35), 1, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(drop, 10, 10);
    if (picture.isNull()) {
        if (!web_said.isEmpty()) {
            Put(p, style.row, drop.center().x(), drop.center().y() - 30, Fit(web_said, style.row, drop.width() - 40), style.muted, 2);
        }
        button(QRectF(drop.center().x() - 178, drop.center().y() - 10, 170, 38), QStringLiteral("PASTE"), [this] { Paste(); });
        button(QRectF(drop.center().x() + 8, drop.center().y() - 10, 170, 38), QStringLiteral("CHOOSE A FILE"), [this] { ChooseFile(); });
    } else {
        const QRectF art = Fitted(picture.size(), QRectF(drop.left() + 28, drop.top() + 24, 220, drop.height() - 48));
        p.drawImage(art, picture);
        const double x = art.right() + 32;
        Put(p, style.head, x, drop.top() + 46, picture_from.toUpper(), style.muted);
        Put(p, style.row, x, drop.top() + 76, QStringLiteral("%1 × %2").arg(picture.width()).arg(picture.height()), style.ink);
        if (!picture_where.isEmpty()) {
            Put(p, style.mono_small, x, drop.top() + 100, Fit(picture_where, style.mono_small, drop.right() - x - 20), style.muted);
        }
        if (!web_said.isEmpty()) {
            Put(p, style.mono_small, x, drop.top() + 124, Fit(web_said, style.mono_small, drop.right() - x - 20), style.muted);
        }
        button(QRectF(x, drop.top() + 146, 150, 38), QStringLiteral("PASTE"), [this] { Paste(); });
        button(QRectF(x + 162, drop.top() + 146, 170, 38), QStringLiteral("CHOOSE A FILE"), [this] { ChooseFile(); });
    }

    // The frame on the case's shape.
    p.fillRect(QRectF(WebAside, HeadH, BoxW - WebAside, FootTop - HeadH), style.raised.alpha() > 0 ? style.raised : style.ground);
    p.setPen(QPen(style.rule, 1));
    p.drawLine(QPointF(WebAside, HeadH), QPointF(WebAside, FootTop));
    // Which part of the box is framed: two tabs, the one on filled.
    const auto tab = [&](const QRectF& at, const QString& said, bool on, std::function<void()> act) {
        const int index = static_cast<int>(hits.size());
        const bool over = index == hover_hit && !keys_on;
        QPainterPath path;
        path.addRoundedRect(at.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        if (on) {
            p.fillPath(path, style.ink);
            Put(p, style.mono, at.center().x(), at.center().y() + 4, said, style.ground, 2);
        } else {
            p.fillPath(path, over ? Faded(style.ink, 0.08) : Qt::transparent);
            p.setPen(QPen(over ? style.ink : Faded(style.ink, 0.4), 1));
            p.drawPath(path);
            Put(p, style.mono, at.center().x(), at.center().y() + 4, said, style.ink, 2);
        }
        hits.append({at, std::move(act), -1});
    };
    const double tab_w = (BoxW - WebAside - 2 * Edge - 8) / 2;
    tab(QRectF(WebAside + Edge, 112, tab_w, 30), QStringLiteral("COVER"), !spine, [this] { SetSpine(false); });
    tab(QRectF(WebAside + Edge + tab_w + 8, 112, tab_w, 30), QStringLiteral("SPINE"), spine, [this] { SetSpine(true); });
    const QRectF area = CropArea();
    QPainterPath well;
    well.addRoundedRect(area, 6, 6);
    p.fillPath(well, Mix(style.ground, QColor(0, 0, 0), 0.35));
    if (!picture.isNull()) {
        const QRectF at = PictureInCrop();
        p.drawImage(at, picture);
        const double k = at.width() / picture.width();
        const QRectF frame(at.left() + crop.left() * k, at.top() + crop.top() * k, crop.width() * k, crop.height() * k);
        QPainterPath outside;
        outside.addRect(at);
        QPainterPath inside;
        inside.addRect(frame);
        p.fillPath(outside.subtracted(inside), QColor(0, 0, 0, 150));
        p.setPen(QPen(style.ink, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(frame);
        Put(p, style.mono_small, area.left(), area.bottom() + 20, QStringLiteral("DRAG TO MOVE · WHEEL TO RESIZE"), style.muted);
    }
}

} // namespace Home
