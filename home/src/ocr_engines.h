// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The OCR engines a user downloads (Settings › OCR): the list built into the program
// (shared/ocr/engines.json, the same list Furoshiki for Android reads), each engine's folder in
// <shared folder>/program/ocr/<id>, its download (every file checked against its SHA-256, a file
// taken out of a zip where the list says `member`, a folder where it says `unpack`, the folder put
// in place only when whole; a file another engine has already downloaded is copied from it), and its
// removal: VOCR6, meikiocr and Chrome's Screen AI. OneOCR is not
// downloaded but copied from Windows 11's Snipping Tool into its folder (CopyOneOcr); Google Lens
// has nothing to install. All of them are read by the program itself (ocr_local.h).

#include <QFile>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QNetworkAccessManager;
class QNetworkReply;

namespace Home::OcrEngines {

inline const QString MeikiOcr = QStringLiteral("meikiocr");
/// VOCR6 (vita-vn-ocr): its own line spotter and reader, horizontal text only (vocr_ocr.h). The
/// built-in engine where none was chosen (Chosen).
inline const QString Vocr = QStringLiteral("vocr");
/// Chrome's Screen AI, downloaded from Chrome's package server.
inline const QString ScreenAi = QStringLiteral("screenai");
/// Windows' OneOCR, copied from the Snipping Tool (Windows only).
inline const QString OneOcr = QStringLiteral("oneocr");
/// Google Lens: nothing installed, every text area read is sent to Google.
inline const QString GoogleLens = QStringLiteral("glens");

struct File {
    QString name, url, sha256, member;
    /// The download is a zip whose files under this folder make the engine's folder; `name` is
    /// one of them, which says it is there.
    QString unpack;
    qint64 size{};
};

struct Engine {
    QString id, name, version, license, home;
    QString needs; ///< Another engine it reads with, which must be downloaded too
    QList<File> files; ///< This computer's: files of another system are left out
    [[nodiscard]] qint64 Size() const;
};

/// The engines this computer can download, in the list's order.
[[nodiscard]] QList<Engine> List();
[[nodiscard]] const Engine* Find(const QList<Engine>& engines, const QString& id);

/// Where an engine is kept: READER_OCR_ENGINE_DIR for meikiocr and READER_OCR_VOCR_DIR for VOCR6
/// where they are set (tests), else <shared folder>/program/ocr/<id>.
[[nodiscard]] QString Folder(const QString& id);
/// The built-in engine that reads, from the one stored (Lines::OcrSettings::builtin_engine): the one
/// chosen, else meikiocr, or VOCR6 where only VOCR6 is downloaded (a device that read with it
/// while VOCR6 was the default goes on with it).
[[nodiscard]] QString Chosen(const QString& stored);
/// The engine can be used on this computer: in the list for this system, OneOCR on Windows,
/// Google Lens everywhere.
[[nodiscard]] bool Offered(const QString& id);
/// Every file of the engine is in its folder (Google Lens: always).
[[nodiscard]] bool Installed(const QString& id);
/// OneOCR's files copied from the Snipping Tool into its folder. False with `error` set (no
/// Snipping Tool with OCR, not Windows).
bool CopyOneOcr(QString* error = nullptr);
/// The version that was downloaded ("" when none, or one put there by hand).
[[nodiscard]] QString InstalledVersion(const QString& id);
/// The engine's folder taken away. False with `error` where a file is in use (the runtime of
/// an engine read with in this run, on Windows): it goes at the next start (ApplyPending).
bool Remove(const QString& id, QString* error = nullptr);
/// What a removal left for the next start, done now. Called once as the program starts.
void ApplyPending();

/// One engine's download, from its list's files into a folder beside its own, then put in
/// place. Progress and the end are signals; Cancel stops it and takes the part away.
class Download : public QObject {
    Q_OBJECT

public:
    explicit Download(const Engine& engine, QObject* parent = nullptr);
    ~Download() override;
    void Start();
    void Cancel();
    [[nodiscard]] const QString& Id() const {
        return engine.id;
    }
    [[nodiscard]] bool Running() const {
        return running;
    }

signals:
    /// Bytes come so far of all its files, and how many there are to come.
    void Progress(qint64 done, qint64 total);
    /// It ended: installed, or not with what went wrong ("Couldn't download meikiocr …"); an
    /// empty `error` when it was cancelled.
    void Finished(bool ok, const QString& error);

private:
    void Next();
    void Fail(const QString& error);
    /// Ends the request under way and closes the file it writes, then removes what was downloaded:
    /// Windows removes no folder with an open file in it.
    void Drop();
    [[nodiscard]] QString Part() const;

    Engine engine;
    QNetworkAccessManager* net{};
    QNetworkReply* reply{};
    QPointer<QFile> writing; ///< The file the request's answer goes to
    int at{};
    qint64 done_before{};
    bool running{};
};

} // namespace Home::OcrEngines
