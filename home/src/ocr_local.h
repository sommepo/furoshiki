// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// OCR read by the program itself (Settings › OCR), on a thread of its own, with the shared engines
// (../shared/ocr): each picture's text areas looked at small, read once they changed and stand
// still (Ocr::Watch), read by the chosen engine (meikiocr, VOCR6, Screen AI, OneOCR or Google
// Lens), cleaned (Ocr::Clean), and a line handed over when it is another text than the one before
// (Ocr::SameText). OcrClient uses it when its address is Lines::BuiltInAddress, and an OCR
// service's client otherwise, with the same signals, so that a window, a core's game and the
// wizard read the same way whichever is in use.

#include <functional>
#include <memory>
#include <QImage>
#include <QList>
#include <QObject>
#include <QRectF>
#include <QString>
#include "line_titles.h"
#include "ocr_client.h"
#include "ocr/ocr_watch.h"

namespace Home {

class LocalOcr : public QObject {
    Q_OBJECT

public:
    explicit LocalOcr(QObject* parent = nullptr);
    ~LocalOcr() override;

    /// Whether `engine` (a Lines::OcrSettings::builtin_engine; "?": the one in use) can read: downloaded,
    /// or copied from the Snipping Tool; Google Lens always. `why` says what to do where not.
    [[nodiscard]] static bool Ready(QString* why = nullptr, const QString& engine = QStringLiteral("?"));
    /// The engine is opened again at its next read (after a download or a removal).
    static void Reset();
    /// Which engine reads: empty (meikiocr), "vocr" (meikiocr with VOCR6 for horizontal lines,
    /// where it is downloaded), "screenai", "oneocr" or "glens". The engine opens again at its
    /// next read when this changes.
    static void UseReader(const QString& id);
    /// The engine in use: the one last given to UseReader, else the settings'.
    [[nodiscard]] static QString ChosenEngine();
    /// An engine's name for people: "meikiocr", "VOCR6", "Screen AI", "OneOCR", "Google Lens".
    [[nodiscard]] static QString EngineName(const QString& id);
    /// Reads `areas` of `picture` (0-1 of it, read in this order) on the engine's thread;
    /// `then` comes on the caller's thread with the text (the speaker's name apart) and each code point's place in the whole
    /// picture, or an error. `context` going away drops the answer.
    static void ReadNow(QObject* context, const QImage& picture, const QList<QRectF>& areas,
                        std::function<void(bool ok, const QString& text, const QList<QRectF>& boxes, const QString& error, const QString& speaker)> then);

    void Ask();
    void Choose(const QRectF& area, const QList<Lines::Box>& more);
    void ReadAsked(std::function<void(bool ok, const QString& what)> then);
    bool Push(const QImage& picture);
    void Test(const QRectF& area);
    void Follow();
    void Unfollow();
    [[nodiscard]] QString Status() const;
    [[nodiscard]] QString Said() const;

signals:
    void Answered(bool ok, const QString& what);
    void Chosen(bool ok, const QString& what);
    void Tested(bool ok, const QString& text);
    void Placed(bool ok, const QString& text, const QList<QRectF>& layout);
    void Line(const Home::OcrClient::Read& read, const QList<qint64>& replaced);
    void OnScreen(qint64 id);
    void StatusChanged();

private:
    /// A read made while the areas settle, for what they looked like then.
    struct Ahead {
        Ocr::Signature seen;
        bool done{};
        bool due{}; ///< the areas settled before it was done: shown as soon as it is
        QString text, speaker;
        QList<QRectF> boxes;
    };
    [[nodiscard]] Ocr::Signature Look() const;
    /// The cells of Look() that the line's characters lie in.
    [[nodiscard]] std::vector<bool> CellsOf(const QList<QRectF>& boxes) const;
    void ReadAhead(Ocr::Signature seen);
    /// Why a read is made: the areas changed; it was asked for; it was asked for and is of the
    /// on-request areas alone, so what stands in the others is as it was.
    enum class By { Watch, Asked, AskedApart };
    void Read(const QImage& picture, const QList<QRectF>& areas, By by, std::function<void(bool, const QString&)> then);
    void Present(const QString& text, const QString& speaker, const QList<QRectF>& boxes, By by, std::function<void(bool, const QString&)> then);
    void Say(const QString& state, const QString& error);
    [[nodiscard]] QList<QRectF> Always() const;
    /// The areas read only on request.
    [[nodiscard]] QList<QRectF> OnRequest() const;

    QRectF area;
    QList<Lines::Box> more;
    QImage last;
    Ocr::Watch watch;
    std::shared_ptr<Ahead> ahead;
    bool following{};
    bool reading{};
    bool again{};  ///< a read was due while one was running: read the newest picture after it
    bool shown{};  ///< the line read last stands on the screen
    bool left{};   ///< it did until the areas began to change, and nothing was read since
    int generation{};
    qint64 next_id{};
    qint64 last_id{-1};
    qint64 last_at{};
    QString last_text;
    QString last_speaker;
    std::vector<bool> last_cells; ///< where last_text stands (CellsOf)
    QString state, error;
};

} // namespace Home
