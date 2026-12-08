// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The program's side of Settings › Cores (core_shelf.h): the index fetched and kept, a core's
// zip downloaded into cores/.tmp, then checked, unpacked and put in place in a pool thread
// (core_store.h), one core at a time, with the cores folder locked meanwhile.

#include <algorithm>
#include <atomic>
#include <limits>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include "core_library.h"
#include "core_manifest.h"
#include "core_shelf.h"
#include "core_store.h"

namespace Home {

namespace {

namespace C = Cores;

const char* const PublicIndex = "https://raw.githubusercontent.com/sommepo/furoshiki/cores-index/index.json";

qint64 FolderSize(const QString& folder) {
    qint64 total = 0;
    QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        total += it.nextFileInfo().size();
    }
    return total;
}

class ReaderCoreShelf final : public CoreShelf {
public:
    ReaderCoreShelf(QString program, QString app, CoreShelfHooks given)
        : program_folder(std::move(program)), app_folder(std::move(app)), hooks(std::move(given)),
          cores_folder(program_folder + QStringLiteral("/cores")), net(new QNetworkAccessManager(&context)) {
        net->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
        LoadKept();
    }

    ~ReaderCoreShelf() override {
        alive_flag->store(false);
        cancel_flag->store(true);
        if (reply != nullptr) {
            reply->abort();
        }
    }

    QList<CoreRow> Cores() override {
        QList<CoreRow> rows;
        QHash<QString, int> row_of;
        const QString program_version = QStringLiteral(FUROSHIKI_VERSION);
        const QString cache = program_folder + QStringLiteral("/core-info");
        // Installed: the program's own folder first, then what came with the program.
        const QStringList folders =
            CoreFolders(qEnvironmentVariable("READER_HOME_CORES"), program_folder, app_folder);
        for (const InstalledCore& core : FindInstalledCores(folders, cores_folder)) {
            CoreRow row;
            row.id = core.id;
            row.installed = true;
            row.built_in = !core.user_data;
            const QByteArray json = StoredCoreJson(core, cache);
            C::Installed installed;
            QString why;
            if (!json.isEmpty() && C::ParseInstalled(json, installed, why)) {
                row.console = installed.manifest.key;
                row.system = installed.manifest.system;
                row.name = installed.manifest.name;
                row.version = installed.manifest.version;
                row.revision = installed.revision;
                row.local = installed.local;
                row.licence = installed.licence;
                row.source_commit = installed.source_commit;
                row.source_url = installed.source_url;
            }
            const QFileInfo binary(core.binary);
            if (binary.absoluteDir().dirName() == core.id) {
                row.folder = binary.absolutePath();
            }
            row.installed_size = core.user_data && binary.absoluteDir().dirName() == core.id ? FolderSize(binary.absolutePath())
                                                                                              : binary.size();
            if (core.user_data) {
                row.has_previous = C::HasPrevious(cores_folder, core.id, &row.previous);
            }
            row_of.insert(row.id, static_cast<int>(rows.size()));
            rows.append(row);
        }
        // What the index offers for this computer.
        for (const C::IndexCore& offered : index) {
            const C::Pick pick = C::PickRelease(offered, C::Platform(), READER_CORE_API_VERSION, program_version);
            if (pick.release == nullptr && pick.needs_program.isEmpty()) {
                continue; // nothing for this computer
            }
            int at = row_of.value(offered.id, -1);
            if (at < 0) {
                at = static_cast<int>(rows.size());
                row_of.insert(offered.id, at);
                CoreRow added;
                added.id = offered.id;
                rows.append(added);
            }
            CoreRow& row = rows[at];
            row.listed = true;
            row.console = row.console.isEmpty() ? offered.console : row.console;
            row.system = offered.system.isEmpty() ? row.system : offered.system;
            row.name = offered.name.isEmpty() ? row.name : offered.name;
            row.pc_engine = offered.kind == QStringLiteral("pc engine");
            row.runs_on = offered.runs_on;
            row.saves_note = offered.saves_note;
            row.licence = row.licence.isEmpty() ? offered.licence : row.licence;
            row.source_url = row.source_url.isEmpty() ? offered.source_url : row.source_url;
            row.needs_program = pick.needs_program;
            if (pick.release != nullptr) {
                row.latest = pick.release->revision;
                row.latest_version = pick.release->upstream_version;
                row.download_size = pick.asset->size;
                row.notes = pick.release->notes;
                if (row.source_commit.isEmpty() || !row.installed) {
                    row.source_commit = pick.release->source_commit;
                }
            }
        }
        for (CoreRow& row : rows) {
            if (row.system.isEmpty()) {
                row.system = row.id;
            }
            row.pc_engine = row.pc_engine || IsPcEngine(row.console);
            if (row.pc_engine && row.system != QStringLiteral("PC")) {
                // Its games are PC games: the system is PC, the engine a detail of the core.
                row.engine = row.system;
                row.system = QStringLiteral("PC");
            }
            row.pending = C::PendingOf(cores_folder, row.id);
            row.crashed = C::CrashedLoading(cores_folder, row.id);
        }
        std::stable_sort(rows.begin(), rows.end(), [](const CoreRow& a, const CoreRow& b) {
            if (a.pc_engine != b.pc_engine) {
                return !a.pc_engine;
            }
            return Order(a.console) < Order(b.console);
        });
        return rows;
    }

    void Refresh() override {
        if (fetching) {
            return;
        }
        fetching = true;
        fetched_now = false;
        pending_texts.clear();
        QStringList urls{IndexUrl()};
#ifndef HOME_PUBLIC
        if (const QString extra = ExtraUrl(); !extra.isEmpty()) {
            urls.append(extra);
        }
#endif
        auto left = std::make_shared<int>(static_cast<int>(urls.size()));
        auto failed = std::make_shared<bool>(false);
        for (qsizetype i = 0; i < urls.size(); ++i) {
            const QString name = i == 0 ? QStringLiteral("public") : QStringLiteral("extra");
            QNetworkRequest request{QUrl(urls[i])};
            request.setTransferTimeout(20000);
            request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
            QNetworkReply* got = net->get(request);
            QObject::connect(got, &QNetworkReply::finished, &context, [this, got, name, left, failed] {
                got->deleteLater();
                if (got->error() == QNetworkReply::NoError) {
                    pending_texts.insert(name, got->readAll());
                } else if (got->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 404) {
                    // No index published at the address yet: no cores to download, not an error.
                    pending_texts.insert(name, QByteArrayLiteral(R"({"format":1,"cores":[]})"));
                } else {
                    qWarning("cores: couldn't fetch the %s index: %s", qPrintable(name), qPrintable(got->errorString()));
                    *failed = true;
                }
                if (--*left == 0) {
                    fetching = false;
                    bool public_ok = false;
                    QString parse_problem;
                    for (auto at = pending_texts.constBegin(); at != pending_texts.constEnd(); ++at) {
                        QList<C::IndexCore> parsed;
                        QString why;
                        if (C::ParseIndex(at.value(), parsed, why)) {
                            Keep(at.key(), at.value());
                            if (at.key() == QStringLiteral("public")) {
                                public_ok = true;
                            }
                        } else {
                            qWarning("cores: ignoring invalid %s index: %s", qPrintable(at.key()), qPrintable(why));
                            if (parse_problem.isEmpty()) {
                                parse_problem = why;
                            }
                        }
                    }
                    offline = !public_ok;
                    fetched_now = true;
                    LoadKept();
                    if (problem.isEmpty() && !public_ok && !parse_problem.isEmpty()) {
                        problem = parse_problem;
                    }
                    Changed();
                }
            });
        }
    }

    bool Fetched() const override { return fetched_now; }
    bool Offline() const override { return offline; }
    QString IndexProblem() const override { return problem; }
    CoreWork Work() const override {
        CoreWork out = work;
        out.queued = static_cast<int>(queue.size());
        return out;
    }

    void Install(const QStringList& ids) override {
        for (const QString& id : ids) {
            if (!queue.contains(id) && work.id != id) {
                queue.append(id);
            }
        }
        if (!work.busy) {
            Next();
        }
    }

    bool LookAtFile(const QString& zip, QString& system, QString& name, int& revision, QString& error) override {
        C::Installed installed;
        if (!C::PeekZip(zip, installed, error)) {
            return false;
        }
        system = installed.manifest.system.isEmpty() ? installed.id : installed.manifest.system;
        name = installed.manifest.name;
        revision = installed.revision;
        return true;
    }

    void InstallFile(const QString& zip) override {
        if (work.busy) {
            Say(QStringLiteral("Couldn't install from the file: a core is being installed. Try again when it's done"));
            return;
        }
        C::Installed installed;
        QString error;
        if (!C::PeekZip(zip, installed, error)) {
            Say(QStringLiteral("Couldn't install from the file: %1").arg(error));
            return;
        }
        const QString id = installed.id;
        if (!Lock(installed.manifest.system)) {
            return;
        }
        const qint64 size = QFileInfo(zip).size();
        const qint64 need = size > 0 ? (size > std::numeric_limits<qint64>::max() / 5 ? std::numeric_limits<qint64>::max() : size * 5 / 2) : 0;
        if (const qint64 free = C::FreeSpace(cores_folder); free >= 0 && free < need) {
            Say(QStringLiteral("Couldn't install the %1 core: not enough free space").arg(installed.manifest.system));
            Unlock();
            return;
        }
        work = {true, id, QStringLiteral("Installing %1").arg(installed.manifest.system), 0, 0, 0};
        cancelled = false;
        cancel_flag->store(false);
        Changed();
        Finish(id, installed.manifest.system, zip, {}, 512LL * 1024 * 1024, true);
    }

    void Cancel() override {
        queue.clear();
        if (work.busy) {
            cancelled = true;
            cancel_flag->store(true);
        }
        if (reply != nullptr) {
            reply->abort();
        }
    }

    void Remove(const QString& id) override {
        Change(id, QStringLiteral("remove"));
    }

    void RollBack(const QString& id) override {
        Change(id, QStringLiteral("rollback"));
    }

    void Restart() override {
        if (hooks.restart) {
            hooks.restart();
        }
    }

private:
    static int Order(const QString& console) {
        static const QStringList order{QStringLiteral("ps1"), QStringLiteral("ps2"), QStringLiteral("psp"), QStringLiteral("dc"),
                                       QStringLiteral("3ds"), QStringLiteral("nds"), QStringLiteral("psvita"), QStringLiteral("switch")};
        const qsizetype at = order.indexOf(console);
        return at < 0 ? 100 : static_cast<int>(at);
    }

    static QString IndexUrl() {
        const QString given = qEnvironmentVariable("READER_HOME_CORES_INDEX");
        return given.isEmpty() ? QString::fromLatin1(PublicIndex) : given;
    }

#ifndef HOME_PUBLIC
    /// A second index for this computer (cores of the dev line), from the environment or the
    /// program's settings.json ("cores_extra_index"); never one built in.
    QString ExtraUrl() const {
        const QString given = qEnvironmentVariable("READER_HOME_CORES_EXTRA");
        if (!given.isEmpty()) {
            return given;
        }
        QFile file(program_folder + QStringLiteral("/settings.json"));
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        return QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("cores_extra_index")).toString();
    }
#endif

    QString KeptFile(const QString& name) const {
        return program_folder + QStringLiteral("/core-index/") + name + QStringLiteral(".json");
    }

    void Keep(const QString& name, const QByteArray& text) {
        QDir().mkpath(program_folder + QStringLiteral("/core-index"));
        QSaveFile out(KeptFile(name));
        if (out.open(QIODevice::WriteOnly)) {
            out.write(text);
            out.commit();
        }
    }

    void LoadKept() {
        problem.clear();
        QList<C::IndexCore> base, extra;
        QString error;
        if (QFile file(KeptFile(QStringLiteral("public"))); file.open(QIODevice::ReadOnly)) {
            if (!C::ParseIndex(file.readAll(), base, error)) {
                problem = error;
            }
        }
#ifndef HOME_PUBLIC
        if (!ExtraUrl().isEmpty()) {
            if (QFile file(KeptFile(QStringLiteral("extra"))); file.open(QIODevice::ReadOnly)) {
                if (!C::ParseIndex(file.readAll(), extra, error) && problem.isEmpty()) {
                    problem = error;
                }
            }
        }
#endif
        index = C::MergeIndexes(base, extra);
        index_of.clear();
        for (qsizetype i = 0; i < index.size(); ++i) {
            index_of.insert(index[i].id, static_cast<int>(i));
        }
    }

    void Say(const QString& text) {
        qInfo("cores: %s", qPrintable(text));
        if (say) {
            say(text);
        }
    }

    void Changed() {
        if (changed) {
            changed();
        }
    }

    bool Lock(const QString& system) {
        QDir().mkpath(cores_folder);
        lock = std::make_unique<QLockFile>(cores_folder + QStringLiteral("/.lock"));
        lock->setStaleLockTime(0);
        if (!lock->tryLock(500)) {
            lock.reset();
            Say(QStringLiteral("Couldn't install the %1 core: another Furoshiki is changing cores. Try again when it's done").arg(system));
            return false;
        }
        return true;
    }

    void Unlock() {
        if (lock) {
            lock->unlock();
            lock.reset();
        }
    }

    void Next() {
        work = {};
        while (!queue.isEmpty()) {
            const QString id = queue.takeFirst();
            const auto found = index_of.constFind(id);
            if (found == index_of.constEnd()) {
                continue;
            }
            const C::IndexCore& offered = index[found.value()];
            const C::Pick pick = C::PickRelease(offered, C::Platform(), READER_CORE_API_VERSION, QStringLiteral(FUROSHIKI_VERSION));
            const QString system = offered.system.isEmpty() ? offered.id : offered.system;
            if (pick.release == nullptr) {
                if (!pick.needs_program.isEmpty()) {
                    Say(QStringLiteral("The %1 core needs Furoshiki %2 or newer. Update Furoshiki first").arg(system, pick.needs_program));
                }
                continue;
            }
            if (!Lock(system)) {
                queue.clear();
                break;
            }
            const C::Asset asset = *pick.asset;
            const qint64 margin = 16LL * 1024 * 1024;
            const qint64 max_i64 = std::numeric_limits<qint64>::max();
            const auto add_clamped = [max_i64](qint64 a, qint64 b) {
                return a > max_i64 - b ? max_i64 : a + b;
            };
            const qint64 size = std::max<qint64>(0, asset.size);
            const qint64 unpacked = std::max<qint64>(0, asset.unpacked_size);
            const qint64 est_unpacked = size > max_i64 / 3 ? max_i64 : size * 3 / 2;
            const qint64 need = add_clamped(add_clamped(size, std::max(unpacked, est_unpacked)), margin);
            if (const qint64 free = C::FreeSpace(cores_folder); free >= 0 && free < need) {
                Say(QStringLiteral("Couldn't download the %1 core: not enough free space").arg(system));
                Unlock();
                continue;
            }
            Download(offered.id, system, pick.release->revision, asset);
            return;
        }
        Changed();
    }

    void Download(const QString& id, const QString& system, int revision, const C::Asset& asset) {
        const QUrl url(asset.url);
        if (url.scheme() != QStringLiteral("https") && url.scheme() != QStringLiteral("http")) {
            Say(QStringLiteral("Couldn't download the %1 core: unsupported download address").arg(system));
            Unlock();
            QTimer::singleShot(0, &context, [this] { Next(); });
            return;
        }
        const QString temporary = cores_folder + QStringLiteral("/.tmp");
        QDir().mkpath(temporary);
        const QString part = temporary + QStringLiteral("/%1-r%2.zip.part").arg(id).arg(revision);
        QFile::remove(part);
        auto file = std::make_shared<QFile>(part);
        if (!file->open(QIODevice::WriteOnly)) {
            Say(QStringLiteral("Couldn't download the %1 core: couldn't write in %2").arg(system, QDir::toNativeSeparators(temporary)));
            Unlock();
            QTimer::singleShot(0, &context, [this] { Next(); });
            return;
        }
        work = {true, id, QStringLiteral("Installing %1").arg(system), 0, asset.size, 0};
        cancelled = false;
        cancel_flag->store(false);
        Changed();
        auto write_failed = std::make_shared<bool>(false);
        QNetworkRequest request{url};
        request.setTransferTimeout(60000);
        reply = net->get(request);
        QObject::connect(reply, &QNetworkReply::readyRead, &context, [this, file, write_failed] {
            if (reply != nullptr && !*write_failed) {
                const QByteArray chunk = reply->readAll();
                if (!chunk.isEmpty() && file->write(chunk) != chunk.size()) {
                    *write_failed = true;
                    reply->abort();
                }
            }
        });
        QObject::connect(reply, &QNetworkReply::downloadProgress, &context, [this](qint64 done, qint64 total) {
            work.done = done;
            if (total > 0) {
                work.total = total;
            }
            Changed();
        });
        QObject::connect(reply, &QNetworkReply::finished, &context, [this, file, write_failed, part, id, system, asset] {
            QNetworkReply* done = reply;
            reply = nullptr;
            done->deleteLater();
            if (!*write_failed) {
                const QByteArray rest = done->readAll();
                if ((!rest.isEmpty() && file->write(rest) != rest.size()) || !file->flush()) {
                    *write_failed = true;
                }
            }
            file->close();
            if (cancelled || *write_failed || done->error() != QNetworkReply::NoError) {
                QFile::remove(part);
                if (cancelled) {
                    Say(QStringLiteral("Cancelled"));
                } else if (*write_failed) {
                    Say(QStringLiteral("Couldn't download the %1 core: couldn't write to disk. Check that there is free space").arg(system));
                } else {
                    qWarning("cores: %s: %s", qPrintable(asset.url), qPrintable(done->errorString()));
                    Say(QStringLiteral("Couldn't download the %1 core. Check the connection and try again").arg(system));
                }
                Unlock();
                Next();
                return;
            }
            const qint64 max_cap = 2LL << 30;
            const qint64 cap = asset.unpacked_size > 0
                                   ? std::min(max_cap, asset.unpacked_size > max_cap / 2 ? max_cap : asset.unpacked_size * 2)
                                   : 512LL * 1024 * 1024;
            work.doing = QStringLiteral("Checking %1").arg(system);
            Changed();
            Finish(id, system, part, asset.sha256, cap, false);
        });
    }

    /// Checks, unpacks and puts in place the zip `zip` of core `id`, in a pool thread; then the
    /// next one. `sha256` empty: a file the user chose.
    void Finish(const QString& id, const QString& system, const QString& zip, const QString& sha256, qint64 cap, bool from_file) {
        struct Result {
            bool ok{};
            bool cancelled{};
            QString error;
            int revision{};
        };
        const std::shared_ptr<std::atomic<bool>> alive = alive_flag;
        const std::shared_ptr<std::atomic<bool>> stop = cancel_flag;
        const QString folder = cores_folder;
        QThreadPool::globalInstance()->start([this, alive, stop, folder, id, system, zip, sha256, cap, from_file] {
            Result result;
            const QString fresh = folder + QLatin1Char('/') + id + QStringLiteral(".new");
            if (stop->load()) {
                result.cancelled = true;
            } else if (!sha256.isEmpty() && C::Sha256Of(zip) != sha256) {
                result.error = QStringLiteral("the download was damaged. Try again");
            } else if (C::SafeUnpack(zip, fresh, cap, result.error)) {
                if (stop->load()) {
                    QDir(fresh).removeRecursively();
                    result.cancelled = true;
                } else {
                    C::Installed installed;
                    if (!C::CheckCoreFolder(fresh, id, READER_CORE_API_VERSION, installed, result.error)) {
                        QDir(fresh).removeRecursively();
                    } else if (!C::ProgramAtLeast(QStringLiteral(FUROSHIKI_VERSION), installed.min_program)) {
                        result.error = QStringLiteral("Needs Furoshiki %1 or newer").arg(installed.min_program);
                        QDir(fresh).removeRecursively();
                    } else {
                        if (from_file) {
                            C::MarkLocal(fresh);
                        }
                        result.ok = true;
                        result.revision = installed.revision;
                    }
                }
            }
            if (!from_file) {
                QFile::remove(zip);
            }
            QObject* app = QCoreApplication::instance();
            if (app == nullptr) {
                return;
            }
            QMetaObject::invokeMethod(app, [this, alive, result, id, system] {
                if (!alive->load()) {
                    return;
                }
                if (result.cancelled || cancelled) {
                    QDir(cores_folder + QLatin1Char('/') + id + QStringLiteral(".new")).removeRecursively();
                    Say(QStringLiteral("Cancelled"));
                    Unlock();
                    Next();
                    return;
                }
                if (!result.ok) {
                    Say(QStringLiteral("Couldn't install the %1 core: %2").arg(system, result.error));
                    Unlock();
                    Next();
                    return;
                }
                QString error;
                bool staged = false;
                const bool loaded = hooks.loaded && hooks.loaded(id);
                if (!C::Place(cores_folder, id, loaded, staged, error)) {
                    Say(QStringLiteral("Couldn't install the %1 core: %2").arg(system, error));
                } else if (staged) {
                    Say(QStringLiteral("Restart Furoshiki to finish updating the %1 core").arg(system));
                } else {
                    C::MarkLoading(cores_folder, id, false);
                    Say(result.revision > 0 ? QStringLiteral("Installed the %1 core, r%2").arg(system).arg(result.revision)
                                            : QStringLiteral("Installed the %1 core").arg(system));
                    if (hooks.cores_changed) {
                        hooks.cores_changed();
                    }
                }
                Unlock();
                Next();
            }, Qt::QueuedConnection);
        });
    }

    void Change(const QString& id, const QString& what) {
        if (work.busy) {
            Say(QStringLiteral("Couldn't change cores while one is being installed. Try again when it's done"));
            return;
        }
        QString system = id;
        for (const CoreRow& row : Cores()) {
            system = row.id == id ? row.system : system;
        }
        if (!Lock(system)) {
            return;
        }
        const bool loaded = hooks.loaded && hooks.loaded(id);
        QString error;
        bool later = false;
        const bool remove = what == QStringLiteral("remove");
        const bool ok = remove ? C::Remove(cores_folder, id, loaded, later, error) : C::RollBack(cores_folder, id, loaded, later, error);
        Unlock();
        if (!ok) {
            Say(remove ? QStringLiteral("Couldn't remove the %1 core: %2").arg(system, error)
                       : QStringLiteral("Couldn't roll back the %1 core: %2").arg(system, error));
        } else if (later) {
            Say(QStringLiteral("Restart Furoshiki to finish"));
        } else {
            Say(remove ? QStringLiteral("Removed the %1 core").arg(system) : QStringLiteral("Rolled back the %1 core").arg(system));
            if (hooks.cores_changed) {
                hooks.cores_changed();
            }
        }
        Changed();
    }

    QString program_folder, app_folder;
    CoreShelfHooks hooks;
    QString cores_folder;
    QObject context;
    QNetworkAccessManager* net;
    QList<C::IndexCore> index;
    QHash<QString, int> index_of;
    QHash<QString, QByteArray> pending_texts;
    QString problem;
    bool fetching{};
    bool fetched_now{};
    bool offline{};
    QStringList queue;
    CoreWork work;
    QNetworkReply* reply{};
    bool cancelled{};
    std::shared_ptr<std::atomic<bool>> alive_flag{std::make_shared<std::atomic<bool>>(true)};
    std::shared_ptr<std::atomic<bool>> cancel_flag{std::make_shared<std::atomic<bool>>(false)};
    std::unique_ptr<QLockFile> lock;
};

} // namespace

std::unique_ptr<CoreShelf> MakeCoreShelf(const QString& program_folder, const QString& app_folder, CoreShelfHooks hooks) {
    return std::make_unique<ReaderCoreShelf>(program_folder, app_folder, std::move(hooks));
}

} // namespace Home
