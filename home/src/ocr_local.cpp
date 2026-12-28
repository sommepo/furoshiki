// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_local.h"
#include "ocr_engines.h"

#include <algorithm>
#include <deque>
#include <memory>
#include <mutex>
#include <QCoreApplication>
#include <QBuffer>
#include <QDateTime>
#include <QEventLoop>
#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QThread>

#include "google_lens.h"
#include "library.h"
#include "meiki_ocr.h"
#include "one_ocr.h"
#include "screen_ai.h"
#include "vocr_ocr.h"
#include "ocr/ocr_text.h"

namespace Home {

namespace {

/// The engine's own thread: every read is one job there, one at a time, the engine opened at
/// the first and kept.
class EngineThread : public QObject {
public:
    static EngineThread& Instance() {
        static EngineThread* one = [] {
            auto* made = new EngineThread();
            auto* thread = new QThread();
            thread->setObjectName(QStringLiteral("ocr-engine"));
            made->moveToThread(thread);
            thread->start(QThread::LowPriority);
            // The thread is left to the process's end: a read may be running in it.
            return made;
        }();
        return *one;
    }

    /// Runs `job` on the engine's thread with the engine (null with why it could not open).
    void Run(std::function<void(Ocr::Engine* engine, const QString& error)> job) {
        QMetaObject::invokeMethod(this, [this, job = std::move(job)]() mutable {
            // Google Lens waits for its answer in an event loop of its own, in which the next job
            // arrives. It is run after the one that reads, whose engine it may replace.
            waiting.push_back(std::move(job));
            if (reading) {
                return;
            }
            reading = true;
            while (!waiting.empty()) {
                const auto next = std::move(waiting.front());
                waiting.pop_front();
                RunNow(next);
            }
            reading = false;
        }, Qt::QueuedConnection);
    }

    void Reset() {
        std::lock_guard guard(lock);
        reset = true;
    }

    /// The engine read with: a Lines::OcrSettings::builtin_engine.
    void SetReader(const QString& id) {
        std::lock_guard guard(lock);
        chosen_once = true;
        if (id != reader) {
            reader = id;
            reset = true;
        }
    }

    QString Reader() {
        std::lock_guard guard(lock);
        if (!chosen_once) {
            // Before any client was set up: the engine the settings name.
            reader = Lines::Load(SharedFolder()).ocr.builtin_engine;
            chosen_once = true;
        }
        return reader;
    }

private:
    void RunNow(const std::function<void(Ocr::Engine* engine, const QString& error)>& job) {
        const QString stored = Reader();
        {
            std::lock_guard guard(lock);
            if (reset) {
                engine.reset();
                failed.clear();
                reset = false;
            }
        }
        if (!engine && failed.isEmpty()) {
            const QString chosen = OcrEngines::Chosen(stored);
            QString why;
            if (!LocalOcr::Ready(&why, chosen)) {
                job(nullptr, why);
                return;
            }
            std::string error;
            engine = Open(chosen, error);
            if (!engine) {
                failed = QString::fromStdString(error);
                qWarning("ocr: %s", error.c_str());
            }
        }
        job(engine.get(), failed);
    }

    static QString Native(const QString& id) {
        return QDir::toNativeSeparators(OcrEngines::Folder(id));
    }

    static std::unique_ptr<Ocr::Engine> Open(const QString& id, std::string& error) {
        if (id == OcrEngines::ScreenAi) {
            auto made = Ocr::ScreenAi::Open(Native(id).toStdString(), &error);
            if (made) {
                qInfo("ocr: Screen AI reads the text");
            }
            return made;
        }
        if (id == OcrEngines::OneOcr) {
            auto made = Ocr::OneOcr::Open(Native(id).toStdString(), &error);
            if (made) {
                qInfo("ocr: OneOCR reads the text");
            }
            return made;
        }
        if (id == OcrEngines::GoogleLens) {
            qInfo("ocr: Google Lens reads the text (each text area is sent to Google)");
            return std::make_unique<Ocr::GoogleLens>(&LensPicture, &LensPost);
        }
        if (id == OcrEngines::Vocr) {
            auto made = Ocr::Vocr::Open(Native(id).toStdString(), &error, 2);
            if (made) {
                qInfo("ocr: VOCR6 reads the text");
            }
            return made;
        }
        auto made = Ocr::MeikiOcr::Open(Native(OcrEngines::MeikiOcr).toStdString(), &error, 2);
        if (made) {
            qInfo("ocr: meikiocr reads the text");
        }
        return made;
    }

    /// PNG bytes of a picture, for Google Lens.
    static std::string LensPicture(const Ocr::Picture& picture) {
        const QImage image(reinterpret_cast<const uchar*>(picture.pixels), picture.width, picture.height,
                           static_cast<qsizetype>(picture.stride > 0 ? picture.stride : picture.width) * 4, QImage::Format_RGB32);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return png.toStdString();
    }

    /// Google Lens's request sent and its answer waited for, on the engine's thread.
    static bool LensPost(const std::string& address, const std::string& body, std::string& answer, std::string& error) {
        static thread_local QNetworkAccessManager* net = new QNetworkAccessManager();
        QNetworkRequest request{QUrl(QString::fromStdString(address))};
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-protobuf"));
        request.setRawHeader("X-Goog-Api-Key", Ocr::GoogleLens::Key);
        request.setTransferTimeout(20000);
        QNetworkReply* reply = net->post(request, QByteArray::fromStdString(body));
        QEventLoop wait;
        QObject::connect(reply, &QNetworkReply::finished, &wait, &QEventLoop::quit);
        wait.exec();
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError || status != 200) {
            error = status > 0 ? "Google Lens answered " + std::to_string(status)
                               : "couldn't reach Google Lens: " + reply->errorString().toStdString();
            return false;
        }
        answer = reply->readAll().toStdString();
        return true;
    }

    std::unique_ptr<Ocr::Engine> engine;
    /// Jobs that came while one reads (the engine's thread alone).
    std::deque<std::function<void(Ocr::Engine* engine, const QString& error)>> waiting;
    bool reading{};
    QString failed;
    std::mutex lock;
    bool reset{};
    bool chosen_once{};
    QString reader;
};

Ocr::Picture PictureOf(const QImage& image) {
    return Ocr::Picture{image.width(), image.height(), reinterpret_cast<const uint32_t*>(image.constBits()),
                        static_cast<int>(image.bytesPerLine() / 4)};
}

QRectF Clipped(const QRectF& area) {
    return area.intersected(QRectF(0, 0, 1, 1));
}

/// Areas from the top, then from the left: read in that order as one line.
QList<QRectF> InOrder(QList<QRectF> areas) {
    std::stable_sort(areas.begin(), areas.end(), [](const QRectF& a, const QRectF& b) {
        return a.top() != b.top() ? a.top() < b.top() : a.left() < b.left();
    });
    return areas;
}

} // namespace

LocalOcr::LocalOcr(QObject* parent) : QObject(parent) {}

LocalOcr::~LocalOcr() = default;

void LocalOcr::UseReader(const QString& id) {
    const bool known = id == OcrEngines::Vocr || id == OcrEngines::MeikiOcr || id == OcrEngines::ScreenAi || id == OcrEngines::OneOcr ||
                       id == OcrEngines::GoogleLens;
    EngineThread::Instance().SetReader(known ? id : QString());
}

QString LocalOcr::ChosenEngine() {
    return EngineThread::Instance().Reader();
}

QString LocalOcr::EngineName(const QString& stored) {
    const QString id = OcrEngines::Chosen(stored);
    if (id == OcrEngines::Vocr) {
        return QStringLiteral("VOCR6");
    }
    if (id == OcrEngines::ScreenAi) {
        return QStringLiteral("Screen AI");
    }
    if (id == OcrEngines::OneOcr) {
        return QStringLiteral("OneOCR");
    }
    if (id == OcrEngines::GoogleLens) {
        return QStringLiteral("Google Lens");
    }
    return QStringLiteral("meikiocr");
}

bool LocalOcr::Ready(QString* why, const QString& engine) {
    const QString id = OcrEngines::Chosen(engine == QStringLiteral("?") ? ChosenEngine() : engine);
    if (id == OcrEngines::GoogleLens) {
        return true;
    }
    if (id == OcrEngines::Vocr || id == OcrEngines::ScreenAi || id == OcrEngines::OneOcr) {
        if (OcrEngines::Installed(id)) {
            return true;
        }
        if (why) {
            *why = !OcrEngines::Offered(id) ? QStringLiteral("%1 isn't offered for this system. Choose another engine in Settings › OCR").arg(EngineName(id))
                   : id == OcrEngines::OneOcr ? QStringLiteral("OneOCR isn't set up yet. Set it up in Settings › OCR")
                                              : QStringLiteral("%1 isn't downloaded yet. Download it in Settings › OCR").arg(EngineName(id));
        }
        return false;
    }
    if (OcrEngines::Installed(OcrEngines::MeikiOcr)) {
        return true;
    }
    if (why) {
        *why = !OcrEngines::Offered(OcrEngines::MeikiOcr) ? QStringLiteral("meikiocr isn't offered for this system. Choose another engine in Settings › OCR")
                                                          : QStringLiteral("meikiocr isn't downloaded yet. Download it in Settings › OCR");
    }
    return false;
}

void LocalOcr::Reset() {
    EngineThread::Instance().Reset();
}

void LocalOcr::ReadNow(QObject* context, const QImage& picture_, const QList<QRectF>& areas,
                       std::function<void(bool, const QString&, const QList<QRectF>&, const QString&, const QString&)> then) {
    const QImage picture = picture_.convertToFormat(QImage::Format_RGB32);
    QPointer<QObject> back(context);
    EngineThread::Instance().Run([picture, areas, back, then](Ocr::Engine* engine, const QString& error) {
        QString text, speaker;
        QList<QRectF> boxes;
        QString failed = error;
        if (engine && !picture.isNull()) {
            for (const QRectF& area : InOrder(areas)) {
                const QRectF part = Clipped(area);
                const QRect pixels(qRound(part.left() * picture.width()), qRound(part.top() * picture.height()),
                                   std::max(1, qRound(part.width() * picture.width())), std::max(1, qRound(part.height() * picture.height())));
                const QImage cut = picture.copy(pixels.intersected(picture.rect()));
                if (cut.width() < 4 || cut.height() < 4) {
                    continue;
                }
                std::string why;
                Ocr::Picture part_picture = PictureOf(cut);
                part_picture.frame_width = picture.width();
                part_picture.frame_height = picture.height();
                const std::vector<Ocr::Line> lines = engine->Read(part_picture, &why);
                if (!why.empty()) {
                    failed = QString::fromStdString(why);
                    break;
                }
                Ocr::Text clean = Ocr::Clean(lines, cut.width(), cut.height());
                if (const std::u32string name = clean.TakeName(); text.isEmpty() && speaker.isEmpty()) {
                    speaker = QString::fromStdU32String(name);
                }
                const std::u32string joined = clean.Joined();
                text += QString::fromStdU32String(joined);
                const auto places = clean.Boxes();
                // From the part's fractions to the whole picture's.
                const double fx = static_cast<double>(cut.width()) / picture.width();
                const double fy = static_cast<double>(cut.height()) / picture.height();
                const double ox = static_cast<double>(pixels.intersected(picture.rect()).left()) / picture.width();
                const double oy = static_cast<double>(pixels.intersected(picture.rect()).top()) / picture.height();
                for (size_t i = 0; i < joined.size(); ++i) {
                    if (places.size() == joined.size()) {
                        const auto& box = places[i];
                        boxes.append(QRectF(ox + box[0] * fx, oy + box[1] * fy, box[2] * fx, box[3] * fy));
                    } else {
                        boxes.append(QRectF());
                    }
                }
            }
        }
        const bool ok = engine && failed.isEmpty();
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [back, then, ok, text, speaker, boxes, failed] {
                if (back) {
                    then(ok, text, boxes, failed, speaker);
                }
            },
            Qt::QueuedConnection);
    });
}

void LocalOcr::Say(const QString& state_, const QString& error_) {
    if (state == state_ && error == error_) {
        return;
    }
    state = state_;
    error = error_;
    emit StatusChanged();
}

QString LocalOcr::Status() const {
    const QString name = EngineName(OcrEngines::Chosen(ChosenEngine()));
    return (state.isEmpty() ? QStringLiteral("idle") : state) + QStringLiteral(" · ") + name +
           (error.isEmpty() ? QString() : QStringLiteral(" · ") + error);
}

QString LocalOcr::Said() const {
    QString why;
    if (!Ready(&why)) {
        return why;
    }
    const QString name = EngineName(OcrEngines::Chosen(ChosenEngine()));
    if (!error.isEmpty()) {
        return QStringLiteral("OCR error (%1): %2").arg(name, error);
    }
    return state == QStringLiteral("reading") ? QStringLiteral("Reading") : QStringLiteral("Starting %1…").arg(name);
}

void LocalOcr::Ask() {
    QPointer<LocalOcr> self(this);
    EngineThread::Instance().Run([self](Ocr::Engine* engine, const QString& error) {
        const bool ok = engine != nullptr;
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, ok, error] {
                if (self) {
                    self->Say(ok ? QStringLiteral("answers") : QStringLiteral("no engine"), error);
                    emit self->Answered(ok, ok ? QStringLiteral("meikiocr") : error);
                }
            },
            Qt::QueuedConnection);
    });
}

void LocalOcr::Choose(const QRectF& area_, const QList<Lines::Box>& more_) {
    area = area_;
    more = more_;
    watch.Forget();
    ahead.reset();
    last_text.clear();
    shown = left = false;
    QPointer<LocalOcr> self(this);
    EngineThread::Instance().Run([self](Ocr::Engine* engine, const QString& error) {
        const bool ok = engine != nullptr;
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, ok, error] {
                if (self) {
                    self->Say(ok ? QStringLiteral("reading") : QStringLiteral("no engine"), error);
                    emit self->Chosen(ok, error);
                }
            },
            Qt::QueuedConnection);
    });
}

QList<QRectF> LocalOcr::Always() const {
    QList<QRectF> out;
    if (area.isValid()) {
        out.append(area);
    }
    for (const Lines::Box& box : more) {
        if (!box.ask && box.rect.isValid()) {
            out.append(box.rect);
        }
    }
    return out;
}

QList<QRectF> LocalOcr::OnRequest() const {
    QList<QRectF> out;
    for (const Lines::Box& box : more) {
        if (box.ask && box.rect.isValid()) {
            out.append(box.rect);
        }
    }
    return out;
}

bool LocalOcr::Push(const QImage& picture) {
    if (picture.isNull()) {
        return false;
    }
    last = picture.convertToFormat(QImage::Format_RGB32);
    if (!following) {
        return true;
    }
    const QList<QRectF> areas = Always();
    if (areas.isEmpty()) {
        return true;
    }
    Ocr::Signature seen = Look();
    switch (watch.See(seen, QDateTime::currentMSecsSinceEpoch())) {
    case Ocr::Watch::Verdict::Wait:
        if (shown && watch.ChangingSince() >= 0 && !watch.StillThere(seen, last_cells)) {
            // The change that began beside the text has reached it.
            shown = false;
            left = true;
            emit OnScreen(-1);
        }
        if (left && watch.ChangingSince() < 0) {
            // It looks as it did when it was read: only a symbol moved, or something passed over it.
            left = false;
            shown = true;
            emit OnScreen(last_id);
        }
        break;
    case Ocr::Watch::Verdict::Changed:
        if (shown && !watch.StillThere(seen, last_cells)) {
            // What was read there is no longer what stands there.
            shown = false;
            left = true;
            emit OnScreen(-1);
        }
        break;
    case Ocr::Watch::Verdict::Early:
        // Google Lens is asked once for a text: a read ahead that is not used would be a second.
        if (!reading && ChosenEngine() != OcrEngines::GoogleLens) {
            ReadAhead(std::move(seen));
        }
        break;
    case Ocr::Watch::Verdict::Read:
        left = false;
        if (ahead && watch.Same(ahead->seen, seen)) {
            ahead->due = true;
            if (ahead->done) {
                const std::shared_ptr<Ahead> read = std::exchange(ahead, nullptr);
                Present(read->text, read->speaker, read->boxes, By::Watch, nullptr);
            }
            break;
        }
        ahead.reset();
        if (reading) {
            again = true;
        } else {
            Read(last, areas, By::Watch, nullptr);
        }
        break;
    }
    return true;
}

Ocr::Signature LocalOcr::Look() const {
    std::vector<Ocr::Signature> parts;
    const Ocr::Picture whole = PictureOf(last);
    for (const QRectF& one : InOrder(Always())) {
        const QRectF part = Clipped(one);
        parts.push_back(Ocr::Signature::Of(whole, static_cast<float>(part.left()), static_cast<float>(part.top()),
                                           static_cast<float>(part.right()), static_cast<float>(part.bottom())));
    }
    return Ocr::Signature::Joined(parts);
}

void LocalOcr::ReadAhead(Ocr::Signature seen) {
    ahead = std::make_shared<Ahead>();
    ahead->seen = std::move(seen);
    reading = true;
    again = false;
    ReadNow(this, last, Always(), [this, mine = generation, read = ahead](bool ok, const QString& text, const QList<QRectF>& boxes, const QString&, const QString& speaker) {
        if (mine != generation) {
            return;
        }
        reading = false;
        if (ahead == read) {
            if (!ok) {
                // Read again, where the areas have settled: that one says what is wrong.
                again = again || read->due;
                ahead.reset();
            } else {
                Say(QStringLiteral("reading"), QString());
                read->done = true;
                read->text = text;
                read->speaker = speaker;
                read->boxes = boxes;
                if (read->due) {
                    ahead.reset();
                    Present(text, speaker, boxes, By::Watch, nullptr);
                }
            }
        }
        if (again && following) {
            Read(last, Always(), By::Watch, nullptr);
        }
    });
}

void LocalOcr::Read(const QImage& picture, const QList<QRectF>& areas, By by, std::function<void(bool, const QString&)> then) {
    // A read that is due in the other areas stays due.
    again = by == By::AskedApart && (again || reading);
    reading = true;
    const int mine = generation;
    ReadNow(this, picture, areas, [this, mine, by, then](bool ok, const QString& text, const QList<QRectF>& boxes, const QString& why, const QString& speaker) {
        reading = false;
        if (mine != generation) {
            return;
        }
        if (!ok) {
            Say(QStringLiteral("no engine"), why);
            // What was not read is read once the engine answers again.
            watch.Forget();
            if (then) {
                then(false, why);
            }
            return;
        }
        Say(QStringLiteral("reading"), QString());
        Present(text, speaker, boxes, by, then);
        if (again && following) {
            Read(last, Always(), By::Watch, nullptr);
        }
    });
}

std::vector<bool> LocalOcr::CellsOf(const QList<QRectF>& boxes) const {
    using Ocr::Signature;
    std::vector<bool> out;
    for (const QRectF& one : InOrder(Always())) {
        const QRectF part = Clipped(one);
        std::vector<bool> cells(static_cast<size_t>(Signature::Columns * Signature::Rows), false);
        for (const QRectF& box : boxes) {
            const QRectF in = box.intersected(part);
            if (in.isEmpty() || part.isEmpty()) {
                continue;
            }
            const auto cell = [](double at, int count) { return std::clamp(static_cast<int>(at * count), 0, count - 1); };
            const int x0 = cell((in.left() - part.left()) / part.width(), Signature::Columns), x1 = cell((in.right() - part.left()) / part.width(), Signature::Columns);
            const int y0 = cell((in.top() - part.top()) / part.height(), Signature::Rows), y1 = cell((in.bottom() - part.top()) / part.height(), Signature::Rows);
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    cells[static_cast<size_t>(y * Signature::Columns + x)] = true;
                }
            }
        }
        out.insert(out.end(), cells.begin(), cells.end());
    }
    return out;
}

void LocalOcr::Present(const QString& text_, const QString& speaker, const QList<QRectF>& boxes, By by, std::function<void(bool, const QString&)> then) {
    const QString text = text_.trimmed();
    const bool apart = by == By::AskedApart;
    left = left && apart;
    if (text.isEmpty() || !Ocr::HasJapanese(text.toStdU32String())) {
        if (shown && !apart) {
            shown = false;
            last_text.clear();
            emit OnScreen(-1);
        }
        if (then) {
            then(false, QStringLiteral("no Japanese text there"));
        }
        return;
    }
    // The same text again (a window shut and opened on it, a character read a little otherwise):
    // not a new line.
    const std::u32string points = text.toStdU32String(), before = last_text.toStdU32String();
    const bool stands = shown && !last_text.isEmpty();
    if (by == By::Watch && speaker == last_speaker && (stands ? Ocr::SameStanding(points, before) && !Ocr::WrittenOn(before, points) : Ocr::SameText(points, before))) {
        shown = true;
        emit OnScreen(last_id);
        if (then) {
            then(true, QString());
        }
        return;
    }
    // A line the game was still writing when it was read last: this one takes its place.
    QList<qint64> replaced;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!apart && last_id >= 0 && !last_text.isEmpty() && now - last_at < 8000 &&
        (Ocr::WrittenOn(before, points) || (last_speaker.isEmpty() && last_text == speaker))) {
        replaced.append(last_id);
    }
    OcrClient::Read read;
    read.id = ++next_id;
    read.text = text;
    read.speaker = speaker;
    read.boxes = boxes.size() == text.toStdU32String().size() ? boxes : QList<QRectF>();
    read.apart = apart;
    if (!apart) {
        last_id = read.id;
        last_at = now;
        last_text = text;
        last_speaker = speaker;
        last_cells = CellsOf(boxes);
        shown = true;
    }
    emit Line(read, replaced);
    emit OnScreen(read.id);
    if (then) {
        then(true, QString());
    }
}

void LocalOcr::ReadAsked(std::function<void(bool ok, const QString& what)> then) {
    if (last.isNull()) {
        if (then) {
            then(false, QStringLiteral("no picture yet"));
        }
        return;
    }
    // The areas read only on request; all of them where there is none.
    const QList<QRectF> asked = OnRequest();
    const QList<QRectF> areas = asked.isEmpty() ? Always() : asked;
    if (areas.isEmpty()) {
        if (then) {
            then(false, QStringLiteral("no text area"));
        }
        return;
    }
    if (asked.isEmpty()) {
        // Read once on request: not read again until it changes.
        watch.MarkRead(Look());
        ahead.reset();
    }
    Read(last, areas, asked.isEmpty() ? By::Asked : By::AskedApart, std::move(then));
}

void LocalOcr::Test(const QRectF& test_area) {
    if (last.isNull()) {
        emit Tested(false, QStringLiteral("no picture yet"));
        emit Placed(false, QStringLiteral("no picture yet"), {});
        return;
    }
    ReadNow(this, last, {test_area}, [this](bool ok, const QString& text, const QList<QRectF>& boxes, const QString& why, const QString&) {
        emit Tested(ok, ok ? text : why);
        emit Placed(ok, ok ? text : why, boxes);
    });
}

void LocalOcr::Follow() {
    if (following) {
        return;
    }
    following = true;
    watch.Forget();
    ahead.reset();
    last_text.clear();
    last_id = -1;
    shown = left = false;
}

void LocalOcr::Unfollow() {
    following = false;
    ++generation;
    ahead.reset();
    reading = false;
    again = false;
}

} // namespace Home
