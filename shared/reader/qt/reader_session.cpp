// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <exception>
#include <iterator>
#include <mutex>
#include <map>
#include <fstream>
#include <filesystem>
#include <string>
#include <utility>
#include <QBuffer>
#include <QImage>
#include <QSysInfo>
#include "reader/desktop/glossary.h"
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariant>
#include <format>
#include "reader/qt/host.h"
#include "reader/core/audio_tap.h"
#include "reader/core/engine.h"
#include "reader/core/input_filter.h"
#include "reader/qt/reader_media.h"
#include "reader/qt/reader_crt_page.h"
#include "reader/qt/reader_link.h"
#include "backlog/choice_map.h"
#include "reader/desktop/names.h"
#include "reader/qt/reader_session.h"

namespace ReaderUi {

using ReaderApp::PresentedLine;
using ReaderApp::ReadingCounters;
using ReaderApp::ScreenLayout;
using ReaderApp::TextLine;

namespace {

constexpr qint64 DuplicateWindowMs = 1500;
constexpr int HeartbeatMs = 1000;
constexpr qint64 FlushIntervalMs = 15000;
constexpr int RecentLimit = 300;

qint64 Now() {
    return QDateTime::currentMSecsSinceEpoch();
}

TextLine FromEvent(const Reader::TextEvent& event) {
    TextLine line;
    line.sequence = static_cast<qint64>(event.sequence);
    line.frame = static_cast<qint64>(event.frame);
    line.audio_position = static_cast<qint64>(event.audio_position);
    line.channel = event.channel.empty() ? ReaderApp::ChannelDialogue()
                                         : QString::fromStdString(event.channel);
    line.speaker = QString::fromStdString(event.speaker);
    line.text = QString::fromStdString(event.text);
    for (const Reader::TextEvent::Ruby& ruby : event.ruby) {
        line.ruby.append(ReaderApp::RubySpan{static_cast<int>(ruby.start),
                                             static_cast<int>(ruby.length),
                                             QString::fromStdString(ruby.reading)});
    }
    line.source_id = QString::fromStdString(event.source_id);
    if (!event.meta_json.empty()) {
        const QJsonObject meta =
            QJsonDocument::fromJson(QByteArray::fromStdString(event.meta_json)).object();
        for (auto it = meta.constBegin(); it != meta.constEnd(); ++it) {
            line.meta.insert(it.key(), it.value().toVariant().toString());
        }
    }
    line.window = QString::fromStdString(event.window);
    line.answered = event.answered;
    line.states_loaded = static_cast<qint64>(event.states_loaded);
    return line;
}

std::optional<QRectF> FromRect(const std::optional<Reader::ScreenRect>& rect) {
    if (!rect || rect->width < 0 || rect->height < 0) {
        return std::nullopt;
    }
    return QRectF(rect->x, rect->y, rect->width, rect->height);
}

ScreenLayout FromLayout(const Reader::TextLayout& layout) {
    ScreenLayout out;
    out.window = QString::fromStdString(layout.window);
    out.sequence = static_cast<qint64>(layout.sequence);
    out.closed = layout.closed;
    if (layout.closed) {
        return out;
    }
    // The screen the text is on, where the console has two (console.h): its rectangles are in
    // that screen's units.
    out.screen = ScreenLayout::LowerWidth() > 0 && layout.screen == 1 ? 1 : 0;
    out.space_width = layout.space_width >= 1.0f ? layout.space_width
                      : out.screen == 1          ? ScreenLayout::LowerWidth()
                                                 : ScreenLayout::DefaultWidth();
    out.space_height =
        layout.space_height >= 1.0f ? layout.space_height : ScreenLayout::DefaultHeight();
    out.box = FromRect(layout.box);
    out.cells.reserve(static_cast<qsizetype>(layout.glyphs.size()));
    for (const auto& glyph : layout.glyphs) {
        out.cells.append(FromRect(glyph));
    }
    return out;
}

std::optional<QByteArray> ReadFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    return file.readAll();
}

const QString BundledProfiles = QStringLiteral(":/reader/profiles/");

// The same files for the emulator's own threads, which may not touch Qt (ReaderUi::PostToGui
// says why): the bundled ones are read once on the main thread, the user's folder is read
// with the standard library.
std::mutex g_plain_mutex;
std::map<std::string, std::string> g_plain_bundled;
std::filesystem::path g_plain_user_directory;
std::atomic<int> g_script_api{1};
std::atomic<bool> g_reading{true};

/// A profile or one of its data files by name, the user's own before the bundled one.
std::optional<std::string> PlainSource(const std::string& name) {
    if (name.empty() || name.find("..") != std::string::npos ||
        name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
        return std::nullopt;
    }
    std::filesystem::path directory;
    {
        std::scoped_lock lock{g_plain_mutex};
        directory = g_plain_user_directory;
    }
    if (!directory.empty()) {
        std::ifstream file{directory / name, std::ios::binary};
        if (file) {
            return std::string{std::istreambuf_iterator<char>{file},
                               std::istreambuf_iterator<char>{}};
        }
    }
    std::scoped_lock lock{g_plain_mutex};
    const auto found = g_plain_bundled.find(name);
    return found == g_plain_bundled.end() ? std::nullopt
                                          : std::optional<std::string>{found->second};
}

/// Where scripts are kept, in order of precedence, for Reader::ChooseScript: the user's folder,
/// then the ones packed with the program.
std::vector<Reader::ScriptPlace> PlainPlaces() {
    std::filesystem::path directory;
    {
        std::scoped_lock lock{g_plain_mutex};
        directory = g_plain_user_directory;
    }
    Reader::ScriptPlace user;
    user.read = [directory](const std::string& name) -> std::optional<std::string> {
        if (directory.empty() || name.empty() || name.find("..") != std::string::npos ||
            name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
            return std::nullopt;
        }
        std::ifstream file{directory / name, std::ios::binary};
        if (!file) {
            return std::nullopt;
        }
        return std::string{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    };
    user.names = [directory] {
        std::vector<std::string> names;
        std::error_code error;
        if (!directory.empty()) {
            for (const auto& entry : std::filesystem::directory_iterator{directory, error}) {
                const std::u8string name = entry.path().filename().u8string();
                names.emplace_back(reinterpret_cast<const char*>(name.data()), name.size());
            }
        }
        return names;
    };
    Reader::ScriptPlace bundled;
    bundled.read = [](const std::string& name) -> std::optional<std::string> {
        std::scoped_lock lock{g_plain_mutex};
        const auto found = g_plain_bundled.find(name);
        return found == g_plain_bundled.end() ? std::nullopt : std::optional<std::string>{found->second};
    };
    bundled.names = [] {
        std::scoped_lock lock{g_plain_mutex};
        std::vector<std::string> names;
        for (const auto& [name, source] : g_plain_bundled) {
            names.push_back(name);
        }
        return names;
    };
    return {std::move(user), std::move(bundled)};
}

/// The running game's script: its own, or its engine's (Reader::ChooseScript).
std::optional<Reader::ScriptChoice> ChosenScript(const std::string& game_id) {
    if (!g_reading.load()) {
        return std::nullopt;
    }
    return Reader::ChooseScript(game_id, Reader::Engine::Instance().ModuleNames(), PlainPlaces(), g_script_api.load());
}

/// Asks for the running game's profile and loads it. Never from one of the game's own
/// threads: the main thread before the game runs, or where frames are counted.
void LoadProfileFromFrontend() {
    auto& engine = Reader::Engine::Instance();
    const std::string title = engine.GameId();
    if (title.empty()) {
        return;
    }
    // On the loader's thread or the CPU's: nothing of Qt here.
    const auto choice = ChosenScript(title);
    auto& session = ReaderSession::Instance();
    if (!choice) {
        engine.UnloadProfile();
        session.PostProfileStatus(title, false, 0, {});
        return;
    }
    if (engine.LoadProfile(*choice)) {
        session.PostProfileStatus(title, true, static_cast<int>(engine.HookCount()), {});
    } else {
        session.PostProfileStatus(title, false, 0, engine.LastError());
    }
}

} // namespace

// ---- The bridge ----

QString ReaderBridge::UserProfileDirectory() {
    return ReaderSession::DataDirectory() + QStringLiteral("/profiles");
}

std::optional<QByteArray> ReaderBridge::ProfileSource(const QString& title_id) {
    const QString name = title_id + QStringLiteral(".lua");
    if (auto user = ReadFile(UserProfileDirectory() + u'/' + name)) {
        return user;
    }
    return ReadFile(BundledProfiles + name);
}

void ReaderBridge::SetScriptApi(int script_api) {
    g_script_api.store(script_api > 0 ? script_api : 1);
}

void ReaderBridge::SetReading(bool on) {
    g_reading.store(on);
}

std::optional<std::pair<QString, int>> ReaderBridge::PassedOver(const QString& title_id) {
    if (!g_reading.load()) {
        return std::nullopt;
    }
    PrepareFiles();
    std::optional<Reader::ScriptPassedOver> passed;
    (void)Reader::ChooseScript(title_id.toStdString(), {}, PlainPlaces(), g_script_api.load(), &passed);
    if (!passed) {
        return std::nullopt;
    }
    return std::pair{QString::fromStdString(passed->name), passed->script_api};
}

bool ReaderBridge::HasUserProfile(const QString& title_id) {
    return QFile::exists(UserProfileDirectory() + u'/' + title_id + QStringLiteral(".lua"));
}

bool ReaderBridge::HasBundledProfile(const QString& title_id) {
    return QFile::exists(BundledProfiles + title_id + QStringLiteral(".lua"));
}

void ReaderBridge::PrepareFiles() {
    std::map<std::string, std::string> bundled;
    const QDir directory{BundledProfiles};
    for (const QString& name : directory.entryList(QDir::Files)) {
        if (const auto content = ReadFile(BundledProfiles + name)) {
            bundled[name.toStdString()] = content->toStdString();
        }
    }
    const QByteArray user_utf8 = UserProfileDirectory().toUtf8();
    const std::u8string user{reinterpret_cast<const char8_t*>(user_utf8.constData()),
                             static_cast<std::size_t>(user_utf8.size())};
    std::scoped_lock lock{g_plain_mutex};
    g_plain_bundled = std::move(bundled);
    g_plain_user_directory = std::filesystem::path{user};
}

void ReaderBridge::OnGameLoading() {
    auto& engine = Reader::Engine::Instance();
    // The session exists before the first game is loaded (the reader's controller makes it on
    // the main thread), so the callbacks only ever post to it.
    // All of these are called on the emulator's threads: plain data only, handed to the main
    // thread (ReaderUi::PostToGui), where it becomes the app's own.
    engine.SetEventCallback([](const Reader::TextEvent& event) {
        ReaderUi::PostToGui([event] { CoreSource::Instance().Hand(FromEvent(event)); });
    });
    engine.SetLayoutCallback([](const Reader::TextLayout& layout) {
        ReaderUi::PostToGui(
            [layout] { ReaderSession::Instance().PostLayout(FromLayout(layout)); });
    });
    engine.SetLogCallback([](Reader::LogLevel level, const std::string& message) {
        switch (level) {
        case Reader::LogLevel::Info:
            LOG_INFO(Frontend, "[Reader] {}", message);
            break;
        case Reader::LogLevel::Warning:
            LOG_WARNING(Frontend, "[Reader] {}", message);
            break;
        case Reader::LogLevel::Error:
            LOG_ERROR(Frontend, "[Reader] {}", message);
            break;
        }
        ReaderUi::PostToGui([level, message] {
            ReaderSession::Instance().PostLog(static_cast<int>(level),
                                              QString::fromStdString(message));
        });
    });
    engine.SetDataProvider([](const std::string& name) -> std::optional<std::string> {
        return PlainSource(Reader::Engine::Instance().GameId() + "." + name);
    });
    // Asked by the loader: a game whose profile hooks its code runs on the recompiler. On a
    // PC every game does anyway; the answer matters where code can run natively.
    engine.SetHookPredicate([](const std::string& game_id) {
        const auto choice = ChosenScript(game_id);
        return choice && choice->WantsHooks();
    });
}

void ReaderBridge::OnGameStarted() {
    LoadProfileFromFrontend();
}

void ReaderBridge::OnGameStopped() {
    // The engine goes on reporting to the app: the next game is loaded by the emulator's own
    // screens, without this layer being told beforehand.
    Reader::InputFilter::Instance().SetHandlers(nullptr, nullptr);
    Reader::InputFilter::Instance().SetPauseButton(-1, nullptr);
    Reader::InputFilter::Instance().HoldSticks(false);
}

void ReaderBridge::ReloadProfile() {
    // Profiles are swapped where frames are counted: between frames.
    Reader::Engine::Instance().Post([] { LoadProfileFromFrontend(); });
}

std::pair<std::string, std::string> ReaderBridge::ScriptFiles() {
    const std::string game = Reader::Engine::Instance().GameId();
    const auto choice = game.empty() ? std::nullopt : ChosenScript(game);
    if (!choice) {
        return {};
    }
    return {choice->name, choice->game_name};
}

// ---- The sources ----

CoreSource& CoreSource::Instance() {
    static CoreSource* instance = [] {
        auto* source = new CoreSource(nullptr);
        source->setParent(QCoreApplication::instance());
        return source;
    }();
    return *instance;
}

ReadingSource::About CoreSource::Describe() const {
    return {QStringLiteral("core"), QStringLiteral("Core"), true};
}

// ---- The session ----

ReaderSession& ReaderSession::Instance() {
    static ReaderSession* instance = [] {
        auto* session = new ReaderSession;
        // Ends with the application, before Qt itself is taken down.
        session->setParent(QCoreApplication::instance());
        return session;
    }();
    return *instance;
}

ReaderSession::ReaderSession() {
    worker_context = new QObject;
    worker_context->moveToThread(&worker_thread);
    worker_thread.setObjectName(QStringLiteral("ReaderWorker"));
    worker_thread.start();
    heartbeat.setInterval(HeartbeatMs);
    connect(&heartbeat, &QTimer::timeout, this, &ReaderSession::Heartbeat);
    Use(&CoreSource::Instance());
}

void ReaderSession::Use(ReadingSource* source) {
    if (source == nullptr || sources.contains(source)) {
        return;
    }
    sources.removeAll(nullptr);
    sources.append(source);
    connect(source, &ReadingSource::Line, this, [this, source](const TextLine& line) {
        // Only the running session's own source: what another sends meanwhile is not this title's.
        if (source == active_source) {
            PostLine(line);
        }
    });
}

ReadingSource::About ReaderSession::Source() const {
    return IsActive() && active_source ? active_source->Describe() : ReadingSource::About{};
}

void ReaderSession::TakeBack(const TextLine& line) {
    CountLine(-1, line.source_id, line.text, false);
    OnWorker([this, text = line.text] {
        try {
            if (!worker_title_id.isEmpty()) {
                database->RemoveUncounted(worker_title_id, text);
            }
        } catch (const ReaderApp::SqliteError& error) {
            LOG_ERROR(Frontend, "[Reader] Could not remove a half-written line: {}", error.what());
        }
    });
}

ReaderSession::~ReaderSession() {
    Stop();
    worker_thread.quit();
    worker_thread.wait();
    delete worker_context;
}

QString ReaderSession::DataDirectory() {
    return ReaderDirectory();
}

void ReaderSession::OpenData() {
    if (settings) {
        return;
    }
    const QString directory = DataDirectory();
    QDir().mkpath(directory);
    QDir().mkpath(ReaderBridge::UserProfileDirectory());
    // The reader settings and the dictionaries are shared by every reader app on this computer,
    // in Reader Home's folder; the statistics, the backlog and what is the app's own stay here.
    const QString home = HomeLink::Folder();
    QDir().mkpath(home);
    settings = std::make_unique<ReaderApp::ReaderSettings>(
        ReaderSettingsFile(), home + QStringLiteral("/reader.ini"));
    ReaderCrtPage::Load(*settings);
    database = std::make_unique<ReaderApp::ReaderDatabase>(
        directory + u'/' + QLatin1String(ReaderApp::ReaderDatabase::FileName));
    // The dictionaries: the dictionary engine's library, into which
    // the SQLite file's dictionaries are converted once, in the background, where it is built.
    dictionaries = std::make_unique<ReaderApp::DictionaryDatabase>(
        home + u'/' + QLatin1String(ReaderApp::DictionaryDatabase::FileName),
        home + QStringLiteral("/dictionaries"));
    // The dictionaries this app had before, once: the shared file takes those it has not.
    if (!settings->Value(ReaderApp::ReaderSettings::KeyDictionariesShared, false).toBool()) {
        try {
            dictionaries->TakeFrom(directory + u'/' + QLatin1String(ReaderApp::DictionaryDatabase::FileName));
            settings->SetValue(ReaderApp::ReaderSettings::KeyDictionariesShared, true);
        } catch (const std::exception& error) {
            ReaderUi::WriteLog(ReaderUi::HostLog::Warning,
                               std::string("[Reader] The app's dictionaries were not taken over: ") + error.what());
        }
    }
    lookup = std::make_unique<ReaderApp::DictionaryLookup>(*dictionaries);
}

ReaderApp::ReaderSettings& ReaderSession::Settings() {
    OpenData();
    return *settings;
}

ReaderApp::ReaderDatabase& ReaderSession::Database() {
    OpenData();
    return *database;
}

ReaderApp::DictionaryDatabase& ReaderSession::Dictionaries() {
    OpenData();
    return *dictionaries;
}

ReaderApp::DictionaryLookup& ReaderSession::Lookup() {
    OpenData();
    return *lookup;
}

void ReaderSession::OnWorker(std::function<void()> task) {
    QMetaObject::invokeMethod(worker_context, std::move(task), Qt::QueuedConnection);
}

void ReaderSession::OnWorkerAndWait(const std::function<void()>& task) {
    OpenData();
    if (QThread::currentThread() == &worker_thread) {
        task();
        return;
    }
    std::exception_ptr error;
    QMetaObject::invokeMethod(
        worker_context,
        [&task, &error] {
            try {
                task();
            } catch (...) {
                error = std::current_exception();
            }
        },
        Qt::BlockingQueuedConnection);
    if (error) {
        std::rethrow_exception(error);
    }
}

bool ReaderSession::SetLineCounted(qint64 id, bool counted) {
    bool changed = false;
    OnWorkerAndWait([this, id, counted, &changed] { changed = CountStored(id, counted); });
    if (changed) {
        emit ActivityChanged();
    }
    return changed;
}

void ReaderSession::SetLineCountedLater(qint64 id, bool counted, QObject* owner, std::function<void(std::optional<bool>)> then) {
    OpenData();
    OnWorker([this, id, counted, owner = QPointer<QObject>(owner), then = std::move(then)] {
        std::optional<bool> changed;
        try {
            changed = CountStored(id, counted);
        } catch (const std::exception& error) {
            qWarning("a line's count could not be changed: %s", error.what());
        } catch (...) {
            qWarning("a line's count could not be changed");
        }
        QMetaObject::invokeMethod(this, [this, changed, owner, then] {
            if (changed.value_or(false)) {
                emit ActivityChanged();
            }
            if (owner && then) {
                then(changed);
            }
        }, Qt::QueuedConnection);
    });
}

bool ReaderSession::CountStored(qint64 id, bool counted) {
    // What the tracker has not saved yet goes in first, or it would be added on top later.
    FlushTracker();
    const std::optional<ReaderApp::BacklogEntry> line = database->LineById(id);
    const bool changed = database->ToggleLineCounted(id, counted);
    if (changed && tracker) {
        // A line taken out can be counted again when the game shows it again.
        tracker->Reload(!counted && line ? QStringList{line->line.text} : QStringList{});
        PublishActivity();
    }
    return changed;
}

int ReaderSession::ClearDuplicateLines(const QString& game) {
    int removed = 0;
    OnWorkerAndWait([this, &game, &removed] {
        FlushTracker();
        removed = database->ClearDuplicateLines(game);
        if (removed > 0 && tracker) {
            tracker->Reload();
            PublishActivity();
        }
    });
    if (removed > 0) {
        emit ActivityChanged();
    }
    return removed;
}

void ReaderSession::AfterWrites(std::function<void()> task) {
    OpenData();
    OnWorker(std::move(task));
}

void ReaderSession::Start(const QString& game_id_, const QString& title_, ReadingSource* source) {
    Stop();
    OpenData();
    active_source = source != nullptr ? source : &CoreSource::Instance();
    Use(active_source);
    const QString key = game_id_.trimmed().toUpper();
    // A pause of the reading clock ends with the game it was made in.
    if (key != paused_in && settings->StatsPaused()) {
        settings->SetStatsPaused(false);
    }
    paused_in = key;
    title = title_;
    title_id = key;
    ++generation;
    current.reset();
    current_choices.reset();
    session_activity.reset();
    recent.clear();
    first_of_run = -1;
    run_of = key;
    looked_up.clear();
    ClearScreenTexts();
    // A profile may have been loaded already: the engine reports that as soon as the game is
    // in memory, which is before the frontend knows what the game is called.
    if (profile_status.title_id != key) {
        profile_status = ProfileStatus{key, false, 0, {}};
    }

    const qint64 idle = settings->IdleTimeoutMs();
    const bool paused = settings->StatsPaused();
    OnWorker([this, key, name = title, idle, paused] {
        try {
            database->SetGameTitle(key, name);
        } catch (const ReaderApp::SqliteError& error) {
            LOG_ERROR(Frontend, "[Reader] Could not store the game's title: {}", error.what());
        }
        tracker = std::make_unique<ReaderApp::ActivityTracker>(
            *database, key, ReaderApp::ActivityTracker::DayOf{}, idle);
        tracker->paused = paused;
        last_line.reset();
        last_presented.reset();
        published_activity.reset();
        published_today.reset();
        last_flush = Now();
        worker_title_id = key;
        open_choice.reset();
        state_expected.reset();
        line_before = 0;
        states_seen = 0;
        try {
            choice_before_start = database->LastChoice(key);
        } catch (const ReaderApp::SqliteError&) {
            choice_before_start = 0;
        }
        choice_place = {static_cast<int>(ChoiceMap::Came::Started), choice_before_start};
        PublishActivity();
    });

    // The game's names dictionary (docs/titles.md), installed or brought up to date: from the
    // user's profiles folder (it came with the game's script from the list) or what the program
    // comes with. Only used while this game runs (DictionaryLookup::Lookup).
    ReaderApp::DictionaryDatabase* dictionaries = &Dictionaries();
    const QStringList name_folders{ReaderBridge::UserProfileDirectory(),
                                   QString::fromLatin1(ReaderApp::Names::BundledFolder)};
    OnWorker([dictionaries, name_folders, key = NamesKey()] {
        try {
            const auto pack = ReaderApp::Names::For(key, ReaderApp::Names::Find(name_folders));
            QString error;
            if (pack && ReaderApp::Names::Ensure(*dictionaries, *pack, &error)) {
                LOG_INFO(Frontend, "[Reader] Names of {} installed ({})", key.toStdString(),
                         pack->revision.toStdString());
            } else if (!error.isEmpty()) {
                LOG_WARNING(Frontend, "[Reader] Names of {}: {}", key.toStdString(), error.toStdString());
            }
        } catch (const ReaderApp::SqliteError& error) {
            LOG_ERROR(Frontend, "[Reader] Could not install the game's names: {}", error.what());
        }
    });

    // Who speaks its characters, and whom of the same voices the player has read in other games.
    OnWorker([this, key, names_key = NamesKey(), clips = DataDirectory() + QStringLiteral("/voices"), of = generation.load()] {
        std::shared_ptr<const ReaderApp::VoiceBook> book;
        QStringList kept;
        try {
            book = ReaderApp::VoiceBook::Load(key, names_key, QStringLiteral(":/titles"), clips, *database);
            kept = book ? book->KeptSpeakers() : QStringList{};
        } catch (const ReaderApp::SqliteError& error) {
            LOG_ERROR(Frontend, "[Reader] Could not read the speakers of other games: {}", error.what());
            return;
        }
        QMetaObject::invokeMethod(this, [this, book, kept, of] {
            if (of == generation) {
                voices = book;
                voices_kept = QSet<QString>(kept.cbegin(), kept.cend());
            }
        }, Qt::QueuedConnection);
    });

    past_media.reset(); // before the new one, which empties their folder
    media = std::make_unique<MediaCapture>(*settings);
    media->on_clip_kept = [this](qint64 backlog_id, const MediaCapture::Clip& clip) {
        const double seconds = clip.samples ? static_cast<double>(clip.samples->size()) / 2.0 / Reader::AudioTap::SampleRate : 0.0;
        if (voices && clip.whole && seconds >= ReaderApp::VoiceBook::ShortestSeconds &&
            seconds <= ReaderApp::VoiceBook::LongestSeconds) {
            KeepVoice(backlog_id, clip.ogg);
        }
    };
    Reader::AudioTap::Instance().SetEnabled(settings->CaptureAudio(),
                                            static_cast<u32>(settings->AudioHistorySeconds()));
    ApplyTextHookSettings();
    heartbeat.start();
    emit ProfileStatusChanged();
}

void ReaderSession::Stop() {
    if (!IsActive()) {
        return;
    }
    heartbeat.stop();
    const qint64 idle = settings ? settings->IdleTimeoutMs() : ReaderApp::ReadingRules::DefaultIdleTimeoutMs;
    OnWorker([this, idle] {
        FlushTracker();
        // The session just read, its time worked out again from when its lines came: time the
        // game was played without new text is not reading (stats.h, ReadingTime).
        if (tracker && tracker->CurrentSessionId()) {
            try {
                const ReaderApp::TidyReport report =
                    database->TidyReadingTime(idle, tracker->CurrentSessionId());
                if (report.after_ms < report.before_ms) {
                    LOG_INFO(Frontend, "[Reader] Reading time tidied: {} s counted, {} s kept",
                             report.before_ms / 1000, report.after_ms / 1000);
                }
            } catch (const ReaderApp::SqliteError& error) {
                LOG_ERROR(Frontend, "[Reader] Could not tidy the reading time: {}", error.what());
            }
        }
        tracker.reset();
        worker_title_id.clear();
    });
#ifndef READER_NO_TEXT_SERVER
    hook_server.reset();
#endif
    if (media) {
        media->Rest();
        past_media = std::move(media);
    }
    voices.reset();
    voices_kept.clear();
    Reader::AudioTap::Instance().SetEnabled(false, 0);
    title_id.clear();
    active_source.clear();
    ++generation;
    reading = false;
    current.reset();
    current_choices.reset();
    profile_status = ProfileStatus{};
    ClearScreenTexts();
    if (session_activity || today_activity) {
        session_activity.reset();
        today_activity.reset();
        emit SessionActivityChanged();
    }
    emit ProfileStatusChanged();
}

void ReaderSession::KeepVoice(qint64 backlog_id, const QByteArray& ogg) {
    const std::optional<PresentedLine> presented = RecentLine(backlog_id);
    if (!presented) {
        return;
    }
    const QString speaker = presented->line.speaker;
    const QString name = ReaderApp::VoiceBook::FileNameOf(speaker);
    if (voices_kept.contains(name) || !voices->KnowsActorOf(speaker)) {
        return;
    }
    voices_kept.insert(name);
    OnWorker([book = voices, speaker, backlog_id, ogg] {
        if (!book->Keep(speaker, backlog_id, ogg)) {
            LOG_WARNING(Frontend, "[Reader] Could not keep a line of a speaker");
        }
    });
}

void ReaderSession::SetReading(bool value) {
    if (reading == value) {
        return;
    }
    reading = value;
    if (!value) {
        OnWorker([this] { FlushTracker(); });
    }
}

void ReaderSession::OnSettingsChanged() {
    if (!settings) {
        return;
    }
    ReaderCrtPage::Load(*settings);
    if (IsActive()) {
        Reader::AudioTap::Instance().SetEnabled(settings->CaptureAudio(),
                                                static_cast<u32>(settings->AudioHistorySeconds()));
        ApplyTextHookSettings();
        const qint64 idle = settings->IdleTimeoutMs();
        const bool paused = settings->StatsPaused();
        OnWorker([this, idle, paused] {
            if (tracker) {
                tracker->paused = paused;
                tracker->idle_timeout_ms = idle;
            }
        });
    }
    emit ActivityChanged();
}

void ReaderSession::NoteInteraction() {
    const qint64 now = Now();
    OnWorker([this, now] {
        if (tracker) {
            tracker->OnInteraction(now);
        }
    });
}

void ReaderSession::OnActivityCleared() {
    OnWorker([this] {
        if (tracker) {
            tracker->Reset();
            PublishActivity();
        }
    });
    emit ActivityChanged();
}

void ReaderSession::Flush(std::function<void()> then) {
    OnWorker([this, then = std::move(then)] {
        FlushTracker();
        if (then) {
            QMetaObject::invokeMethod(this, then, Qt::QueuedConnection);
        }
    });
}

std::optional<qint64> ReaderSession::AudioEndFor(qint64 backlog_id) const {
    for (qsizetype i = 0; i + 1 < recent.size(); ++i) {
        if (recent.at(i).backlog_id == backlog_id) {
            const qint64 start = recent.at(i).line.audio_position;
            for (qsizetype j = i + 1; j < recent.size(); ++j) {
                const qint64 next = recent.at(j).line.audio_position;
                if (next >= 0 && (start < 0 || next > start)) {
                    return next;
                }
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

std::optional<qint64> ReaderSession::AudioFloorFor(qint64 backlog_id) const {
    for (qsizetype i = 0; i < recent.size(); ++i) {
        if (recent.at(i).backlog_id == backlog_id) {
            const qint64 start = recent.at(i).line.audio_position;
            for (qsizetype j = i - 1; j >= 0; --j) {
                const qint64 prev = recent.at(j).line.audio_position;
                if (prev >= 0 && (start < 0 || prev < start)) {
                    return prev;
                }
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

std::optional<PresentedLine> ReaderSession::RecentLine(qint64 backlog_id) const {
    for (const PresentedLine& presented : recent) {
        if (presented.backlog_id == backlog_id) {
            return presented;
        }
    }
    return std::nullopt;
}

// The text server's (READER_NO_TEXT_SERVER: a build without it, where these do nothing).
QString ReaderSession::TextHookAddress() const {
#ifndef READER_NO_TEXT_SERVER
    return hook_server ? hook_server->DescribeAddress() : QString();
#else
    return {};
#endif
}

bool ReaderSession::WantsScreenTexts() const {
#ifndef READER_NO_TEXT_SERVER
    return hook_server && hook_server->WantsScreenTexts();
#else
    return false;
#endif
}

void ReaderSession::PublishScreenTexts([[maybe_unused]] const QList<ReaderApp::PlacedText>& placed,
                                       [[maybe_unused]] const QRectF& screen,
                                       [[maybe_unused]] const QSize& pixels) {
#ifndef READER_NO_TEXT_SERVER
    if (WantsScreenTexts()) {
        hook_server->BroadcastScreenTexts(ReaderApp::TextHookServer::EncodeScreenTexts(
            title_id, placed, screen, pixels));
    }
#endif
}

void ReaderSession::PublishCard(const ReaderApp::PresentedLine& presented,
                                const std::optional<ReaderApp::LookupResult>& word,
                                [[maybe_unused]] qint64 note,
                                const QByteArray& picture, int first, int length) {
    emit CardAdded(presented.line.text, word ? word->expression : QString(), word ? word->DisplayReading() : QString(),
                   word ? first : -1, word ? length : 0, picture);
#ifndef READER_NO_TEXT_SERVER
    if (!hook_server) {
        return;
    }
    QJsonObject card{
        {QStringLiteral("sentence"), presented.line.text},
        {QStringLiteral("noteId"), note},
        {QStringLiteral("device"), QSysInfo::machineHostName()},
        {QStringLiteral("time"), QDateTime::currentMSecsSinceEpoch()},
    };
    if (word) {
        card.insert(QStringLiteral("expression"), word->expression);
        card.insert(QStringLiteral("reading"), word->DisplayReading());
        for (const ReaderApp::TermEntry& entry : word->entries) {
            const QList<ReaderApp::Glossary::Compact> senses =
                ReaderApp::Glossary::CompactDefinitions(entry.glossary_json);
            if (!senses.isEmpty()) {
                card.insert(QStringLiteral("meaning"), senses.first().glosses);
                break;
            }
        }
    }
    // A thumbnail is all the list shows: at most 640 pixels across.
    QByteArray small;
    QImage image;
    if (!picture.isEmpty() && image.loadFromData(picture)) {
        if (image.width() > 640) {
            image = image.scaledToWidth(640, Qt::SmoothTransformation);
        }
        QBuffer buffer(&small);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "JPEG", 80);
    }
    hook_server->BroadcastCard(card, small);
#endif
}

void ReaderSession::PublishBoxPicture([[maybe_unused]] const QByteArray& jpeg) {
#ifndef READER_NO_TEXT_SERVER
    if (WantsScreenTexts()) {
        hook_server->BroadcastBoxPicture(title_id, title, jpeg);
    }
#endif
}

// ---- From the core ----

void ReaderSession::PostLine(TextLine line) {
    if (line.text.isEmpty()) {
        return;
    }
    const qint64 now = Now();
    line.timestamp = now;
    // Straight to the worker: lines are counted and stored in the order they arrive.
    OnWorker([this, line = std::move(line), now] { HandleLine(line, now); });
}

void ReaderSession::PostLayout(ScreenLayout layout) {
    QMetaObject::invokeMethod(
        this,
        [this, layout = std::move(layout)] {
            if (IsActive() && screen.ApplyLayout(layout)) {
                emit ScreenTextChanged();
            }
        },
        Qt::QueuedConnection);
}

void ReaderSession::PostLog(int level, QString message) {
    if (level < 2) {
        return;
    }
    QMetaObject::invokeMethod(
        this,
        [this, message = std::move(message)] {
            profile_status.error = message;
            emit ProfileStatusChanged();
        },
        Qt::QueuedConnection);
}

void ReaderSession::PostProfileStatus(std::string game_id, bool loaded, int hooks,
                                      std::string message) {
    // From the emulator's threads: no Qt until the main thread has it.
    ReaderUi::PostToGui([this, game_id = std::move(game_id), loaded, hooks,
                         message = std::move(message)] {
        profile_status = ProfileStatus{QString::fromStdString(game_id), loaded, hooks,
                                       QString::fromStdString(message)};
        emit ProfileStatusChanged();
    });
}

void ReaderSession::TidyReadingTime(std::function<void(const ReaderApp::TidyReport&)> then, bool undo) {
    OpenData();
    const qint64 idle = settings->IdleTimeoutMs();
    OnWorker([this, idle, undo, then = std::move(then)] {
        FlushTracker();
        ReaderApp::TidyReport report;
        try {
            if (undo) {
                report.sessions = database->UntidyReadingTime();
            } else {
                report = database->TidyReadingTime(
                    idle, std::nullopt, tracker ? tracker->CurrentSessionId() : std::nullopt);
            }
        } catch (const ReaderApp::SqliteError& error) {
            LOG_ERROR(Frontend, "[Reader] Could not tidy the reading time: {}", error.what());
        }
        if (undo && tracker) {
            // The open session's time as the tracker holds it is the database's again.
            tracker->Reset();
        }
        QMetaObject::invokeMethod(this, [this, then, report] {
            if (then) {
                then(report);
            }
            emit ActivityChanged();
        }, Qt::QueuedConnection);
    });
}

void ReaderSession::ChangeReading(std::function<void(ReaderApp::ReaderDatabase&)> change, std::function<void()> then) {
    OpenData();
    OnWorker([this, change = std::move(change), then = std::move(then)] {
        FlushTracker();
        try {
            change(*database);
        } catch (const ReaderApp::SqliteError& error) {
            LOG_ERROR(Frontend, "[Reader] Could not change the statistics: {}", error.what());
        }
        if (tracker) {
            tracker->Reset();
            PublishActivity();
        }
        QMetaObject::invokeMethod(this, [this, then] {
            then();
            emit ActivityChanged();
        }, Qt::QueuedConnection);
    });
}

// ---- Worker thread ----

void ReaderSession::FlushTracker() {
    if (!tracker) {
        return;
    }
    try {
        tracker->Flush();
    } catch (const ReaderApp::SqliteError& error) {
        LOG_ERROR(Frontend, "[Reader] Could not save reading activity: {}", error.what());
    }
}

void ReaderSession::FollowChoices(const TextLine& line) {
    if (line.states_loaded >= 0 && line.states_loaded != states_seen) {
        states_seen = line.states_loaded;
        choice_place = state_expected && state_expected->first == states_seen
                           ? state_expected->second
                           : ChoicePlace{static_cast<int>(ChoiceMap::Came::Loaded), 0};
        state_expected.reset();
        open_choice.reset();
        answer_left = false;
        line_before = 0;
    }
    if (!open_choice || !line.answered) {
        return;
    }
    const auto& [id, answers] = *open_choice;
    if (line.IsChoice()) {
        const auto now = ChoiceMap::Answers(line.text.toStdString());
        if (const int left = ChoiceMap::AnswerLeft(answers, now); left >= 0) {
            database->SetChoiceAnswer(id, left);
            answer_left = true;
            return;
        }
        if (answer_left && now == answers) {
            database->SetChoiceAnswer(id, -1); // the whole list is back: nothing was answered
            answer_left = false;
        }
        if (ChoiceMap::Grew(answers, now) || ChoiceMap::Grew(now, answers)) {
            return; // the same list, more of it shown
        }
    }
    int answer = *line.answered < static_cast<int>(answers.size()) ? *line.answered : -1;
    if (answer < 0 && !line.IsChoice()) {
        answer = ChoiceMap::AnswerFromNext(answers, line.text.toStdString());
    }
    if (answer >= 0 && !answer_left) {
        database->SetChoiceAnswer(id, answer);
    }
    open_choice.reset();
    answer_left = false;
}

void ReaderSession::KeepChoice([[maybe_unused]] const TextLine& line, [[maybe_unused]] qint64 id) {
#ifndef READER_NO_DEV_FEATURES
    if (!line.IsChoice()) {
        line_before = id;
        if (open_choice) {
            database->SetChoiceBefore(open_choice->first, id); // the question came after its answers
        }
        return;
    }
    if (answer_left) {
        return;
    }
    database->AddChoice(id, line_before, choice_place.came, choice_place.origin);
    open_choice = {id, ChoiceMap::Answers(line.text.toStdString())};
    choice_place = {static_cast<int>(ChoiceMap::Came::On), id};
#endif
}

void ReaderSession::AskChoicePlace(std::function<void(const ChoicePlace&)> then) {
    OnWorker([this, then = std::move(then)] {
        QMetaObject::invokeMethod(this, [then, place = choice_place] { then(place); }, Qt::QueuedConnection);
    });
}

void ReaderSession::ExpectState(const std::optional<ChoicePlace>& place) {
    const auto count = static_cast<qint64>(Reader::Engine::Instance().StatesLoaded()) + 1;
    OnWorker([this, place, count] {
        state_expected.reset();
        if (place) {
            state_expected = {count, *place};
            if (place->came == static_cast<int>(ChoiceMap::Came::Started) && place->origin == 0) {
                state_expected->second.origin = choice_before_start;
            }
        }
    });
}

void ReaderSession::HandleLine(const TextLine& line, qint64 now) {
    if (!tracker) {
        return;
    }
    const quint64 for_generation = generation.load();
    if (line.IsMenu()) {
        // Not read: only placed on the screen, for a click to pick an entry.
        PresentedLine presented;
        presented.line = line;
        presented.backlog_id = PresentedLine::MenuId(line.window);
        QMetaObject::invokeMethod(
            this,
            [this, presented, for_generation] {
                if (for_generation == generation && !presented.line.window.isEmpty()) {
                    AdoptWindowLine(presented);
                }
            },
            Qt::QueuedConnection);
        return;
    }
    try {
        FollowChoices(line);
    } catch (const ReaderApp::SqliteError& error) {
        LOG_ERROR(Frontend, "[Reader] Could not store an answer: {}", error.what());
    }
    // A choice asked again from a state may be answered in another way, so it has a line of its own.
    const bool from_state = line.IsChoice() && last_line && last_line->states_loaded != line.states_loaded;
    if (last_line && !from_state && last_line->source_id == line.source_id &&
        last_line->channel == line.channel && last_line->text == line.text &&
        now - last_line->timestamp < DuplicateWindowMs) {
        // The game laid the same text out again. Not a new line to read, but layouts from now
        // on are reported for this event.
        if (!line.IsChoice() && last_presented) {
            line_before = last_presented->backlog_id; // also where a state just loaded shows it again
        }
        if (!line.window.isEmpty() && last_presented) {
            const PresentedLine again{line, last_presented->accounting, last_presented->backlog_id};
            QMetaObject::invokeMethod(
                this,
                [this, again, for_generation] {
                    if (for_generation == generation) {
                        AdoptWindowLine(again);
                    }
                },
                Qt::QueuedConnection);
        }
        return;
    }
    last_line = line;
    PresentedLine presented;
    presented.line = line;
    try {
        presented.accounting = tracker->OnLine(line, now);
        PublishActivity();
        presented.backlog_id = database->InsertLine(worker_title_id, line, presented.accounting);
        KeepChoice(line, presented.backlog_id);
        presented.answer_left = line.IsChoice() && answer_left;
        if (now - last_flush > FlushIntervalMs) {
            tracker->Flush();
            last_flush = now;
        }
    } catch (const ReaderApp::SqliteError& error) {
        LOG_ERROR(Frontend, "[Reader] Could not store a line: {}", error.what());
    }
    last_presented = presented;
    QMetaObject::invokeMethod(
        this,
        [this, presented, for_generation] {
            if (for_generation == generation) {
                Present(presented);
            }
        },
        Qt::QueuedConnection);
}

void ReaderSession::PublishActivity() {
    const std::optional<ReadingCounters> counters =
        tracker ? tracker->Session() : std::optional<ReadingCounters>{};
    std::optional<ReadingCounters> today;
    if (database) {
        try {
            const QString day = ReaderApp::ReadingRules::ReadingDay(Now());
            ReadingCounters total = database->DayTotals(day);
            if (tracker) {
                total = total + tracker->PendingFor(day);
            }
            if (!total.IsEmpty() || counters) {
                today = total;
            }
        } catch (const ReaderApp::SqliteError&) {
            today = counters;
        }
    }
    if (counters == published_activity && today == published_today) {
        return;
    }
    published_activity = counters;
    published_today = today;
    const quint64 for_generation = generation.load();
    QMetaObject::invokeMethod(
        this,
        [this, counters, today, for_generation] {
            if (for_generation != generation || !IsActive()) {
                return;
            }
            session_activity = counters;
            today_activity = today;
            emit SessionActivityChanged();
        },
        Qt::QueuedConnection);
}

// ---- Main thread ----

void ReaderSession::Present(const PresentedLine& presented) {
    if (!IsActive()) {
        return;
    }
    const TextLine& line = presented.line;
    if (first_of_run < 0) {
        first_of_run = presented.backlog_id;
    }
    if (line.IsChoice()) {
        current_choices = presented;
    } else {
        // The frame on screen still shows the previous line: keep it for that line.
        if (current && media) {
            media->CaptureForLine(current->backlog_id, true);
            // Its audio ends where this line's begins: kept for the backlog to play again.
            media->KeepClip(current->backlog_id, current->line.audio_position,
                            line.audio_position, AudioFloorFor(current->backlog_id));
        }
        current = presented;
        // The question of a choice that a run went on to is sent after its answers, which are still up.
        if (!current_choices || line.sequence >= current_choices->line.sequence) {
            current_choices.reset();
        }
        recent.append(presented);
        while (recent.size() > RecentLimit) {
            recent.removeFirst();
        }
        if (media) {
            media->CaptureForLine(presented.backlog_id, false);
        }
    }
#ifndef READER_NO_TEXT_SERVER
    if (hook_server) {
        hook_server->stats_paused = settings->StatsPaused();
        hook_server->Broadcast(line);
    }
#endif
    if (settings->ClipboardAuto() && !line.IsChoice()) {
        QGuiApplication::clipboard()->setText(line.text);
    }
    emit LinePresented(presented);
    if (!line.window.isEmpty()) {
        AdoptWindowLine(presented);
    }
}

void ReaderSession::AdoptWindowLine(const PresentedLine& presented) {
    if (IsActive() && screen.AdoptLine(presented)) {
        emit ScreenTextChanged();
    }
}

void ReaderSession::ClearScreenTexts() {
    if (screen.Clear()) {
        emit ScreenTextChanged();
    }
}

void ReaderSession::ApplyTextHookSettings() {
#ifndef READER_NO_TEXT_SERVER
    const bool wanted = settings->TextHookEnabled() && ReaderApp::TextHookServer::AllowedInThisRun();
    if (hook_server && (!wanted || hook_server->Port() != settings->TextHookPort() ||
                        hook_server->Lan() != settings->TextHookLan())) {
        hook_server.reset();
    }
    if (wanted && !hook_server) {
        hook_server = std::make_unique<ReaderApp::TextHookServer>(settings->TextHookPort(),
                                                                  settings->TextHookLan());
        if (!hook_server->Start()) {
            LOG_WARNING(Frontend, "[Reader] The text server cannot listen on port {}",
                        settings->TextHookPort());
        }
        connect(hook_server.get(), &ReaderApp::TextHookServer::ScreenTextsWanted, this,
                &ReaderSession::ScreenTextsWanted);
        connect(hook_server.get(), &ReaderApp::TextHookServer::CountAsked, this,
                &ReaderSession::CountLine);
    }
    if (hook_server) {
        hook_server->format = settings->TextHookFormat();
        hook_server->include_speaker = settings->TextHookSpeaker();
        hook_server->game_id = title_id;
        hook_server->game_title = title;
    }
#endif
}

void ReaderSession::CountLine(qint64 id, const QString& source_id, const QString& text,
                              bool counted) {
    const qint64 now = Now();
    OnWorker([this, id, source_id, text, counted, now] {
        int characters = -1;
        try {
            if (tracker && !counted) {
                characters = tracker->TakeBack(source_id, text);
                PublishActivity();
            } else if (tracker) {
                const auto entry = database->UncountedLineOf(worker_title_id, source_id, text);
                if (entry) {
                    const ReaderApp::LineAccounting accounting = tracker->Count(entry->line, now);
                    if (accounting.counted) {
                        database->SetLineCounted(entry->id, accounting);
                    }
                    tracker->Flush();
                    PublishActivity();
                    characters = accounting.counted ? accounting.characters : 0;
                }
            }
        } catch (const ReaderApp::SqliteError& error) {
            LOG_ERROR(Frontend, "[Reader] Could not change a line's count: {}", error.what());
        }
        QMetaObject::invokeMethod(
            this,
            [this, id, characters] {
#ifndef READER_NO_TEXT_SERVER
                if (hook_server && id >= 0) {
                    hook_server->AnswerCount(id, characters);
                }
#else
                Q_UNUSED(this);
                Q_UNUSED(id);
                Q_UNUSED(characters);
#endif
            },
            Qt::QueuedConnection);
    });
}

void ReaderSession::Heartbeat() {
    const qint64 now = Now();
    const bool is_reading = reading;
    if (current && media) {
        media->KeepAudioOf(current->backlog_id, current->line.audio_position);
    }
    OnWorker([this, now, is_reading] {
        if (!tracker) {
            return;
        }
        try {
            tracker->OnHeartbeat(now, is_reading);
            PublishActivity();
            if (now - last_flush > FlushIntervalMs) {
                tracker->Flush();
                last_flush = now;
                QMetaObject::invokeMethod(this, [this] { emit ActivityChanged(); },
                                          Qt::QueuedConnection);
            }
        } catch (const ReaderApp::SqliteError& error) {
            LOG_ERROR(Frontend, "[Reader] Could not save reading activity: {}", error.what());
        }
    });
}

} // namespace ReaderUi
