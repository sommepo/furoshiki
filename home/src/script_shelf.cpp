// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Backend for the Game scripts page (script_shelf.h): manages each console's published script
// index (sommepo/furoshiki-scripts), local and built-in scripts, and per-game names dictionaries.
// Handles background fetching and batch operations across all consoles at once, replacing the
// older per-console window (shared/reader/qt/reader_games.cpp).

#include <algorithm>
#include <atomic>
#include <deque>
#include <exception>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <optional>
#include "reader/core/console.h"
#include "reader/desktop/catalog.h"
#include "reader/desktop/dictionary.h"
#include "reader/desktop/names.h"
#include "reader/desktop/script_index.h"
#include "library/console_rules.h"
#include "reader/qt/host.h"
#include "reader/qt/reader_games.h"
#include "library.h"
#include "play_settings.h"
#include "reader/qt/reader_session.h"
#include "script_shelf.h"

namespace Home {
namespace {

namespace Scripts = ReaderApp::Scripts;

const QString Bundled = QStringLiteral(":/reader/profiles");

/// The consoles of the scripts repository: key, name on the page, its folder there.
struct ListConsole {
    const char* key;
    const char* name;
    const char* folder;
};
constexpr ListConsole ListConsoles[] = {
    {"ps1", "PS1", "ps1"},       {"ps2", "PS2", "ps2"}, {"psp", "PSP", "psp"},          {"psvita", "PS Vita", "vita"},
    {"dc", "Dreamcast", "dreamcast"}, {"nds", "DS", "nds"},  {"3ds", "3DS", "3ds"},
    // The PC engines' cores (IsPcEngine): their game IDs are names such as RANCE01.
    {"system4", "System 4", "system4"}, {"bgi", "BGI", "bgi"}, {"lucifen", "Lucifen", "lucifen"},
    {"nscripter", "NScripter", "nscripter"},
    {"siglus", "Siglus", "siglus"},
    {"pc98", "PC-98", "pc98"},
    // Its core is never part of a published program, but can be installed from a file.
    {"switch", "Switch", "switch"},
#ifndef HOME_PUBLIC
    {"kirikiri", "KiriKiri", "kirikiri"},
    {"catsystem2", "CatSystem2", "catsystem2"},
    {"saturn", "Saturn", "saturn"},
#endif
};

/// Where a console's list is: READER_SCRIPTS_ROOT (a folder or an address with a folder of each
/// console, as the repository's `scripts`, for a list being tried), else the published one.
QUrl ListUrl(const ListConsole& console) {
    QString root = qEnvironmentVariable("READER_SCRIPTS_ROOT").trimmed();
    if (root.isEmpty()) {
        root = QStringLiteral("https://raw.githubusercontent.com/sommepo/furoshiki-scripts/main/scripts");
    }
    const QString address = root + QLatin1Char('/') + QString::fromLatin1(console.folder) + QStringLiteral("/index.json");
    return QDir::isAbsolutePath(root) ? QUrl::fromLocalFile(address) : QUrl(address);
}

/// The console a game's ID is of, where neither a list nor the library says; one of ListConsoles.
QString ConsoleOfId(const QString& id) {
    const std::string console = ::Library::ConsoleOfId(id.toStdString());
    return std::any_of(std::begin(ListConsoles), std::end(ListConsoles), [&](const ListConsole& listed) { return console == listed.key; })
               ? QString::fromStdString(console)
               : QString();
}

std::optional<QByteArray> ReadFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    return file.readAll();
}

/// Temporarily widens ConsoleTraits::GameIdPattern to match game IDs from any console while
/// reading script indexes, local scripts, and folders. ApplyConsole restricts the pattern to the
/// last active console, which would otherwise skip other consoles' entries. Restores it on exit.
class AnyGameId {
public:
    AnyGameId() : was(Reader::ConsoleTraits::GameIdPattern) {
        Reader::ConsoleTraits::GameIdPattern = "[A-Za-z0-9_-]{4,32}";
    }
    ~AnyGameId() {
        Reader::ConsoleTraits::GameIdPattern = was;
    }
    AnyGameId(const AnyGameId&) = delete;
    AnyGameId& operator=(const AnyGameId&) = delete;

private:
    const char* was;
};

class ReaderScriptShelf final : public ScriptShelf {
public:
    ReaderScriptShelf() : net(new QNetworkAccessManager(&context)) {
        pool.setMaxThreadCount(1);
    }

    ~ReaderScriptShelf() override {
        changed = nullptr;
        say = nullptr;
        scripts_changed = nullptr;
        dictionaries_changed = nullptr;
        finally = nullptr;
        cancelled = true;
        queue.clear();
        if (reply) {
            QObject::disconnect(reply, nullptr, &context, nullptr);
            reply->abort();
            reply->deleteLater();
            reply = nullptr;
        }
        pool.waitForDone();
    }

    QList<ScriptGame> Games() override {
        if (stale) {
            Build();
        }
        return games;
    }

    QList<std::pair<QString, QString>> Consoles() const override {
        QList<std::pair<QString, QString>> out;
        for (const ListConsole& console : ListConsoles) {
            out.append({QString::fromLatin1(console.key), QString::fromLatin1(console.name)});
        }
        return out;
    }

    QList<ScriptLibraryGame> Published() override {
        const AnyGameId any;
        QList<ScriptLibraryGame> out;
        for (const ListConsole& console : ListConsoles) {
            const QString key = QString::fromLatin1(console.key);
            if (!lists.contains(key) && !kept_read.contains(key)) {
                kept_read.insert(key);
                if (const auto bytes = ReadFile(KeptList(key))) {
                    if (const auto index = Scripts::ParseIndex(*bytes, nullptr)) {
                        kept.insert(key, *index);
                    }
                }
            }
            for (const Scripts::Entry& entry : lists.contains(key) ? lists[key].index.entries : kept.value(key).entries) {
                out.append({entry.id, entry.title, key});
            }
        }
        return out;
    }

    void RefreshPublished() override {
        const QDateTime now = QDateTime::currentDateTime();
        if (work.busy || (quiet_tried.isValid() && quiet_tried.secsTo(now) < 60 * 60)) {
            return;
        }
        QDateTime oldest;
        for (const ListConsole& console : ListConsoles) {
            const QFileInfo file(KeptList(QString::fromLatin1(console.key)));
            if (file.exists() && (!oldest.isValid() || file.lastModified() < oldest)) {
                oldest = file.lastModified();
            }
        }
        if (oldest.isValid() && oldest.secsTo(now) < 24 * 60 * 60) {
            return;
        }
        quiet_tried = now;
        quiet = true;
        FetchLists();
    }

    void FetchLists() override {
        if (work.busy) {
            return;
        }
        problems.clear();
        last.clear();
        Begin(QStringLiteral("Fetching script lists"), static_cast<int>(std::size(ListConsoles)));
        for (const ListConsole& console : ListConsoles) {
            const QString key = QString::fromLatin1(console.key);
            const QUrl url = ListUrl(console);
            queue.push_back({url, [this, key, url](const std::optional<QByteArray>& bytes, const QString& error) {
                                 if (!bytes && not_there && IsPcEngine(key)) {
                                     // A PC engine's list that the scripts repository does not
                                     // have yet: no scripts for it, and nothing gone wrong.
                                     lists.remove(key);
                                     kept.remove(key);
                                     QFile::remove(KeptList(key));
                                 } else if (!bytes) {
                                     problems.append(QStringLiteral("%1 script list: %2").arg(NameOf(key), error));
                                 } else {
                                     QString why;
                                     if (auto index = Scripts::ParseIndex(*bytes, &why)) {
                                         lists[key] = {*index, url};
                                         KeepList(key, *bytes);
                                     } else {
                                         problems.append(QStringLiteral("%1 script list: %2").arg(NameOf(key), why));
                                     }
                                 }
                                 Step();
                             }});
        }
        Finally([this] {
            if (std::exchange(quiet, false) && !problems.isEmpty()) {
                // Not asked for: the Game scripts page fetches them again when it is opened.
                problems.clear();
                last.clear();
                return;
            }
            if (!cancelled) {
                fetched = true;
                engines_due = true;
            }
            const int failed = static_cast<int>(problems.size());
            if (cancelled) {
                last = QStringLiteral("Cancelled");
            } else if (failed == 0) {
                last.clear();
            } else {
                last = failed == 1 ? QStringLiteral("Couldn't fetch 1 script list")
                                   : QStringLiteral("Couldn't fetch %1 script lists").arg(failed);
            }
        });
        Next();
    }

    bool ListsFetched() const override {
        return fetched;
    }

    ScriptWork Work() const override {
        return work;
    }

    QString LastAction() const override {
        return last;
    }

    QStringList Problems() const override {
        return problems;
    }

    void ClearProblems() override {
        problems.clear();
        last.clear();
        Changed();
    }

    void Install(const QStringList& ids) override {
        if (Refused()) {
            return;
        }
        const AnyGameId any;
        problems.clear();
        last.clear();
        QList<std::pair<Scripts::Entry, QUrl>> wanted;
        for (const QString& id : ids) {
            if (const auto found = EntryOf(id)) {
                wanted.append(*found);
            }
        }
        if (wanted.isEmpty()) {
            Say(QStringLiteral("No downloadable script is available for the selected games"));
            return;
        }
        Begin(wanted.size() == 1 ? QStringLiteral("Installing %1").arg(wanted.first().first.title)
                                 : QStringLiteral("Installing %1 scripts").arg(wanted.size()),
              static_cast<int>(wanted.size()));
        auto installed = std::make_shared<int>(0);
        for (const auto& [entry, url] : wanted) {
            // Each game's files, one after the other, then the game's install.
            auto files = std::make_shared<QHash<QString, QByteArray>>();
            auto failed = std::make_shared<QString>();
            QList<Scripts::FileEntry> wants{entry.script};
            wants += entry.data;
            if (entry.names) {
                wants.append(*entry.names);
            }
            for (const Scripts::FileEntry& file : wants) {
                const bool optional = entry.names && file.file == entry.names->file;
                queue.push_back({url.resolved(QUrl(file.file)), [files, failed, file, optional](const std::optional<QByteArray>& bytes, const QString& error) {
                                     if (bytes) {
                                         files->insert(file.file, *bytes);
                                     } else if (!optional && failed->isEmpty()) {
                                         *failed = error;
                                     }
                                 }});
            }
            queue.push_back({{}, [this, entry, files, failed, installed](const std::optional<QByteArray>&, const QString&) {
                                 QString error = *failed;
                                 if (error.isEmpty()) {
                                     Scripts::Folder folder(ReaderUi::ReaderBridge::UserProfileDirectory());
                                     if (folder.Install(entry, *files, &error)) {
                                         ++*installed;
                                         error.clear();
                                     }
                                 }
                                 if (!error.isEmpty()) {
                                     problems.append(QStringLiteral("%1 (%2): %3").arg(entry.title, entry.id, error));
                                 }
                                 Step();
                             }});
        }
        Finally([this, installed] {
            ReaderUi::Games::Forget();
            QStringList parts{*installed == 1 ? QStringLiteral("Installed 1 script") : QStringLiteral("Installed %1 scripts").arg(*installed)};
            if (!problems.isEmpty()) {
                parts.append(problems.size() == 1 ? QStringLiteral("1 error") : QStringLiteral("%1 errors").arg(problems.size()));
            }
            if (cancelled) {
                parts.append(QStringLiteral("cancelled"));
            }
            last = parts.join(QStringLiteral(" · "));
            if (const QStringList found = std::exchange(found_installing, {}); !found.isEmpty() && problems.isEmpty() && !cancelled) {
                // Record auto-installed script IDs so manually removed scripts are not reinstalled.
                QSettings settings;
                QStringList record = settings.value(QStringLiteral("scripts/installed_by_themselves")).toStringList();
                record += found;
                record.removeDuplicates();
                settings.setValue(QStringLiteral("scripts/installed_by_themselves"), record);
            }
            if (*installed > 0 && scripts_changed) {
                scripts_changed();
            }
        });
        Next();
    }

    bool InstallFound(const QStringList& ids) override {
        QSettings settings;
        const QStringList before = settings.value(QStringLiteral("scripts/installed_by_themselves")).toStringList();
        QStringList fresh;
        for (const QString& id : ids) {
            if (!before.contains(id, Qt::CaseInsensitive) && !found_tried.contains(id.toUpper())) {
                fresh.append(id);
            }
        }
        if (fresh.isEmpty()) {
            return false;
        }
        // Skip fetching indexes if the same set of unscripted games was already checked within
        // the past 7 days.
        QStringList sorted = fresh;
        sorted.sort(Qt::CaseInsensitive);
        const QString key = sorted.join(QLatin1Char('|')).toUpper();
        const QDateTime looked = settings.value(QStringLiteral("scripts/found_looked_at")).toDateTime();
        if (!found_asked && settings.value(QStringLiteral("scripts/found_looked_for")).toString() == key && looked.isValid() &&
            looked.daysTo(QDateTime::currentDateTime()) < 7) {
            return false;
        }
        if (work.busy) {
            found_waiting = fresh; // run after the current operation finishes
            return true;
        }
        if (!fetched) {
            found_waiting = fresh;
            found_asked = true;
            FetchLists();
            return true;
        }
        found_asked = false;
        for (const QString& id : std::as_const(fresh)) {
            found_tried.insert(id.toUpper());
        }
        const bool lists_whole = problems.isEmpty();
        QStringList wanted;
        for (const ScriptGame& game : Games()) {
            if (game.script == ScriptGame::Script::NotInstalled && fresh.contains(game.id, Qt::CaseInsensitive)) {
                wanted.append(game.id);
            }
        }
        if (lists_whole) {
            settings.setValue(QStringLiteral("scripts/found_looked_for"), key);
            settings.setValue(QStringLiteral("scripts/found_looked_at"), QDateTime::currentDateTime());
        }
        if (wanted.isEmpty()) {
            if (lists_whole) {
                Say(fresh.size() == 1 ? QStringLiteral("No game script yet for 1 game found. Add game can read it by OCR.")
                                      : QStringLiteral("No game script yet for %1 games found. Add game can read them by OCR.").arg(fresh.size()));
            }
            return false;
        }
        found_installing = wanted;
        Install(wanted);
        return true;
    }

    void InstallNames(const QStringList& ids) override {
        if (Refused()) {
            return;
        }
        const AnyGameId any;
        problems.clear();
        last.clear();
        Scripts::Folder folder(ReaderUi::ReaderBridge::UserProfileDirectory());
        const QList<ReaderApp::Names::Pack> existing_packs = Packs();
        QStringList wanted;
        QSet<QString> queued_files;
        for (const QString& id : ids) {
            wanted.append(id);
            // Fetched first where only the list has them.
            if (const auto found = EntryOf(id); found && found->first.names && folder.NeedsNames(found->first) &&
                !ReaderApp::Names::For(id.toUpper(), existing_packs) && !queued_files.contains(found->first.names->file)) {
                queued_files.insert(found->first.names->file);
                const Scripts::Entry entry = found->first;
                queue.push_back({found->second.resolved(QUrl(entry.names->file)), [this, entry](const std::optional<QByteArray>& bytes, const QString& error) {
                                     QString why = error;
                                     Scripts::Folder here(ReaderUi::ReaderBridge::UserProfileDirectory());
                                     if (!bytes || !here.InstallNames(entry, *bytes, &why)) {
                                         problems.append(QStringLiteral("Names for %1: %2").arg(entry.title, why));
                                     }
                                 }});
            }
        }
        Begin(QStringLiteral("Installing names"), static_cast<int>(wanted.size()));
        const QString user_dir = ReaderUi::ReaderBridge::UserProfileDirectory();
        const QString bundled_dir = QString::fromLatin1(ReaderApp::Names::BundledFolder);
        // After any downloads finish, import the names packs off the UI thread so large sets don't freeze the window.
        names_pending = [this, wanted, user_dir, bundled_dir] {
            pool.start([this, wanted, user_dir, bundled_dir] {
                const QList<ReaderApp::Names::Pack> packs = ReaderApp::Names::Find({user_dir, bundled_dir});
                QSet<QString> done;
                QStringList errors;
                int put = 0;
                auto& database = ReaderUi::ReaderSession::Instance().Dictionaries();
                for (const QString& id : wanted) {
                    if (cancelled.load()) {
                        break;
                    }
                    const auto pack = ReaderApp::Names::For(id.toUpper(), packs);
                    if (!pack || done.contains(pack->path)) {
                        continue;
                    }
                    done.insert(pack->path);
                    QString error;
                    try {
                        put += ReaderApp::Names::Ensure(database, *pack, &error) ? 1 : 0;
                    } catch (const std::exception& failure) {
                        error = QString::fromUtf8(failure.what());
                    }
                    if (!error.isEmpty()) {
                        errors.append(QStringLiteral("%1: %2").arg(pack->dictionary, error));
                    }
                    const int count = static_cast<int>(done.size());
                    QMetaObject::invokeMethod(&context, [this, count] {
                        work.done = count;
                        Changed();
                    }, Qt::QueuedConnection);
                }
                if (put > 0) {
                    try {
                        database.Compact();
                    } catch (const std::exception& failure) {
                        LOG_WARNING(Frontend, "[Reader] Dictionary compact after names import failed: {}", failure.what());
                    }
                }
                QMetaObject::invokeMethod(&context, [this, put, errors] {
                    problems += errors;
                    QStringList parts{put == 1 ? QStringLiteral("1 names dictionary installed")
                                               : QStringLiteral("%1 names dictionaries installed").arg(put)};
                    if (!problems.isEmpty()) {
                        parts.append(problems.size() == 1 ? QStringLiteral("1 error") : QStringLiteral("%1 errors").arg(problems.size()));
                    }
                    if (cancelled.load()) {
                        parts.append(QStringLiteral("cancelled"));
                    }
                    last = parts.join(QStringLiteral(" · "));
                    names_installed.reset();
                    if (put > 0 && dictionaries_changed) {
                        dictionaries_changed();
                    }
                    Finish();
                }, Qt::QueuedConnection);
            });
        };
        Next();
    }

    void Remove(const QStringList& ids) override {
        if (Refused()) {
            return;
        }
        const AnyGameId any;
        Scripts::Folder folder(ReaderUi::ReaderBridge::UserProfileDirectory());
        int removed = 0;
        for (const QString& id : ids) {
            removed += folder.Remove(id) ? 1 : 0;
        }
        ReaderUi::Games::Forget();
        last = removed == 1 ? QStringLiteral("Removed 1 script") : QStringLiteral("Removed %1 scripts").arg(removed);
        problems.clear();
        stale = true;
        if (removed > 0 && scripts_changed) {
            scripts_changed();
        }
        Say(last);
        Changed();
    }

    void InstallFiles(const QStringList& paths) override {
        if (paths.isEmpty() || Refused()) {
            return;
        }
        const AnyGameId any;
        Scripts::Folder folder(ReaderUi::ReaderBridge::UserProfileDirectory());
        QString error;
        const QStringList ids = folder.InstallFiles(paths, &error);
        ReaderUi::Games::Forget();
        problems = error.isEmpty() ? QStringList() : QStringList{error};
        last = ids.size() == 1 ? QStringLiteral("Installed 1 custom script") : QStringLiteral("Installed %1 custom scripts").arg(ids.size());
        if (!problems.isEmpty()) {
            last += QStringLiteral(" · some files couldn't be installed");
        }
        stale = true;
        if (!ids.isEmpty() && scripts_changed) {
            scripts_changed();
        }
        Say(last);
        Changed();
    }

    void Cancel() override {
        cancelled = true;
        names_pending = nullptr;
        queue.clear();
        if (reply) {
            reply->abort();
        }
    }

private:
    using Got = std::function<void(const std::optional<QByteArray>&, const QString&)>;
    struct Job {
        QUrl url; ///< Empty: no file, the step alone
        Got then;
    };
    struct List {
        Scripts::Index index;
        QUrl url;
    };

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
        Say(QStringLiteral("Wait for the current operation to finish, or cancel it first"));
        return true;
    }

    QString NameOf(const QString& key) const {
        for (const ListConsole& console : ListConsoles) {
            if (key == QLatin1String(console.key)) {
                return QString::fromLatin1(console.name);
            }
        }
        return key;
    }

    /// Where a console's list is kept as it was last fetched.
    static QString KeptList(const QString& key) {
        return SharedFolder() + QStringLiteral("/program/script-lists/%1.json").arg(key);
    }

    static void KeepList(const QString& key, const QByteArray& bytes) {
        const QString path = KeptList(key);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            LOG_WARNING(Frontend, "[Reader] Game scripts: couldn't keep {}", path.toStdString());
        }
    }

    void Begin(const QString& doing, int total) {
        cancelled = false;
        names_pending = nullptr;
        work = {true, doing, 0, total};
        finally = nullptr;
        Changed();
    }

    void Step() {
        ++work.done;
        Changed();
    }

    void Finally(std::function<void()> then) {
        finally = std::move(then);
    }

    void Finish() {
        work = {};
        stale = true;
        if (const auto then = std::exchange(finally, nullptr)) {
            then();
        }
        // What went wrong, in the log too, whole: the page shows it, but not once it is put away.
        for (const QString& problem : problems) {
            LOG_WARNING(Frontend, "[Reader] Game scripts: {}", problem.toStdString());
        }
        if (!last.isEmpty()) {
            Say(last);
        }
        Changed();
        if (std::exchange(engines_due, false)) {
            // The lists are here: their engine scripts first, so that a game found without a
            // script of its own is read by its engine's.
            QTimer::singleShot(0, &context, [this] {
                if (!work.busy && !InstallEngines()) {
                    RefreshNames();
                }
            });
        }
        if (std::exchange(names_due, false)) {
            QTimer::singleShot(0, &context, [this] {
                if (!work.busy) {
                    RefreshNames();
                }
            });
        }
        if (!found_waiting.isEmpty()) {
            // The games found in the folders, now that the lists are here or the work has ended.
            QTimer::singleShot(0, &context, [this] {
                if (const QStringList ids = std::exchange(found_waiting, {}); !ids.isEmpty()) {
                    InstallFound(ids);
                }
            });
        }
    }

    /// The next job: its file fetched (in the background), then what it does with it.
    void Next() {
        const AnyGameId any;
        while (!queue.empty()) {
            Job job = std::move(queue.front());
            queue.pop_front();
            if (job.url.isEmpty()) {
                not_there = false;
                job.then(std::nullopt, {});
                continue;
            }
            if (job.url.isLocalFile()) {
                const auto bytes = ReadFile(job.url.toLocalFile());
                not_there = !bytes && !QFileInfo::exists(job.url.toLocalFile());
                job.then(bytes, bytes ? QString() : QStringLiteral("Couldn't read %1").arg(job.url.toLocalFile()));
                continue;
            }
            QNetworkRequest request(job.url);
            request.setTransferTimeout(30000);
            request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
            reply = net->get(request);
            QObject::connect(reply, &QNetworkReply::finished, &context, [this, then = std::move(job.then)] {
                QNetworkReply* done = reply;
                reply = nullptr;
                if (done == nullptr) {
                    return;
                }
                const AnyGameId any;
                not_there = done->error() == QNetworkReply::ContentNotFoundError;
                if (done->error() == QNetworkReply::NoError) {
                    then(done->readAll(), {});
                } else if (!cancelled.load()) {
                    // Qt gives up a transfer that takes too long as if it had been cancelled.
                    then(std::nullopt, QStringLiteral("Couldn't fetch %1 (%2)")
                                           .arg(done->url().fileName(), done->error() == QNetworkReply::OperationCanceledError
                                                                            ? QStringLiteral("timed out")
                                                                            : done->errorString()));
                }
                done->deleteLater();
                Next();
            });
            return;
        }
        if (const auto run = std::exchange(names_pending, nullptr)) {
            if (!cancelled.load()) {
                run();
                return;
            }
        }
        Finish();
    }

    /// Fetches and installs the lists' engine scripts this program has not got as the lists
    /// have them. One the user wrote or changed is left alone, as is one that needs a newer
    /// program. Says nothing unless something goes wrong. Whether work was started.
    bool InstallEngines() {
        Scripts::Folder folder(ReaderUi::ReaderBridge::UserProfileDirectory());
        QList<std::pair<Scripts::Entry, QUrl>> wanted;
        for (auto list = lists.cbegin(); list != lists.cend(); ++list) {
            for (const Scripts::Entry& entry : list->index.engines) {
                const auto bundled = ReadFile(Bundled + u'/' + entry.script.file);
                const Scripts::State state = Scripts::StateOf(entry, folder.Script(entry.id), bundled, folder.Recorded(entry.id));
                if (state == Scripts::State::NotInstalled || state == Scripts::State::Update) {
                    wanted.append({entry, list->url});
                }
            }
        }
        if (wanted.isEmpty()) {
            return false;
        }
        Begin(QStringLiteral("Installing engine scripts"), static_cast<int>(wanted.size()));
        auto installed = std::make_shared<int>(0);
        for (const auto& [entry, url] : wanted) {
            auto bytes_got = std::make_shared<std::optional<QByteArray>>();
            auto failed = std::make_shared<QString>();
            queue.push_back({url.resolved(QUrl(entry.script.file)), [bytes_got, failed](const std::optional<QByteArray>& bytes, const QString& error) {
                                 *bytes_got = bytes;
                                 *failed = error;
                             }});
            queue.push_back({{}, [this, entry, bytes_got, failed, installed](const std::optional<QByteArray>&, const QString&) {
                                 QString error = *failed;
                                 if (*bytes_got) {
                                     Scripts::Folder folder(ReaderUi::ReaderBridge::UserProfileDirectory());
                                     if (folder.Install(entry, {{entry.script.file, **bytes_got}}, &error)) {
                                         ++*installed;
                                         error.clear();
                                     }
                                 }
                                 if (!error.isEmpty()) {
                                     problems.append(QStringLiteral("Engine script %1: %2").arg(entry.title, error));
                                 }
                                 Step();
                             }});
        }
        Finally([this, installed] {
            ReaderUi::Games::Forget();
            if (*installed > 0 && scripts_changed) {
                scripts_changed();
            }
            names_due = !cancelled;
        });
        Next();
        return true;
    }

    /// Fetches the names dictionaries of the scripts installed from the lists that are missing or
    /// not as the lists have them now. A game's start puts a newer one into the dictionaries. A
    /// failure is logged and tried again with the next lists.
    void RefreshNames() {
        if (!problems.isEmpty()) {
            return; // a list could not be fetched: most likely nothing can
        }
        const AnyGameId any;
        Scripts::Folder folder(ReaderUi::ReaderBridge::UserProfileDirectory());
        QList<std::pair<Scripts::Entry, QUrl>> wanted;
        QSet<QString> files;
        for (auto list = lists.cbegin(); list != lists.cend(); ++list) {
            for (const Scripts::Entry& entry : list->index.entries) {
                if (entry.names && !files.contains(entry.names->file) && !folder.Recorded(entry.id).isEmpty() && folder.NeedsNames(entry)) {
                    files.insert(entry.names->file);
                    wanted.append({entry, list->url});
                }
            }
        }
        if (wanted.isEmpty()) {
            return;
        }
        Begin(QStringLiteral("Updating names"), static_cast<int>(wanted.size()));
        for (const auto& [entry, url] : wanted) {
            queue.push_back({url.resolved(QUrl(entry.names->file)), [this, entry](const std::optional<QByteArray>& bytes, const QString& error) {
                                 QString why = error;
                                 Scripts::Folder here(ReaderUi::ReaderBridge::UserProfileDirectory());
                                 if (!bytes || !here.InstallNames(entry, *bytes, &why)) {
                                     LOG_WARNING(Frontend, "[Reader] Names of {}: {}", entry.id.toStdString(), why.toStdString());
                                 }
                                 Step();
                             }});
        }
        Next();
    }

    std::optional<std::pair<Scripts::Entry, QUrl>> EntryOf(const QString& id) const {
        for (auto list = lists.cbegin(); list != lists.cend(); ++list) {
            for (const Scripts::Entry& entry : list->index.entries) {
                if (entry.id.compare(id, Qt::CaseInsensitive) == 0) {
                    return std::make_pair(entry, list->url);
                }
            }
        }
        return std::nullopt;
    }

    static QList<ReaderApp::Names::Pack> Packs() {
        return ReaderApp::Names::Find({ReaderUi::ReaderBridge::UserProfileDirectory(), QString::fromLatin1(ReaderApp::Names::BundledFolder)});
    }

    /// The names dictionaries in the dictionaries now, by the games they are for.
    QSet<QString> NamesInstalled() {
        if (!names_installed) {
            QSet<QString> ids;
            try {
                for (const ReaderApp::DictionaryInfo& info : ReaderUi::ReaderSession::Instance().Dictionaries().Dictionaries()) {
                    for (const QString& id : info.scope) {
                        ids.insert(id.toUpper());
                    }
                }
            } catch (const std::exception&) {
            }
            names_installed = ids;
        }
        return *names_installed;
    }

    void Build() {
        const AnyGameId any;
        stale = false;
        names_installed.reset();
        Scripts::Folder folder(ReaderUi::ReaderBridge::UserProfileDirectory());
        const QList<ReaderApp::Names::Pack> packs = Packs();
        const QSet<QString> names_in = NamesInstalled();
        QHash<QString, ScriptGame> by_id;
        const auto names_of = [&](const QString& id, bool listed) {
            if (names_in.contains(id.toUpper())) {
                return ScriptGame::Names::Installed;
            }
            if (ReaderApp::Names::For(id.toUpper(), packs)) {
                return ScriptGame::Names::Ready;
            }
            return listed ? ScriptGame::Names::Available : ScriptGame::Names::None;
        };
        // Games from published console indexes.
        for (auto list = lists.cbegin(); list != lists.cend(); ++list) {
            for (const Scripts::Entry& entry : list->index.entries) {
                ScriptGame game;
                game.id = entry.id;
                game.title = entry.title;
                game.console = list.key();
                game.in_list = true;
                game.reads = entry.reads;
                const auto user = folder.Script(entry.id);
                const auto bundled = Scripts::BundledScript(entry, Bundled);
                switch (Scripts::StateOf(entry, user, bundled, folder.Recorded(entry.id))) {
                case Scripts::State::NotInstalled: game.script = ScriptGame::Script::NotInstalled; break;
                case Scripts::State::Installed: game.script = user ? ScriptGame::Script::Installed : ScriptGame::Script::BuiltIn; break;
                case Scripts::State::Update: game.script = ScriptGame::Script::Update; break;
                case Scripts::State::Own: game.script = ScriptGame::Script::Own; break;
                case Scripts::State::TooNew: game.script = ScriptGame::Script::TooNew; break;
                }
                game.names = names_of(entry.id, entry.names.has_value());
                by_id.insert(entry.id.toUpper(), game);
            }
        }
        // Local and built-in scripts not present in any published index.
        const auto take = [&](const QString& where, bool own) {
            for (const QString& name : QDir(where).entryList({QStringLiteral("*.lua")}, QDir::Files)) {
                const auto id = ReaderApp::Catalog::TitleIdOf(name);
                if (!id || by_id.contains(id->toUpper())) {
                    continue;
                }
                const auto head = ReadFile(where + u'/' + name);
                const ReaderApp::ProfileInfo info = ReaderApp::Catalog::Describe(*id, head ? QString::fromUtf8(head->left(4096)) : QString(), own);
                ScriptGame game;
                game.id = *id;
                game.title = info.title;
                game.console = info.console.isEmpty() ? ConsoleOfId(*id) : info.console;
                game.reads = info.reads;
                game.script = own ? ScriptGame::Script::Own : ScriptGame::Script::BuiltIn;
                game.names = names_of(*id, false);
                by_id.insert(id->toUpper(), game);
            }
        };
        take(ReaderUi::ReaderBridge::UserProfileDirectory(), true);
        take(Bundled, false);
        // Games from the local library, with or without scripts.
        if (library) {
            for (const ScriptLibraryGame& own : library()) {
                const QString key = own.id.toUpper();
                if (own.id.isEmpty()) {
                    continue;
                }
                auto found = by_id.find(key);
                if (found == by_id.end()) {
                    ScriptGame game;
                    game.id = own.id;
                    game.title = own.title;
                    game.console = own.console.isEmpty() ? ConsoleOfId(own.id) : own.console;
                    game.names = names_of(own.id, false);
                    found = by_id.insert(key, game);
                }
                found->in_library = true;
                if (found->console.isEmpty()) {
                    found->console = own.console;
                }
            }
        }
        // By console in the page's order, then by title.
        QHash<QString, int> order;
        for (int i = 0; i < static_cast<int>(std::size(ListConsoles)); ++i) {
            order.insert(QString::fromLatin1(ListConsoles[i].key), i);
        }
        games = by_id.values();
        std::sort(games.begin(), games.end(), [&order](const ScriptGame& a, const ScriptGame& b) {
            const int ca = order.value(a.console, 99), cb = order.value(b.console, 99);
            if (ca != cb) {
                return ca < cb;
            }
            return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
        });
    }

    QObject context;
    QThreadPool pool;
    std::atomic<bool> cancelled{false};
    QNetworkAccessManager* net;
    QPointer<QNetworkReply> reply;
    /// The last file asked for is not there (HTTP 404, or no such local file): read by a job's `then`.
    bool not_there{};
    std::deque<Job> queue;
    std::function<void()> names_pending;
    std::function<void()> finally;
    /// InstallFound: the games it waits to look for (the lists are being fetched, or other work
    /// is going on), those looked for in this run, and those whose scripts are being installed.
    QStringList found_waiting;
    QSet<QString> found_tried;
    QStringList found_installing;
    bool found_asked{};
    QHash<QString, List> lists;
    /// The lists of an earlier run, read when they are first asked for (Published).
    QHash<QString, Scripts::Index> kept;
    QSet<QString> kept_read;
    bool quiet{};          ///< The lists are fetched by RefreshPublished
    QDateTime quiet_tried; ///< When it last tried
    QList<ScriptGame> games;
    std::optional<QSet<QString>> names_installed;
    ScriptWork work;
    QStringList problems;
    QString last;
    bool stale{true};
    bool fetched{};
    bool engines_due{}; ///< The lists were fetched and their engine scripts not yet looked at
    bool names_due{};   ///< The engine scripts of the fetched lists are in, and their names dictionaries not yet looked at
};

} // namespace

std::unique_ptr<ScriptShelf> MakeReaderScriptShelf() {
    return std::make_unique<ReaderScriptShelf>();
}

} // namespace Home
