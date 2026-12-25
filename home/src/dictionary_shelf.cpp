// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The Dictionaries page's work, on the reader's database (dictionary_shelf.h). What the old
// Dictionaries window did (shared/reader/qt/reader_dialogs.cpp, Dictionaries), without a window:
// an import runs on a thread of its own and the page shows how far it is.

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif
#include <cstdlib>
#include <vector>
#include <mutex>
#include <memory>
#include <map>
#include <condition_variable>
#include <algorithm>
#include <atomic>
#include <deque>
#include <exception>
#include <functional>
#include <QSettings>
#include <QThread>
#include <QElapsedTimer>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include "dict/library.h"
#include "dictionary_replace.h"
#include "dictionary_setup.h"
#include "dictionary_shelf.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/dictionary.h"
#include "reader/desktop/popup_model.h"
#include "reader/desktop/recommended_dictionaries.h"
#include "reader/qt/host.h"
#include "reader/qt/reader_session.h"

namespace Home {
namespace {

/// Said when the library could not save a change (its list could not be written).
const QString NotSaved = QStringLiteral("Couldn't save changes.");

class ReaderDictionaryShelf final : public DictionaryShelf {
public:
    ReaderDictionaryShelf() {
        pool.setMaxThreadCount(1);
        // More threads than files being written: one whose files are written waits for its turn
        // to join the library (Order) and gives its place to the next file meanwhile.
        import_pool.setMaxThreadCount(64);
    }

    ~ReaderDictionaryShelf() override {
        // Quitting while an import runs: it is abandoned (the database is left as it was) and
        // waited for, so that nothing writes to the database once the program is going.
        changed = nullptr;
        say = nullptr;
        stopped = true;
        queue.clear();
        if (download_ticks != nullptr) {
            download_ticks->stop();
        }
        if (download != nullptr) {
            QObject::disconnect(download, nullptr, &context, nullptr);
            download->kill();
            download->waitForFinished(2000);
        }
        import_pool.waitForDone();
        pool.waitForDone();
    }

    QList<DictionaryEntry> List() override {
        // An import holds the database for as long as it takes: the list is the one read last.
        if (stale && !work.busy) {
            Read();
        }
        return list;
    }

    DictionaryWork Work() const override {
        return work;
    }

    QStringList Problems() const override {
        return problems;
    }

    void ClearProblems() override {
        if (!problems.isEmpty() || !last_import.isEmpty()) {
            problems.clear();
            last_import.clear();
            Changed();
        }
    }

    void Refresh() override {
        stale = true;
        Changed();
    }

    QString LastImport() const override {
        return last_import;
    }

    void SetEnabled(const QList<qint64>& ids, bool on) override {
        if (ids.isEmpty() || Refused()) {
            return;
        }
        try {
            Database().SetEnabled(ids, on);
            // The library refuses a change it cannot save and stays as it was: read back, a
            // dictionary that is not switched as asked says so.
            for (const ReaderApp::DictionaryInfo& info : Database().Dictionaries()) {
                if (ids.contains(info.id) && info.enabled != on) {
                    Say(NotSaved);
                    break;
                }
            }
        } catch (const std::exception& error) {
            Say(QStringLiteral("Couldn't change the dictionaries: %1").arg(QString::fromUtf8(error.what())));
        }
        stale = true;
        Changed();
    }

    void SetOwnName(qint64 id, const QString& name) override {
        ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
        for (const DictionaryEntry& entry : List()) {
            if (entry.id == id) {
                settings.SetDictionaryName(entry.title, name);
            }
        }
        settings.Sync();
        stale = true;
        Changed();
    }

    void SetOwnCss(qint64 id, const QString& css) override {
        ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
        for (const DictionaryEntry& entry : List()) {
            if (entry.id == id) {
                settings.SetDictionaryCss(entry.title, css);
            }
        }
        settings.Sync();
        stale = true;
        Changed();
    }

    void SetFold(const QList<qint64>& ids, const QString& fold) override {
        ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
        for (const DictionaryEntry& entry : List()) {
            if (ids.contains(entry.id)) {
                settings.SetDictionaryFold(entry.title, fold);
            }
        }
        settings.Sync();
        stale = true;
        Changed();
    }

    void SetKind(const QList<qint64>& ids, const QString& kind) override {
        // A setting, not the database's: it may change while an import runs.
        ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
        for (const DictionaryEntry& entry : List()) {
            if (ids.contains(entry.id)) {
                settings.SetDictionaryKind(entry.title, kind);
            }
        }
        settings.Sync();
        stale = true;
        Changed();
    }

    [[nodiscard]] bool CategoriesInFields() const override {
        const QString fields = ReaderUi::ReaderSession::Instance().Settings().AnkiFieldMap();
        return fields.contains(QStringLiteral("{monolingual-definition")) || fields.contains(QStringLiteral("{bilingual-definition"));
    }

    void SetCategory(const QList<qint64>& ids, const QString& category) override {
        ReaderApp::ReaderSettings& settings = ReaderUi::ReaderSession::Instance().Settings();
        for (const DictionaryEntry& entry : List()) {
            if (ids.contains(entry.id)) {
                settings.SetDictionaryCategory(entry.title, category);
            }
        }
        settings.Sync();
        stale = true;
        Changed();
    }

    void Reorder(const QList<qint64>& wanted) override {
        if (Refused()) {
            return;
        }
        // The whole order is written: the names dictionaries keep their places in it, the
        // others take the places the others had, in their new order.
        const QList<DictionaryEntry> current = List();
        QSet<qint64> existing_other;
        for (const DictionaryEntry& entry : current) {
            if (!entry.names) {
                existing_other.insert(entry.id);
            }
        }
        const QSet<qint64> wanted_set(wanted.begin(), wanted.end());
        if (wanted.size() != existing_other.size() || wanted_set != existing_other) {
            return; // not the same dictionaries: the list changed meanwhile
        }
        QList<qint64> order;
        int next = 0;
        for (const DictionaryEntry& entry : current) {
            if (entry.names) {
                order.append(entry.id);
            } else {
                order.append(wanted[next++]);
            }
        }
        try {
            Database().SetOrder(order);
            QList<qint64> now;
            for (const ReaderApp::DictionaryInfo& info : Database().Dictionaries()) {
                if (order.contains(info.id)) {
                    now.append(info.id);
                }
            }
            QList<qint64> asked;
            for (const qint64 id : order) {
                if (now.contains(id)) {
                    asked.append(id);
                }
            }
            if (now != asked) {
                Say(NotSaved); // the order shown goes back to the saved one (stale, below)
            }
        } catch (const std::exception& error) {
            Say(QStringLiteral("Couldn't change the order: %1").arg(QString::fromUtf8(error.what())));
        }
        stale = true;
        Changed();
    }

    void Delete(const QList<qint64>& ids) override {
        if (ids.isEmpty() || Refused()) {
            return;
        }
        QString title;
        for (const DictionaryEntry& entry : list) {
            title = entry.id == ids.first() ? entry.title : title;
        }
        const QString what = ids.size() == 1 ? title : QStringLiteral("%1 dictionaries").arg(ids.size());
        work = {};
        work.busy = true;
        work.doing = QStringLiteral("Deleting %1").arg(what);
        Changed();
        // Taking a large dictionary out of the old file takes a while: not on the window's thread.
        pool.start([this, ids, what] {
            QString problem;
            try {
                Database().Delete(ids);
                // Nothing is deleted when the library's list cannot be saved without it.
                for (const ReaderApp::DictionaryInfo& info : Database().Dictionaries()) {
                    if (ids.contains(info.id)) {
                        problem = QStringLiteral("couldn't update the dictionary list");
                        break;
                    }
                }
            } catch (const std::exception& error) {
                problem = QString::fromUtf8(error.what());
                LOG_ERROR(Frontend, "[Reader] Deleting dictionaries failed: {}", error.what());
            }
            QMetaObject::invokeMethod(&context, [this, what, problem] {
                work = {};
                stale = true;
                Say(problem.isEmpty() ? QStringLiteral("Deleted %1").arg(what)
                                      : QStringLiteral("Couldn't delete %1: %2").arg(what, problem));
                Changed();
            }, Qt::QueuedConnection);
        });
    }

    void Import(const QStringList& paths) override {
        if (Refused()) {
            return;
        }
        // Recursively collect all .zip files under selected folders (supporting nested layouts
        // such as 日本語/国語/大辞泉/x.zip) in sorted path order.
        QStringList files;
        for (const QString& path : paths) {
            if (QFileInfo(path).isDir()) {
                QStringList found;
                QDirIterator walk(path, {QStringLiteral("*.zip"), QStringLiteral("*.ZIP")}, QDir::Files,
                                  QDirIterator::Subdirectories);
                while (walk.hasNext()) {
                    found.append(walk.next());
                }
                found.sort();
                files += found;
            } else if (!path.isEmpty()) {
                files.append(path);
            }
        }
        if (files.isEmpty()) {
            Say(QStringLiteral("No Yomitan dictionary files (.zip) found"));
            return;
        }
        // Each file's own word on what it is, first: one that is another edition of an installed
        // dictionary is asked about before anything is imported.
        problems.clear();
        last_import.clear();
        stopped = false;
        work = {};
        work.busy = true;
        work.doing = QStringLiteral("Reading files");
        Changed();
        pool.start([this, files] {
            QList<DictionaryFile> found;
            for (const QString& path : files) {
                if (stopped) {
                    break;
                }
                const QJsonObject index = ReaderApp::DictionaryImporter::IndexOf(path);
                found.append({path, index.value(QStringLiteral("title")).toString().trimmed(),
                              DictionarySetup::RevisionText(index.value(QStringLiteral("revision"))).trimmed()});
            }
            QMetaObject::invokeMethod(&context, [this, files, found] { AskThenBegin(files, found); }, Qt::QueuedConnection);
        });
    }

    QList<RecommendedEntry> Recommended() override {
        QStringList titles;
        for (const DictionaryEntry& entry : List()) {
            titles.append(entry.title);
        }
        QList<RecommendedEntry> out;
        for (const ReaderApp::RecommendedDictionary& one : ReaderApp::RecommendedDictionaries) {
            if (!ReaderApp::RecommendedInstalled(one, titles)) {
                out.append({QString::fromLatin1(one.name), QString::fromLatin1(one.gives), one.megabytes,
                            !ReaderApp::RecommendedCovered(one, titles)});
            }
        }
        return out;
    }

    void DownloadRecommended() override {
        QStringList names;
        for (const RecommendedEntry& one : Recommended()) {
            if (one.chosen) {
                names.append(one.name);
            }
        }
        DownloadRecommended(names);
    }

    void DownloadRecommended(const QStringList& names) override {
        if (Refused()) {
            return;
        }
        if (names.isEmpty()) {
            Say(QStringLiteral("The recommended dictionaries are already installed"));
            return;
        }
        problems.clear();
        stopped = false;
        fetch.clear();
        fetched.clear();
        fetched_names.clear();
        fetched_megabytes = 0;
        fetch_megabytes = 0;
        for (const ReaderApp::RecommendedDictionary& one : ReaderApp::RecommendedDictionaries) {
            if (names.contains(QString::fromLatin1(one.name))) {
                fetch.append(&one);
                fetch_megabytes += one.megabytes;
            }
        }
        FetchNext();
    }

    /// The next recommended dictionary's file fetched with the system's curl, or, when all are
    /// here, their import.
    void FetchNext() {
        if (fetch.isEmpty()) {
            std::deque<Job> jobs;
            for (const QString& file : std::as_const(fetched)) {
                jobs.push_back({file});
            }
            Begin(std::move(jobs), true);
            return;
        }
        const ReaderApp::RecommendedDictionary& one = *fetch.first();
        const QString name = QString::fromLatin1(one.name);
        const QString file = ReaderUi::ReaderSession::DataDirectory() + QLatin1Char('/') + QString::fromLatin1(one.file);
        QFile::remove(file);
        work = {};
        work.busy = true;
        work.doing = QStringLiteral("Downloading %1").arg(name);
        work.total = fetch_megabytes;
        work.done = fetched_megabytes;
        work.unit = QStringLiteral("MB");
        download = new QProcess(&context);
        // How far it is: the file's size as it grows (curl says nothing while it is quiet).
        download_ticks = new QTimer(download);
        QObject::connect(download_ticks, &QTimer::timeout, &context, [this, file] {
            work.done = fetched_megabytes + static_cast<int>(QFileInfo(file).size() / 1048576);
            if (work.done > work.total) {
                work.total = work.done;
            }
            Changed();
        });
        download_ticks->start(250);
        QObject::connect(download, &QProcess::finished, &context, [this, file, name] { Downloaded(file, name); });
        QObject::connect(download, &QProcess::errorOccurred, &context, [this, file, name](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                Downloaded(file, name);
            }
        });
        download->start(QStringLiteral("curl"),
                        {QStringLiteral("-L"), QStringLiteral("--proto"), QStringLiteral("=https"),
                         QStringLiteral("--proto-redir"), QStringLiteral("=https"), QStringLiteral("--connect-timeout"),
                         QStringLiteral("30"), QStringLiteral("--fail"), QStringLiteral("--silent"),
                         QStringLiteral("--show-error"), QStringLiteral("--max-time"), QStringLiteral("600"),
                         QStringLiteral("-o"), file, QString::fromLatin1(one.address)});
        Changed();
    }

    bool Updatable() override {
        if (stale && !work.busy) {
            Read();
        }
        return updatable;
    }

    QStringList UpdatesFound() const override {
        QStringList titles;
        for (const Update& one : updates) {
            titles.append(one.title);
        }
        return titles;
    }

    QList<DictionaryUpdate> PendingUpdates() const override {
        QList<DictionaryUpdate> list_out;
        for (const Update& one : updates) {
            list_out.append({one.title, one.revision, one.new_revision});
        }
        return list_out;
    }

    void CheckUpdates() override {
        if (Refused()) {
            return;
        }
        QList<Update> ask;
        try {
            for (const ReaderApp::DictionaryInfo& info : Database().Dictionaries()) {
                if (info.scope.isEmpty() && WebAddress(info.index_url)) {
                    ask.append({info.id, info.title, info.revision, QString(), info.download_url, info.index_url});
                }
            }
        } catch (const std::exception& error) {
            LOG_ERROR(Frontend, "[Reader] Reading the dictionaries failed: {}", error.what());
        }
        if (ask.isEmpty()) {
            Say(QStringLiteral("No installed dictionary offers updates"));
            return;
        }
        updates.clear();
        problems.clear();
        last_import.clear();
        stopped = false;
        work = {};
        work.busy = true;
        work.checking = true;
        work.doing = QStringLiteral("Checking for updates");
        work.total = static_cast<int>(ask.size());
        Changed();
        pool.start([this, ask] {
            QList<Update> found;
            int answered = 0, asked = 0;
            for (Update one : ask) {
                if (stopped) {
                    break;
                }
                QByteArray answer;
                // An index is small: one that is not is no index.
                const bool fine = Curl({QStringLiteral("-L"), QStringLiteral("--proto"), QStringLiteral("=https,http"),
                                        QStringLiteral("--connect-timeout"), QStringLiteral("10"), QStringLiteral("--max-time"),
                                        QStringLiteral("25"), QStringLiteral("--max-filesize"), QStringLiteral("1048576"),
                                        QStringLiteral("--fail"), QStringLiteral("--silent"), one.index},
                                       &answer, {});
                ++asked;
                if (fine) {
                    const DictionarySetup::UpdateCheck parsed =
                        DictionarySetup::ParseUpdateIndex(answer, one.revision, one.download);
                    if (parsed.valid_json) {
                        ++answered;
                        if (parsed.has_update) {
                            one.new_revision = parsed.revision;
                            one.download = parsed.download;
                            found.append(one);
                        }
                    }
                }
                QMetaObject::invokeMethod(&context, [this, asked] {
                    work.done = asked;
                    Changed();
                }, Qt::QueuedConnection);
            }
            QMetaObject::invokeMethod(&context, [this, found, answered, asked] {
                const bool cancelled = stopped;
                work = {};
                updates = cancelled ? QList<Update>() : found;
                const QStringList titles = UpdatesFound();
                if (cancelled) {
                    Say(QStringLiteral("Cancelled"));
                } else {
                    Say(DictionarySetup::UpdateCheckSummary(titles, std::max(0, asked - answered)));
                }
                Changed();
            }, Qt::QueuedConnection);
        });
    }

    void ApplyUpdates() override {
        if (updates.isEmpty() || Refused()) {
            return;
        }
        if (stale) {
            Read(); // drops the updates of dictionaries that are gone
        }
        if (updates.isEmpty()) {
            Changed();
            return;
        }
        const QList<Update> todo = updates;
        updates.clear();
        problems.clear();
        last_import.clear();
        stopped = false;
        work = {};
        work.busy = true;
        work.updating = true;
        work.files = static_cast<int>(todo.size());
        work.file = 1;
        work.doing = QStringLiteral("Downloading %1").arg(todo.first().title);
        Changed();
        pool.start([this, todo] {
            QStringList updated, failed;
            int number = 0;
            for (const Update& one : todo) {
                ++number;
                if (stopped) {
                    break;
                }
                const auto tell = [this, number](const QString& doing, int done, int total, const QString& unit) {
                    QMetaObject::invokeMethod(&context, [this, number, doing, done, total, unit] {
                        work.file = number;
                        work.doing = doing;
                        work.done = done;
                        work.total = total;
                        work.unit = unit;
                        Changed();
                    }, Qt::QueuedConnection);
                };
                const QString problem = UpdateOne(one, tell);
                if (problem.isEmpty()) {
                    updated.append(one.title);
                } else if (!stopped) {
                    failed.append(problem);
                    LOG_ERROR(Frontend, "[Reader] Dictionary update: {}", problem.toStdString());
                }
            }
            if (!updated.isEmpty()) {
                QMetaObject::invokeMethod(&context, [this] {
                    work.doing = QStringLiteral("Indexing dictionaries");
                    work.total = 0;
                    Changed();
                }, Qt::QueuedConnection);
                try {
                    Database().Compact();
                } catch (const std::exception& error) {
                    LOG_WARNING(Frontend, "[Reader] Indexing dictionaries failed: {}", error.what());
                }
            }
            QMetaObject::invokeMethod(&context, [this, updated, failed] {
                const bool cancelled = stopped;
                work = {};
                Read();
                problems = failed;
                QStringList parts;
                if (updated.size() == 1) {
                    parts.append(QStringLiteral("Updated %1").arg(updated.first()));
                } else if (!updated.isEmpty()) {
                    parts.append(QStringLiteral("Updated %1 dictionaries").arg(updated.size()));
                }
                if (updated.isEmpty() && !failed.isEmpty()) {
                    parts.append(QStringLiteral("No dictionaries updated"));
                }
                if (!failed.isEmpty()) {
                    parts.append(failed.size() == 1 ? QStringLiteral("1 error") : QStringLiteral("%1 errors").arg(failed.size()));
                }
                if (cancelled) {
                    parts.append(QStringLiteral("cancelled"));
                }
                last_import = parts.join(QStringLiteral(" · "));
                Say(last_import);
                Changed();
            }, Qt::QueuedConnection);
        });
    }

    bool FasterImports() const override {
        return QSettings().value(QStringLiteral("dictionaries/faster_imports"), true).toBool();
    }

    bool ShowCategories() const override {
        const QVariant said = QSettings().value(QStringLiteral("dictionaries/show_categories"));
        return said.isValid() ? said.toBool()
                              : CategoriesInFields() || !ReaderUi::ReaderSession::Instance().Settings().DictionaryCategories().isEmpty();
    }

    void SetShowCategories(bool on) override {
        QSettings().setValue(QStringLiteral("dictionaries/show_categories"), on);
        Changed();
    }

    void SetFasterImports(bool on) override {
        QSettings().setValue(QStringLiteral("dictionaries/faster_imports"), on);
        Changed();
    }

    void Cancel() override {
        if (!work.busy) {
            return;
        }
        stopped = true;
        queue.clear();
        if (download != nullptr) {
            download->kill();
        }
    }

private:
    /// A dictionary to ask about, and what its address answered.
    struct Update {
        qint64 id{};
        QString title;
        QString revision;
        QString new_revision;
        QString download;
        QString index;
    };

    /// Only web addresses are asked: an index names its own, and must not name a file of this computer.
    static bool WebAddress(const QString& address) {
        return address.startsWith(QStringLiteral("https://")) || address.startsWith(QStringLiteral("http://"));
    }

    /// The system's curl run to its end on this (a pool's) thread, `tick` called a few times a
    /// second; false when it failed, is not there, or the work was cancelled. `out`: what it printed.
    bool Curl(const QStringList& arguments, QByteArray* out, const std::function<void()>& tick) {
        QProcess curl;
        curl.start(QStringLiteral("curl"), arguments);
        if (!curl.waitForStarted(5000)) {
            return false;
        }
        while (curl.state() != QProcess::NotRunning) {
            curl.waitForFinished(250);
            if (stopped) {
                curl.kill();
                curl.waitForFinished(2000);
                return false;
            }
            if (tick) {
                tick();
            }
        }
        if (out != nullptr) {
            *out = curl.readAllStandardOutput();
        }
        return curl.exitStatus() == QProcess::NormalExit && curl.exitCode() == 0;
    }

    /// One newer revision fetched and put in the old one's place, on a pool's thread. What went
    /// wrong, or nothing. The old dictionary is only replaced once the new revision imports cleanly.
    QString UpdateOne(const Update& one, const std::function<void(const QString&, int, int, const QString&)>& tell) {
        const QString file =
            ReaderUi::ReaderSession::DataDirectory() + QStringLiteral("/update-%1.zip").arg(one.id);
        QFile::remove(file);
        tell(QStringLiteral("Downloading %1").arg(one.title), 0, 0, QStringLiteral("MB"));
        const bool fetched_it = Curl({QStringLiteral("-L"), QStringLiteral("--proto"), QStringLiteral("=https,http"),
                                      QStringLiteral("--connect-timeout"), QStringLiteral("30"), QStringLiteral("--fail"),
                                      QStringLiteral("--silent"), QStringLiteral("--max-time"), QStringLiteral("900"),
                                      QStringLiteral("-o"), file, one.download},
                                     nullptr, [&] {
                                         tell(QStringLiteral("Downloading %1").arg(one.title),
                                              static_cast<int>(QFileInfo(file).size() / 1048576), 0, QStringLiteral("MB"));
                                     });
        if (!fetched_it) {
            QFile::remove(file);
            return QStringLiteral("%1: couldn't download the new version. Check your connection and try again.").arg(one.title);
        }
        const QJsonObject downloaded_index = ReaderApp::DictionaryImporter::IndexOf(file);
        const QString downloaded_rev = DictionarySetup::RevisionText(downloaded_index.value(QStringLiteral("revision")));
        if (!downloaded_rev.isEmpty() && !DictionarySetup::IsNewerRevision(one.revision, downloaded_rev)) {
            QFile::remove(file);
            return QStringLiteral("%1: already the latest version").arg(one.title);
        }
        try {
            return ReaderApp::ApplyDictionaryUpdate(
                Database(), one.id, one.title, one.revision, file,
                [&](int done, int total, const QString& title) {
                    tell(QStringLiteral("Importing %1").arg(title.isEmpty() ? one.title : title), done, total, QString());
                },
                [this] { return !stopped.load(); },
                [this](const QString& from, const QString& to) {
                    // Carry over title-keyed dictionary settings to the updated title on the UI
                    // thread. Queued (not blocking) so destroying the shelf during an update
                    // cannot deadlock on pool.waitForDone().
                    QMetaObject::invokeMethod(&context, [from, to] { Carry(from, to); }, Qt::QueuedConnection);
                });
        } catch (const std::exception& error) {
            QFile::remove(file);
            return QStringLiteral("%1: %2").arg(one.title, QString::fromUtf8(error.what()));
        }
    }

    /// Copies custom popup name, CSS, fold mode, type, and card category from title `from` to
    /// `to` where `to` has no explicit override.
    static void Carry(const QString& from, const QString& to) {
        ReaderUi::ReaderSession::Instance().Settings().CarryDictionarySettings(from, to);
    }

    static ReaderApp::DictionaryDatabase& Database() {
        return ReaderUi::ReaderSession::Instance().Dictionaries();
    }

    void Say(const QString& text) {
        if (say) {
            say(text);
        }
    }

    void Changed() {
        if (changed) {
            changed();
        }
    }

    bool Refused() {
        if (!work.busy) {
            return false;
        }
        const bool cancellable = !work.doing.startsWith(QStringLiteral("Deleting")) &&
                                 !work.doing.startsWith(QStringLiteral("Indexing"));
        Say(cancellable ? QStringLiteral("Wait for the current operation to finish, or cancel it first")
                        : QStringLiteral("Wait for the current operation to finish"));
        return true;
    }

    void Read() {
        stale = false;
        list.clear();
        updatable = false;
        try {
            const QHash<QString, QString> chosen = ReaderUi::ReaderSession::Instance().Settings().DictionaryKinds();
            const QHash<QString, QString> categories = ReaderUi::ReaderSession::Instance().Settings().DictionaryCategories();
            const QJsonObject folds = ReaderUi::ReaderSession::Instance().Settings().DictionaryFolds();
            const QJsonObject own_names = ReaderUi::ReaderSession::Instance().Settings().DictionaryNames();
            const QJsonObject own_css = ReaderUi::ReaderSession::Instance().Settings().DictionaryCss();
            for (const ReaderApp::DictionaryInfo& info : Database().Dictionaries()) {
                updatable = updatable || (info.scope.isEmpty() && WebAddress(info.index_url));
                DictionaryEntry entry{info.id, info.title, info.revision, info.author, info.description, info.frequency_mode,
                                      info.term_count, info.meta_count, info.meta_mode, info.media, info.enabled,
                                      !info.scope.isEmpty(), info.kanji_count};
                // The popup's own rule (PopupModel::KindOf), so that the page says what the popup does.
                const QString by_title = ReaderApp::PopupModel::KindOfTitle(info.title);
                entry.kind_auto = !info.scope.isEmpty() ? QStringLiteral("name") : by_title.isEmpty() ? QStringLiteral("word") : by_title;
                entry.kind_chosen = chosen.contains(info.title);
                entry.kind = entry.kind_chosen ? chosen.value(info.title) : entry.kind_auto;
                entry.fold = folds.value(info.title).toString();
                entry.own_name = own_names.value(info.title).toString();
                entry.own_css = own_css.value(info.title).toString();
                if (info.term_count > 0) {
                    entry.marker = ReaderApp::CardBuilder::SingleGlossaryMarker(info.title);
                    entry.category_auto = info.scope.isEmpty() ? ReaderApp::CardBuilder::CategoryOfTitle(info.title) : QString();
                    entry.category_chosen = categories.contains(info.title);
                    entry.category = entry.category_chosen ? ReaderApp::CardBuilder::CategoryOf(info.title, categories) : entry.category_auto;
                }
                list.append(entry);
            }
            // An update found for a dictionary that was deleted or replaced since is not offered.
            updates.removeIf([this](const Update& one) {
                return std::ranges::none_of(list, [&](const DictionaryEntry& entry) {
                    return entry.id == one.id && entry.revision == one.revision;
                });
            });
        } catch (const std::exception& error) {
            LOG_ERROR(Frontend, "[Reader] Reading the dictionaries failed: {}", error.what());
        }
    }

    void Downloaded(const QString& file, const QString& name) {
        if (download == nullptr) {
            return;
        }
        if (download_ticks != nullptr) {
            download_ticks->stop();
            download_ticks = nullptr;
        }
        const bool started = download->error() != QProcess::FailedToStart;
        const bool fine = started && download->exitStatus() == QProcess::NormalExit && download->exitCode() == 0;
        const int code = started ? download->exitCode() : -1;
        const QString said = started ? QString::fromUtf8(download->readAllStandardError()).trimmed() : QString();
        download->deleteLater();
        download = nullptr;
        if (stopped || !fine) {
            QFile::remove(file);
            for (const QString& had : std::as_const(fetched)) {
                QFile::remove(had);
            }
            fetch.clear();
            fetched.clear();
            work = {};
            if (!stopped) {
                if (!said.isEmpty()) {
                    LOG_ERROR(Frontend, "[Reader] Downloading {} failed: {}", name.toStdString(), said.toStdString());
                }
                // curl's codes for no name found, no connection and a connection lost or too slow.
                const bool offline = code == 6 || code == 7 || code == 28 || code == 35 || code == 56;
                Say(!started  ? QStringLiteral("Couldn't download %1 on this computer. Import a Yomitan .zip file instead.").arg(name)
                    : offline ? QStringLiteral("Couldn't download %1. Check your connection and try again.").arg(name)
                    : code == 23 ? QStringLiteral("Couldn't download %1. The disk is full or can't be written to.").arg(name)
                              : QStringLiteral("Couldn't download %1. Try again later, or import a Yomitan .zip file.").arg(name));
            }
            Changed();
            return;
        }
        fetched_megabytes += fetch.first()->megabytes;
        fetch.removeFirst();
        fetched.append(file);
        fetched_names.append(name);
        FetchNext();
    }

    /// Returns how many dictionary files to import concurrently based on available RAM and the
    /// Faster Imports setting. Because single-file imports leave CPU cores idle while parallel
    /// imports peak in memory usage (benchmarks on 172 dictionaries / 7 GB peaked at ~4.5 GB for
    /// 3 concurrent workers and regressed beyond 3), this picks 3 workers with >= 8 GB free RAM,
    /// 2 with >= 5 GB, and 1 otherwise or when Faster Imports is disabled.
    static int SideBySide() {
        if (const char* asked = std::getenv("FUROSHIKI_DICT_SIDE_BY_SIDE")) { // for the benches
            return std::clamp(std::atoi(asked), 1, 16);
        }
        if (!QSettings().value(QStringLiteral("dictionaries/faster_imports"), true).toBool()) {
            qInfo("dictionaries: Faster imports is off, 1 file imported at a time");
            return 1;
        }
        double gigabytes = 0;
        if (const char* said = std::getenv("FUROSHIKI_DICT_FREE_GB")) { // for the tests
            gigabytes = std::atof(said);
        } else {
#ifdef _WIN32
            MEMORYSTATUSEX status{};
            status.dwLength = sizeof(status);
            if (GlobalMemoryStatusEx(&status)) {
                gigabytes = static_cast<double>(status.ullAvailPhys) / (1024.0 * 1024.0 * 1024.0);
            }
#else
            // MemAvailable: what programs can have without swapping, the files' cache counted in.
            QFile info(QStringLiteral("/proc/meminfo"));
            if (info.open(QIODevice::ReadOnly)) {
                for (const QByteArray& line : info.readAll().split('\n')) {
                    if (line.startsWith("MemAvailable:")) {
                        gigabytes = line.mid(13).trimmed().split(' ').value(0).toDouble() / (1024.0 * 1024.0);
                    }
                }
            }
#endif
        }
        const int by_memory = gigabytes >= 8 ? 3 : gigabytes >= 5 ? 2 : 1;
        const int count = std::clamp(QThread::idealThreadCount() / 4, 1, by_memory);
        qInfo("dictionaries: %.1f GB of memory free, %d file(s) imported at a time", gigabytes, count);
        return count;
    }

    /// The order the files were given in, kept in the library though they finish in any order:
    /// each waits, its files written, until every file before it is done.
    struct Order {
        std::mutex mutex;
        std::condition_variable turn;
        std::vector<bool> done;
        void Wait(int index) {
            std::unique_lock lock(mutex);
            turn.wait(lock, [&] { return std::all_of(done.begin(), done.begin() + index, [](bool was) { return was; }); });
        }
        void Done(int index) {
            {
                std::lock_guard lock(mutex);
                done[static_cast<std::size_t>(index)] = true;
            }
            turn.notify_all();
        }
    };

    /// One file being imported: what the page says of it.
    struct Running {
        QString title;
        int done{};
        int total{};
    };

    /// A file to import, and the installed dictionary it replaces (0: none).
    struct Job {
        QString file;
        qint64 replaces{};
        QString old_title;
    };

    /// The files read: the page is asked about those that would replace a dictionary, then all
    /// are imported.
    void AskThenBegin(const QStringList& files, const QList<DictionaryFile>& found) {
        work = {};
        if (stopped) {
            Say(QStringLiteral("Cancelled"));
            Changed();
            return;
        }
        const QList<DictionaryReplace> replace = FindReplacements(found, List(), [](const QString& title) {
            return QString::fromStdString(Dict::TitleWithoutDate(title.toStdString()));
        });
        const auto begin = [this, files, replace](const std::optional<QList<qint64>>& ids) {
            if (Refused()) {
                return;
            }
            std::deque<Job> jobs;
            for (const QString& file : files) {
                Job job{file};
                bool asked = false;
                for (const DictionaryReplace& one : replace) {
                    if (one.file == file) {
                        asked = true;
                        if (ids && ids->contains(one.id)) {
                            job.replaces = one.id;
                            job.old_title = one.title;
                        }
                    }
                }
                if (ids || !asked) {
                    jobs.push_back(job);
                }
            }
            if (jobs.empty()) {
                return;
            }
            Begin(std::move(jobs), false);
        };
        if (replace.isEmpty() || !ask_replace) {
            begin(QList<qint64>());
            return;
        }
        Changed(); // the page as it is without the work, under the question
        ask_replace(replace, begin);
    }

    /// The files' import, a few at a time (SideBySide()), each on a thread of the imports' pool.
    void Begin(std::deque<Job> jobs, bool downloaded_) {
        problems.clear();
        last_import.clear();
        stopped = false;
        downloaded = downloaded_;
        queue = std::move(jobs);
        files_count = static_cast<int>(queue.size());
        imported = 0;
        replaced.clear();
        already = 0;
        update_links_added = 0;
        last_title.clear();
        last_entries = 0;
        work = {};
        work.busy = true;
        work.files = files_count;
        order = std::make_shared<Order>();
        order->done.assign(static_cast<std::size_t>(files_count), false);
        running.clear();
        writing = 0;
        finished = 0;
        took.start();
        // One at a time without the engine: the database of before takes one writer.
        limit = Database().Engine() != nullptr ? SideBySide() : 1;
        Next();
    }

    /// The page's line: the earliest file still going, and the banks of all that are.
    void Tell() {
        if (running.empty()) {
            return;
        }
        work.file = std::min(finished + 1, files_count);
        work.doing = QStringLiteral("Importing %1").arg(running.begin()->second.title);
        work.done = 0;
        work.total = 0;
        for (const auto& [index, one] : running) {
            work.done += one.done;
            work.total += one.total;
        }
        work.unit.clear();
        Changed();
    }

    void Next() {
        while (!queue.empty() && writing < limit && static_cast<int>(running.size()) < 64) {
            const Job job = queue.front();
            const QString file = job.file;
            queue.pop_front();
            const int index = files_count - static_cast<int>(queue.size()) - 1;
            running[index] = {QFileInfo(file).completeBaseName(), 0, 0};
            ++writing;
            import_pool.start([this, job, file, index, turn = order] {
                ReaderApp::DictionaryImporter importer(Database());
                // Whether this file still holds one of the places: given up once, when its files
                // are written or, for one that never got that far, when it is done.
                auto holds = std::make_shared<std::atomic<bool>>(true);
                const auto give_up = [this, holds] {
                    if (holds->exchange(false)) {
                        QMetaObject::invokeMethod(&context, [this] {
                            --writing;
                            Next();
                        }, Qt::QueuedConnection);
                    }
                };
                importer.before_join = [turn, index, give_up] {
                    give_up();
                    turn->Wait(index);
                };
                const ReaderApp::DictionaryImporter::Result result = importer.Import(
                    file,
                    [this, index](int done, int total, const QString& title) {
                        QMetaObject::invokeMethod(&context, [this, index, done, total, title] {
                            const auto found = running.find(index);
                            if (found == running.end()) {
                                return;
                            }
                            if (!title.isEmpty()) {
                                found->second.title = title;
                            }
                            found->second.done = done;
                            found->second.total = total;
                            Tell();
                        }, Qt::QueuedConnection);
                    },
                    [this] { return !stopped.load(); }, job.replaces);
                turn->Done(index);
                give_up();
                QMetaObject::invokeMethod(&context, [this, job, index, result] {
                    running.erase(index);
                    ++finished;
                    Imported(job, result);
                }, Qt::QueuedConnection);
            });
        }
        if (running.empty()) {
            Finished();
            return;
        }
        Tell();
    }

    void Imported(const Job& job, const ReaderApp::DictionaryImporter::Result& result) {
        const QString& file = job.file;
        // Each import's speed, in Furoshiki's log, for whoever looks into a slow one.
        LOG_INFO(Frontend, "[Reader] Dictionary {} ({})", result.Summary().toStdString(),
                 (downloaded ? QStringLiteral("downloaded") : QFileInfo(file).fileName()).toStdString());
        if (downloaded) {
            QFile::remove(file);
        }
        if (result.ok && job.replaces > 0) {
            // Its place came with the engine's replacement; its name, category, type and CSS are
            // kept by title, which another edition may have changed.
            replaced.append(result.title);
            if (result.title != job.old_title) {
                Carry(job.old_title, result.title);
            }
        } else if (result.ok) {
            ++imported;
            // The title and the entries, for a line on an import of one dictionary.
            last_title = result.title;
            last_entries = result.terms + result.metas + result.kanji;
        }
        already += result.already_there ? 1 : 0;
        update_links_added += result.update_address_added ? 1 : 0;
        if (!result.ok && !stopped && !result.not_dictionary && !result.already_there) {
            problems.append(QStringLiteral("%1: %2").arg(QFileInfo(file).fileName(), result.error));
        }
        // Refresh the displayed list between imports so each dictionary appears live as it finishes
        // instead of leaving the list empty until the whole batch completes.
        Read();
        if (stopped) {
            queue.clear();
        }
        Next();
    }

    void Finished() {
        const bool cancelled = stopped;
        qInfo("dictionaries: %d files read and written in %.2f s", files_count, took.elapsed() / 1000.0);
        if (imported > 0 || !replaced.isEmpty()) {
            // Rebuild the library index off the UI thread while keeping the busy banner up, so
            // Read() and user clicks don't stall on Library::mutex.
            work = {};
            work.busy = true;
            work.doing = QStringLiteral("Indexing dictionaries");
            Changed();
            pool.start([this, cancelled] {
                try {
                    Database().Compact();
                } catch (const std::exception& error) {
                    LOG_WARNING(Frontend, "[Reader] Indexing dictionaries failed: {}", error.what());
                }
                QMetaObject::invokeMethod(&context, [this, cancelled] { Complete(cancelled); }, Qt::QueuedConnection);
            });
            return;
        }
        Complete(cancelled);
    }

    void Complete(bool cancelled) {
        // The whole import's time, in the log, for whoever compares one way of importing with another.
        qInfo("dictionaries: %d of %d files imported in %.2f s%s", imported + static_cast<int>(replaced.size()), files_count, took.elapsed() / 1000.0,
              cancelled ? " (cancelled)" : "");
        work = {};
        Read();
        // One line for all of it, kept on the page until the next import: what came in, what
        // was there already, what learned its update address, what could not be taken.
        QStringList parts;
        if (!replaced.isEmpty()) {
            parts.append(replaced.size() == 1 ? QStringLiteral("Replaced %1").arg(replaced.first())
                                              : QStringLiteral("Replaced %1 dictionaries").arg(replaced.size()));
        }
        if (replaced.isEmpty() || imported > 0 || already > 0 || !problems.isEmpty() || cancelled) {
            QString said = DictionarySetup::ImportSummary(
                {imported, files_count - static_cast<int>(replaced.size()), downloaded, fetched_names, last_title, last_entries, already,
                 update_links_added, static_cast<int>(problems.size()), cancelled});
            if (fetched_names.size() > 2) {
                const QString last = fetched_names.last();
                said.replace(fetched_names.join(QStringLiteral(" and ")),
                             fetched_names.mid(0, fetched_names.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ") + last);
            }
            parts.append(said);
        }
        last_import = parts.join(QStringLiteral(" · "));
        Say(last_import);
        Changed();
    }

    QObject context; ///< What the pool's thread hands its news to, on the window's thread
    QThreadPool pool;
    std::atomic<bool> stopped{false};
    std::deque<Job> queue;
    QThreadPool import_pool;
    std::shared_ptr<Order> order;
    std::map<int, Running> running; ///< By the file's place in what was given
    QElapsedTimer took;
    int limit{1}; ///< How many files this import takes at a time
    int writing{}; ///< Of those, the files still being read and written: SideBySide() at most
    int finished{};
    int files_count{};
    int imported{};
    QStringList replaced; ///< Of the import, the ones that took an installed one's place
    int already{}; ///< Of the import, installed already
    int update_links_added{}; ///< Already installed, and now able to check for updates
    bool downloaded{};
    /// The recommended dictionaries still to fetch, the files fetched so far and their names.
    QList<const ReaderApp::RecommendedDictionary*> fetch;
    QStringList fetched;
    QStringList fetched_names;
    int fetch_megabytes{};
    int fetched_megabytes{};
    QPointer<QProcess> download;
    QPointer<QTimer> download_ticks;
    DictionaryWork work;
    QStringList problems;
    QString last_import;
    QString last_title;   ///< The last dictionary imported, by its title
    qint64 last_entries{}; ///< And how many entries it has
    QList<DictionaryEntry> list;
    bool stale{true};
    bool updatable{};      ///< Some dictionary says where its newer revisions are
    QList<Update> updates; ///< What the last check found, until installed
};

} // namespace

std::unique_ptr<DictionaryShelf> MakeReaderDictionaryShelf() {
    return std::make_unique<ReaderDictionaryShelf>();
}

} // namespace Home
