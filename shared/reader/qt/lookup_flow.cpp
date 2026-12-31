// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>
#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QGuiApplication>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QStandardPaths>
#include <QThread>
#include <QThreadPool>
#include "reader/desktop/backdrop_blur.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/earlier_search.h"
#include "reader/desktop/names.h"
#include "reader/desktop/word_audio.h"
#include "reader/qt/copied_text.h"
#include "reader/qt/host.h"
#include "reader/qt/lookup_flow.h"
#include "reader/qt/reader_dialogs.h"
#include "reader/qt/reader_session.h"

namespace ReaderUi {

using ReaderApp::LookupResult;
using ReaderApp::PresentedLine;

namespace {
constexpr int Margin = 6;

/// Every flow there is, for CopyFromOpen.
QList<LookupFlow*>& Flows() {
    static QList<LookupFlow*> flows;
    return flows;
}
} // namespace

LookupFlow::LookupFlow(QWidget* popup_parent)
    : popup{new LookupPopup(popup_parent)}, prompt{new AudioPrompt(popup_parent)},
      home{popup_parent} {
    Flows().append(this);
    worker.setMaxThreadCount(1);
    searcher.setMaxThreadCount(1);
    popup->hide();
    // Left alone for the time in the settings, the popup closes: not while a card waits for
    // its answer, and not with the pointer resting on it or on its word.
    hide_timer.setSingleShot(true);
    connect(&hide_timer, &QTimer::timeout, this, [this] {
        if (!IsOpen()) {
            return;
        }
        if (pointer_inside_now) {
            pointer_inside = pointer_inside_now();
        }
        if (IsAsking() || pointer_inside) {
            KeepOpen();
        } else {
            Close();
        }
    });
    connect(popup, &LookupPopup::LayoutChanged, this, [this] {
        if (show_pending) {
            show_pending = false;
            ShowNow();
        } else if (popup->IsOpen()) {
            Position();
        }
    });
    count_timer.setSingleShot(true);
    connect(&count_timer, &QTimer::timeout, this, &LookupFlow::CountLookup);
    exit_timer.setSingleShot(true);
    exit_timer.setInterval(ExitGraceMs);
    connect(&exit_timer, &QTimer::timeout, this, [this] {
        if (IsOpen() && !IsAsking() && !pointer_inside) {
            Close();
        }
    });
    popup->installEventFilter(this);
    prompt->hide();
    const auto listen = [this] {
        if (player.IsPlaying()) {
            player.Stop();
        } else if (!asking.isEmpty() && !player.Play(asking.first().clip.samples) && notify) {
            notify(tr("Can't play audio: no sound device"));
        }
    };
    connect(prompt, &AudioPrompt::ListenClicked, this, listen);
    connect(prompt, &AudioPrompt::KeepClicked, this, [this] { AnswerQuestion(true); });
    connect(prompt, &AudioPrompt::DropClicked, this, [this] { AnswerQuestion(false); });
    // The same question in the popup page, where it draws the popup.
    connect(popup, &LookupPopup::ListenRequested, this, listen);
    connect(popup, &LookupPopup::LookInsideRequested, this,
            [this](const QString& text, bool whole) { LookInside(text, 1, whole); });
    connect(popup, &LookupPopup::CopyRequested, this, &LookupFlow::Copied);
    connect(popup, &LookupPopup::OpenRequested, this, [this](const QString& address) {
        if (!OpenAddress(address) && notify) {
            notify(tr("Couldn't open the page in your browser"));
        }
    });
    connect(popup, &LookupPopup::BackRequested, this, &LookupFlow::Back);
    connect(popup, &LookupPopup::SayRequested, this, &LookupFlow::Say);
    connect(popup, &LookupPopup::EarlierRequested, this, &LookupFlow::Earlier);
    connect(popup, &LookupPopup::LineRequested, this, [this](qint64 id, bool play) {
        if (play) {
            PlayEarlier(id);
        } else if (open_line && earlier_games.contains(id)) {
            const QString game = earlier_games.value(id);
            Close();
            open_line(game, id);
        }
    });
    connect(popup, &LookupPopup::VoiceRequested, this, &LookupFlow::PlayVoice);
    connect(popup, &LookupPopup::KeepRequested, this, [this] { AnswerQuestion(true); });
    connect(popup, &LookupPopup::DropRequested, this, [this] { AnswerQuestion(false); });
    connect(&player, &ClipPlayer::PlayingChanged, this, [this](bool playing) {
        if (prompt) {
            prompt->SetPlaying(playing);
        }
        if (asking_on_page) {
            popup->AskPlaying(playing);
        }
    });
    connect(popup, &LookupPopup::AddRequested, this, [this](int index, int audio, const QList<int>& entries) {
        // The page's two pluses: -1 as the settings say, 0 without the line's audio, 1 with it.
        Mine(index, audio < 0 ? std::nullopt : std::optional<bool>(audio == 1), entries);
    });
    connect(popup, &LookupPopup::NotesRequested, this, &LookupFlow::ShowNotes);
    connect(popup, &LookupPopup::DictionariesRequested, this, [this] {
        Close();
        if (open_dictionaries) {
            open_dictionaries();
        }
    });
}

LookupFlow::~LookupFlow() {
    Flows().removeOne(this);
    ++searching;
    searcher.waitForDone();
    worker.waitForDone();
    // What still waits for an answer is dropped: nobody is left to hear how it ended.
    asking.clear();
    player.Stop();
    delete prompt.data();
    delete popup.data();
}

void LookupFlow::Retire(std::unique_ptr<LookupFlow> flow) {
    if (!flow) {
        return;
    }
    flow->Close();
    // What it called back was the window's (`notify` is the caller's to replace).
    flow->mark = nullptr;
    flow->open_dictionaries = nullptr;
    flow->open_line = nullptr;
    flow->pointer_inside_now = nullptr;
    QCoreApplication* const app = QCoreApplication::instance();
    const auto busy = [](const LookupFlow& one) { return one.miner.Busy() || one.worker.activeThreadCount() > 0; };
    if (!busy(*flow) || app == nullptr || QThread::currentThread()->loopLevel() == 0) {
        return; // idle, or the program is ending: it goes now
    }
    auto* const check = new QTimer(app);
    check->setInterval(200);
    const std::shared_ptr<LookupFlow> kept(std::move(flow));
    QElapsedTimer since;
    since.start();
    connect(check, &QTimer::timeout, check, [check, kept, busy, since] {
        // A picture or clip that never comes does not keep it for ever.
        if (!busy(*kept) || since.hasExpired(120000)) {
            check->stop();
            check->deleteLater();
        }
    });
    connect(app, &QCoreApplication::aboutToQuit, check, [check] { delete check; });
    // The popup goes with the window it is in, and the flow does not work without it.
    if (kept->home) {
        connect(kept->home, &QObject::destroyed, check, [check] { delete check; });
    }
    check->start();
}

bool LookupFlow::IsOpen() const {
    return popup->IsOpen();
}

bool LookupFlow::HasOpened() const {
    return IsOpen() && !asking_on_page && popup->HasOpened();
}

bool LookupFlow::OnPad(PadKey key) {
    if (!IsOpen()) {
        return false;
    }
    if ((key == PadKey::PartBefore || key == PadKey::PartNext) && (asking_on_page || !popup->HasPart(key == PadKey::PartNext ? 1 : -1))) {
        return false;
    }
    KeepOpen();
    // The question about a card's audio, where it stands in the popup: north without, west with,
    // south neither.
    if (asking_on_page) {
        switch (key) {
        case PadKey::Card:
            AnswerQuestion(false);
            break;
        case PadKey::CardWithAudio:
            AnswerQuestion(true);
            break;
        case PadKey::Close:
            AnswerQuestion(std::nullopt);
            break;
        default:
            break;
        }
        return true;
    }
    if (key != PadKey::Close) {
        CountLookup();
    }
    switch (key) {
    case PadKey::EntryBefore:
    case PadKey::EntryNext:
        popup->PadEntry(key == PadKey::EntryNext ? 1 : -1);
        break;
    case PadKey::KanjiBefore:
    case PadKey::KanjiNext:
        popup->PadKanji(key == PadKey::KanjiNext ? 1 : -1);
        break;
    case PadKey::TabBefore:
    case PadKey::TabNext:
        popup->PadTab(key == PadKey::TabNext ? 1 : -1);
        break;
    case PadKey::Card:
    case PadKey::CardWithAudio:
        popup->PadAdd(key == PadKey::CardWithAudio);
        break;
    case PadKey::ToggleMore:
        popup->PadToggleMore();
        break;
    case PadKey::MoreDown:
        popup->PadMore(true);
        break;
    case PadKey::MoreUp:
        popup->PadMore(false);
        break;
    case PadKey::PartBefore:
    case PadKey::PartNext:
        popup->PadPart(key == PadKey::PartNext ? 1 : -1);
        break;
    case PadKey::Close:
        // What was opened first, then from a word looked up inside a meaning back to the one before
        // it, then out.
        if (HasOpened()) {
            popup->PadCollapse();
        } else if (!trail.isEmpty()) {
            Back(-1);
        } else {
            Close();
        }
        break;
    case PadKey::Pick:
        popup->PadPick();
        break;
    case PadKey::Say:
        popup->PadSay();
        break;
    }
    return true;
}

void LookupFlow::PadStick(float x, float y) {
    if (!IsOpen()) {
        return;
    }
    if (std::abs(x) > 0.25F || std::abs(y) > 0.25F) {
        KeepOpen();
        CountLookup();
    }
    popup->PadStick(x, y);
}

void LookupFlow::PadScroll(float y) {
    if (!IsOpen() || std::abs(y) < 0.25F) {
        return;
    }
    // Further over, faster: the square of how far the stick is pushed (as on Android).
    KeepOpen();
    CountLookup();
    popup->ScrollBy(static_cast<int>(y * std::abs(y) * 26.0F));
}

bool LookupFlow::IsAbout(qint64 backlog_id, int offset) const {
    return IsOpen() && backlog_id == word_line && offset >= word_first && offset <= word_last;
}

void LookupFlow::KeepOpen() {
    hide_timer.stop();
    const int seconds = ReaderSession::Instance().Settings().PopupAutoHideSeconds();
    if (IsOpen() && seconds > 0) {
        hide_timer.start(seconds * 1000);
    }
}

void LookupFlow::PointerMoved(bool inside) {
    // Where the popup was before it shrank from under the pointer is still the popup's.
    inside = inside || popup->Covers(PointerPosition());
    const bool was_inside = pointer_inside;
    pointer_inside = inside;
    if (!IsOpen()) {
        return;
    }
    if (inside) {
        exit_timer.stop();
        KeepOpen();
        return;
    }
    if (was_inside) {
        // Just left: its time counts from now, not from when it was last renewed.
        KeepOpen();
    }
    if (ReaderSession::Instance().Settings().PopupHideOnExit() && !IsAsking() &&
               !exit_timer.isActive()) {
        exit_timer.start();
    }
}

bool LookupFlow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == popup) {
        switch (event->type()) {
        case QEvent::Enter:
            PointerMoved(true);
            break;
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::Wheel:
            PointerMoved(true);
            break;
        case QEvent::Leave:
            PointerMoved(false);
            break;
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}

void LookupFlow::SetPopupParent(QWidget* parent) {
    if (popup->parentWidget() == parent) {
        return;
    }
    const bool was_shown = popup->isVisible(); // open, or kept while it is closed
    popup->setParent(parent, popup->windowFlags());
    if (was_shown) {
        popup->show();
    }
    const bool was_asking = prompt->isVisible();
    prompt->setParent(parent, prompt->windowFlags());
    if (was_asking) {
        prompt->show();
    }
}

namespace {

/// Miner::Known as LookupFlow::NotInAnki gives it.
int NotInAnkiBy(const Miner::Known& known) {
    if (!known.set_up) {
        return -1;
    }
    // With the reviews threshold on, a card not reviewed that often is still to learn.
    const bool weak = known.answer == ReaderApp::AnkiIndex::Answer::Present && known.reviewed == false;
    return known.answer == ReaderApp::AnkiIndex::Answer::Absent || weak ? 1 : 0;
}

LookupFlow::Judged JudgeBy(const LookupResult& word, const LookupFlow::NewWordRule& rule,
                           const std::function<int()>& not_in_anki) {
    LookupFlow::Judged judged;
    if (!word.expression.isEmpty() &&
        !rule.ignored.contains(ReaderApp::ReaderSettings::IgnoredWord(word.expression, word.reading))) {
        judged.not_in_anki = not_in_anki();
    }
    const std::optional<qint64> rank = ReaderApp::DictionaryLookup::ShownRank(word.frequencies);
    judged.is_new = ReaderApp::WordWalk::New(judged.not_in_anki == 1, rank, rule.skip_rank);
    judged.common = ReaderApp::WordWalk::Common(rank, rule.step_skip_rank);
    return judged;
}

} // namespace

int LookupFlow::NotInAnki(const PresentedLine& presented, const LookupResult& word, int first,
                          int last) {
    return NotInAnkiBy(miner.KnownNow(presented, word, first, last));
}

bool LookupFlow::DeckKnows(const PresentedLine& presented, const LookupResult& word, int first, int last) {
    const Miner::Known known = miner.KnownNow(presented, word, first, last);
    return known.set_up && known.answer != ReaderApp::AnkiIndex::Answer::NotReady;
}

LookupFlow::NewWordRule LookupFlow::NewWordRule::Now() {
    const auto& settings = ReaderSession::Instance().Settings();
    return {settings.ReadSkipRank(), settings.ReadStepSkipRank(), settings.IgnoredWords()};
}

LookupFlow::Judged LookupFlow::Judge(const PresentedLine& presented, const LookupResult& word, int first,
                                     int last, const NewWordRule& rule) {
    return JudgeBy(word, rule, [&] { return NotInAnki(presented, word, first, last); });
}

LookupFlow::Judged LookupFlow::Judge(const PresentedLine& presented, const LookupResult& word, int first,
                                     int last, const NewWordRule& rule, const Miner::DeckCheck& check) {
    return JudgeBy(word, rule, [&] { return NotInAnkiBy(check.Of(presented, word, first, last)); });
}

LookupFlow::Anchor LookupFlow::Anchor::OfWindow(QWidget* window, const QRect& keep_clear, qreal near_x) {
    const QScreen* on = window->screen();
    const QRect area = on != nullptr ? on->availableGeometry() : QRect(window->mapToGlobal(QPoint(0, 0)), window->size());
    return {QRect(window->mapFromGlobal(area.topLeft()), area.size()), keep_clear, static_cast<int>(near_x), window};
}

void LookupFlow::Lookup(const PresentedLine& presented, int offset, const Anchor& beside,
                        bool quiet, int longest, int count_after_) {
    const QString& text = presented.line.text;
    if (offset < 0 || offset >= text.size()) {
        return;
    }
    if (quiet && IsAsking()) {
        // The pointer on its way to the question about a card's audio looks nothing up.
        return;
    }
    auto& session = ReaderSession::Instance();
    session.NoteInteraction();
    const int request = ++asked;
    count_after = count_after_;
    // The line's breaks and the settings' text replacements change what is looked up, never the
    // line (scan_text.h): a word wrapped onto the next row is found whole, and a lookup in a
    // choice stops at the end of its answer.
    const QString rules_text = session.Settings().ScanReplacements();
    if (rules_text != scan_rules_text) {
        scan_rules_text = rules_text;
        scan_rules = rules_text.trimmed().isEmpty() ? QList<ReaderApp::ScanText::Rule>{} : ReaderApp::ScanText::Parse(rules_text);
    }
    anchor = beside;
    ReaderApp::DictionaryDatabase* dictionaries = &session.Dictionaries();
    ReaderApp::DictionaryLookup* lookup = &session.Lookup();
    ReaderApp::ReaderDatabase* database = &session.Database();
    const bool histories = session.Settings().PopupLookups() != QStringLiteral("off");
    // The running game's names dictionaries are used, and first (DictionaryLookup::Lookup); for a
    // line of another game's backlog, that game's.
    const QString game = session.NamesKeyOf(presented.game.isEmpty() ? session.GameKey() : presented.game);
    const auto book = presented.game.isEmpty() || presented.game == session.GameKey() ? session.Voices() : nullptr;
    worker.start([this, request, presented, at = offset, quiet, rules = scan_rules, dictionaries, lookup, database,
                  histories, game, longest, book] {
        if (request != asked) {
            return; // the pointer has gone on to another word since
        }
        bool has_dictionaries = false;
        bool all_off = false; // some are installed, and none is on
        QList<LookupResult> results;
        QList<ReaderApp::LookupHistory> history;
        QList<ReaderApp::VoiceCard> voiced;
        int offset = at;
        std::optional<ReaderApp::ScanText::Replaced> replaced;
        try {
            has_dictionaries = dictionaries->HasEnabledDictionaries();
            all_off = !has_dictionaries && !dictionaries->Dictionaries().isEmpty();
            if (has_dictionaries) {
                const auto look = [&](int from) {
                    offset = from;
                    replaced = ReaderApp::ScanText::ForLookup(presented.line, offset, rules, longest);
                    // What fits depends on the whole line.
                    const QString kept_as = QString::number(dictionaries->Changes()) + u'\n' + game + u'\n' + replaced->text + u'\n' +
                                            QString::number(offset) + u' ' + QString::number(longest) + u'\n' + presented.line.text;
                    {
                        QMutexLocker lock(&hover_mutex);
                        if (const QList<LookupResult>* found = hovers.object(kept_as)) {
                            results = *found;
                            return;
                        }
                    }
                    results = lookup->LookupInLine(presented.line, offset, *replaced, longest, 24, game);
                    if (!results.isEmpty()) {
                        Keep(kept_as, results);
                    }
                };
                // In the middle of a word the word is looked up from its beginning, where the
                // dictionaries have one there that reaches this far. A length chosen by hand
                // starts where it was chosen.
                const int start = longest > 0 ? at : ReaderApp::DictionaryLookup::WordStart(presented.line, at);
                look(start);
                if (start != at && (results.isEmpty() ||
                                    start + replaced->SourceLength(static_cast<int>(results.first().matched_text.size())) <= at)) {
                    look(at);
                }
            }
            if (histories) {
                for (const LookupResult& result : results) {
                    history.append(database->Lookups(result.expression, result.reading));
                }
            }
            voiced = VoicesIn(results, book, *database);
        } catch (const std::exception& error) {
            LOG_ERROR(Frontend, "[Reader] Lookup failed: {}", error.what());
        }
        QMetaObject::invokeMethod(
            this,
            [this, request, presented, offset, quiet, has_dictionaries, all_off, replaced, results, history, longest,
             voiced] {
                OnLookupDone(request, presented, offset, quiet, has_dictionaries, all_off, replaced, results,
                             history, longest, voiced);
            },
            Qt::QueuedConnection);
    });
}

QList<ReaderApp::VoiceCard> LookupFlow::VoicesIn(const QList<LookupResult>& results,
                                                 const std::shared_ptr<const ReaderApp::VoiceBook>& book,
                                                 ReaderApp::ReaderDatabase& database) {
    QList<ReaderApp::VoiceCard> out;
    if (!book) {
        return out;
    }
    for (const LookupResult& result : results) {
        for (const ReaderApp::TermEntry& entry : result.entries) {
            const QString id = entry.scoped ? ReaderApp::Names::CardOf(entry.glossary_json).id : QString();
            if (id.isEmpty() || std::any_of(out.cbegin(), out.cend(), [&](const auto& had) { return had.id == id; })) {
                continue;
            }
            if (auto card = book->OfPerson(id, database)) {
                out.append(*card);
            }
        }
    }
    return out;
}

void LookupFlow::SetVoices(const QList<ReaderApp::VoiceCard>& found) {
    voices = found;
    QJsonObject cards;
    for (const ReaderApp::VoiceCard& card : found) {
        cards.insert(card.id, card.ToJson());
    }
    popup->SetVoices(cards);
}

void LookupFlow::PlayVoice(const QString& id, int at) {
    const auto card = std::find_if(voices.cbegin(), voices.cend(), [&](const auto& one) { return one.id == id; });
    const QString clip = card == voices.cend() ? QString() : card->ClipAt(at);
    if (clip.isEmpty()) {
        return;
    }
    const int request = token;
    QPointer<LookupFlow> self(this);
    QThreadPool::globalInstance()->start([self, request, id, at, clip] {
        QFile file(clip);
        const QByteArray bytes = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        const QString address = bytes.isEmpty() ? QString()
            : QStringLiteral("data:audio/ogg;base64,") + QString::fromLatin1(bytes.toBase64());
        QMetaObject::invokeMethod(
            qApp, [self, request, id, at, address] {
                if (self && request == self->token) {
                    self->popup->Heard(id, at, address);
                }
            },
            Qt::QueuedConnection);
    });
}

void LookupFlow::Say(int index) {
    if (!pinned || index < 0 || index >= pinned->results.size()) {
        return;
    }
    const int request = token;
    const LookupResult& word = pinned->results.at(index);
    const QStringList sources = ReaderApp::WordAudio::SourcesOf(ReaderSession::Instance().Settings().WordAudioSources(),
                                                                   ReaderSession::Instance().Settings().WordAudioLocal());
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/word-audio");
    QPointer<LookupFlow> self(this);
    // Away from the lookups' thread: an answer from the network takes its time.
    QThreadPool::globalInstance()->start([self, request, index, sources, cache, expression = word.expression,
                                          reading = word.reading] {
        const QByteArray bytes = ReaderApp::WordAudio::Recording(expression, reading, sources, cache);
        const QString address = bytes.isEmpty() ? QString()
            : QStringLiteral("data:") + ReaderApp::WordAudio::TypeOf(bytes) + QStringLiteral(";base64,") +
                  QString::fromLatin1(bytes.toBase64());
        if (!self) {
            return;
        }
        QMetaObject::invokeMethod(
            self, [self, request, index, address] {
                if (self && request == self->token) {
                    self->popup->Said(index, address);
                }
            },
            Qt::QueuedConnection);
    });
}

void LookupFlow::Earlier(int index, bool on) {
    StopEarlier();
    if (!on || !pinned || index < 0 || index >= pinned->results.size()) {
        return;
    }
    KeepOpen();
    CountLookup();
    auto& session = ReaderSession::Instance();
    session.NoteInteraction();
    const LookupResult& word = pinned->results.at(index);
    const int request = searching;
    ReaderApp::ReaderDatabase* database = &session.Database();
    ReaderApp::DictionaryLookup* lookup = &session.Lookup();
    QPointer<LookupFlow> self(this);
    searcher.start([this, self, request, index, database, lookup, names = session.NamesIds(), expression = word.expression,
                    reading = word.reading, shown = pinned->presented.line.text] {
        const auto tell = [&](const QList<ReaderApp::EarlierLine>& lines, bool done) {
            QMetaObject::invokeMethod(
                self,
                [self, request, index, lines, done] {
                    if (!self || request != self->searching) {
                        return;
                    }
                    const MediaCapture* media = ReaderSession::Instance().KeptMedia();
                    const QDate today = QDate::currentDate();
                    QJsonArray out;
                    for (const ReaderApp::EarlierLine& line : lines) {
                        self->earlier_games.insert(line.id, line.game);
                        const QDateTime when = QDateTime::fromMSecsSinceEpoch(line.timestamp);
                        const QString form = when.date() == today ? QStringLiteral("HH:mm")
                                             : when.date().year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy");
                        out.append(QJsonObject{{QStringLiteral("id"), QString::number(line.id)},
                                               {QStringLiteral("who"), line.speaker},
                                               {QStringLiteral("where"), line.title},
                                               {QStringLiteral("when"), QLocale().toString(when, form)},
                                               {QStringLiteral("before"), line.before},
                                               {QStringLiteral("word"), line.word},
                                               {QStringLiteral("after"), line.after},
                                               {QStringLiteral("play"), media != nullptr && media->HasKeptClip(line.id)}});
                    }
                    self->popup->Earlier(index, out, done);
                },
                Qt::QueuedConnection);
        };
        QElapsedTimer since;
        since.start();
        qint64 read = 0;
        int found = 0;
        try {
            read = ReaderApp::FindEarlierLines(*database, *lookup,
                                               {expression, reading, shown, [&names](const QString& game) { return names.value(game, game); },
                                                [this, request] { return request != searching; },
                                                [&](const ReaderApp::EarlierLine& line) {
                                                    ++found;
                                                    tell({line}, false);
                                                }});
        } catch (const std::exception& error) {
            LOG_ERROR(Frontend, "[Reader] Looking for earlier lines failed: {}", error.what());
        }
        LOG_INFO(Frontend, "[Reader] Earlier lines: {} found in {} ms, {} looked through", found, since.elapsed(), read);
        tell({}, true);
    });
}

void LookupFlow::StopEarlier() {
    ++searching;
    earlier_games.clear();
    if (earlier_playing >= 0) {
        if (MediaCapture* media = ReaderSession::Instance().KeptMedia()) {
            media->StopPlaying();
        }
        earlier_playing = -1;
    }
}

void LookupFlow::PlayEarlier(qint64 id) {
    MediaCapture* media = ReaderSession::Instance().KeptMedia();
    if (media == nullptr || !earlier_games.contains(id)) {
        return;
    }
    KeepOpen();
    if (media->IsPlaying() && earlier_playing == id) {
        media->StopPlaying();
        earlier_playing = -1;
        popup->LinePlaying(-1);
        return;
    }
    media->StopPlaying(); // before this one is noted: the end of the last is told at once
    earlier_playing = id;
    popup->LinePlaying(id);
    QPointer<LookupFlow> self(this);
    disconnect(earlier_end);
    earlier_end = connect(media, &MediaCapture::PlayingEnded, this, [this, id] {
        if (earlier_playing == id) {
            earlier_playing = -1;
            popup->LinePlaying(-1);
        }
    });
    media->PlayLine(id, -1, std::nullopt, [self, id](MediaCapture::Played played) {
        if (!self || self->earlier_playing != id || played == MediaCapture::Played::Yes) {
            return;
        }
        self->earlier_playing = -1;
        self->popup->LinePlaying(-1);
        if (self->notify) {
            self->notify(played == MediaCapture::Played::NoAudio ? tr("No audio kept for this line") : tr("Couldn't play the line: no sound device"));
        }
    });
}

void LookupFlow::Back(int to) {
    if (!pinned || trail.isEmpty()) {
        return;
    }
    const int index = to >= 0 && to < trail.size() ? to : static_cast<int>(trail.size()) - 1;
    const Step& step = trail.at(index);
    LookInside(step.text, -1, step.whole, index);
}

void LookupFlow::LookInside(const QString& text, int step, bool whole, int back_to) {
    if (!pinned) {
        return;
    }
    if (step > 0) {
        CountLookup(); // the word whose meaning it was found in
    }
    auto& session = ReaderSession::Instance();
    session.NoteInteraction();
    const int request = answered = ++asked; // beside the same word
    // Apply the settings' text replacements consistently to both the game's line (when returning)
    // and nested lookups inside meanings.
    std::optional<ReaderApp::ScanText::Replaced> replaced;
    const QString rules_text = session.Settings().ScanReplacements();
    if (!rules_text.trimmed().isEmpty()) {
        if (rules_text != scan_rules_text) {
            scan_rules_text = rules_text;
            scan_rules = ReaderApp::ScanText::Parse(rules_text);
        }
    } else if (!scan_rules.isEmpty()) {
        scan_rules_text.clear();
        scan_rules.clear();
    }
    // A step back to the game's own word looks its line up again, restoring pinned->replaced.
    QString rest;
    if (text.isNull()) {
        replaced = ReaderApp::ScanText::ForLookup(pinned->presented.line, pinned->offset, scan_rules, pinned->longest);
        rest = replaced->text;
    } else {
        rest = !scan_rules.isEmpty() ? ReaderApp::ScanText::Apply(text, scan_rules).text : text;
    }
    ReaderApp::DictionaryLookup* lookup = &session.Lookup();
    ReaderApp::ReaderDatabase* database = &session.Database();
    const bool histories = session.Settings().PopupLookups() != QStringLiteral("off");
    const QString& line_game = pinned->presented.game;
    const QString game = session.NamesKeyOf(line_game.isEmpty() ? session.GameKey() : line_game);
    const ReaderApp::TextLine line = pinned->presented.line;
    const auto book = line_game.isEmpty() || line_game == session.GameKey() ? session.Voices() : nullptr;
    worker.start([this, request, text, step, whole, back_to, replaced, rest, lookup, database, histories, game, line,
                  offset = pinned->offset, longest = pinned->longest, book] {
        if (request != asked) {
            return;
        }
        QList<LookupResult> results;
        QList<ReaderApp::LookupHistory> history;
        QList<ReaderApp::VoiceCard> voiced;
        try {
            results = replaced ? lookup->LookupInLine(line, offset, *replaced, longest, 24, game) : lookup->Lookup(rest, 24, game);
            if (whole && !text.isNull()) {
                results = ReaderApp::DictionaryLookup::FilterWholeMatch(results, rest);
            }
            if (histories) {
                for (const LookupResult& result : results) {
                    history.append(database->Lookups(result.expression, result.reading));
                }
            }
            voiced = VoicesIn(results, book, *database);
        } catch (const std::exception& error) {
            LOG_ERROR(Frontend, "[Reader] Lookup failed: {}", error.what());
        }
        QMetaObject::invokeMethod(
            this,
            [this, request, text, step, whole, back_to, replaced, results, history, voiced] {
                OnInsideDone(request, text, step, whole, back_to, replaced, results, history, voiced);
            },
            Qt::QueuedConnection);
    });
}

void LookupFlow::OnInsideDone(int request, const QString& text, int step, bool whole, int back_to,
                              const std::optional<ReaderApp::ScanText::Replaced>& replaced,
                              const QList<LookupResult>& results,
                              const QList<ReaderApp::LookupHistory>& history,
                              const QList<ReaderApp::VoiceCard>& voiced) {
    if (request != asked || !pinned || results.isEmpty()) {
        return; // nothing under the click: the popup and trail stay as they are
    }
    ++token;
    StopEarlier();
    if (step > 0) {
        trail.append(Step{shown_word, inside_text, inside_whole});
    } else if (back_to >= 0 && back_to <= trail.size()) {
        trail.resize(back_to);
    }
    inside_text = text;
    inside_whole = whole;
    shown_word = results.first().expression;
    // A card of a word found inside a meaning keeps the game's line, with the game's own word
    // marked in it.
    const int root_last = text.isNull() ? -1 : (pinned->root_last >= 0 ? pinned->root_last : word_last);
    Pinned next{pinned->presented, pinned->offset, results, {}};
    next.root_last = root_last;
    next.longest = pinned->longest;
    next.replaced = text.isNull() ? replaced : std::nullopt;
    pinned = next;
    auto& settings = ReaderSession::Instance().Settings();
    QStringList words;
    for (const Step& one : trail) {
        words.append(one.word);
    }
    popup->SetTrail(words, shown_word);
    SetVoices(voiced);
    popup->ShowResults(results, history, settings.PopupLookups() == QStringLiteral("where"));
    AskAnki();
    count_timer.start(CountAfterMs);
    hide_timer.stop();
}

void LookupFlow::Keep(const QString& kept_as, const QList<LookupResult>& results) {
    qsizetype bytes = 256;
    for (const LookupResult& result : results) {
        for (const ReaderApp::TermEntry& entry : result.entries) {
            bytes += 2 * entry.glossary_json.size() + 256;
            for (auto it = entry.media.cbegin(); it != entry.media.cend(); ++it) {
                bytes += 2 * it.value().size();
            }
        }
    }
    QMutexLocker lock(&hover_mutex);
    hovers.insert(kept_as, new QList<LookupResult>(results), static_cast<int>(std::min<qsizetype>(bytes, 1 << 30)));
}

void LookupFlow::OnLookupDone(int request, const PresentedLine& presented, int offset, bool quiet,
                              bool has_dictionaries, bool all_off, const std::optional<ReaderApp::ScanText::Replaced>& replaced,
                              const QList<LookupResult>& results,
                              const QList<ReaderApp::LookupHistory>& history, int longest,
                              const QList<ReaderApp::VoiceCard>& voiced) {
    if (request != asked) {
        return;
    }
    if (quiet && has_dictionaries && results.isEmpty()) {
        // No word here: the popup about the word the pointer came from goes.
        Close();
        return;
    }
    ++token;
    StopEarlier();
    if (pinned && mark) {
        mark(pinned->presented.backlog_id, -1, -1);
    }
    pinned.reset();
    trail.clear();
    inside_text = QString();
    inside_whole = false;
    shown_word = results.isEmpty() ? QString() : results.first().expression;
    popup->SetTrail({}, {});
    word_line = presented.backlog_id;
    word_first = offset;
    word_last = offset;
    popup->SetOffersCards(true);
    SetVoices(voiced);
    auto& settings = ReaderSession::Instance().Settings();
    answered = request;
    DressPopup();
    if (!has_dictionaries) {
        popup->ShowMessage(all_off ? tr("All dictionaries are off") : tr("No dictionaries installed"), true);
    } else if (results.isEmpty()) {
        popup->ShowMessage(tr("No entry for %1").arg(presented.line.text.mid(offset, 8)), false);
    } else {
        const int length = replaced ? replaced->SourceLength(static_cast<int>(results.first().matched_text.size()))
                                    : static_cast<int>(results.first().matched_text.size());
        if (mark) {
            mark(presented.backlog_id, offset, offset + length - 1);
        }
        word_last = offset + length - 1;
        pinned = Pinned{presented, offset, results, {}};
        pinned->replaced = replaced;
        pinned->longest = longest;
        RefreshBehind(); // with the new word marked, and there by the time the popup is
        popup->SetAllowDuplicates(settings.AnkiAllowDuplicates() || settings.AnkiUpdateExisting());
        popup->SetCardCorner(LookupPopup::CornerOf(settings.CardCorner()));
        popup->SetMarkUnknown(settings.PopupMarkUnknown());
#ifdef READER_ROADMAP_FEATURES
        popup->SetEarlier(true, static_cast<bool>(open_line));
#endif
        popup->ShowResults(results, history, settings.PopupLookups() == QStringLiteral("where"));
        AskAnki();
        if (count_after == CountOnUse) {
            count_timer.stop();
        } else {
            count_timer.start(count_after);
        }
    }
    ShowWhenLaidOut();
}

void LookupFlow::DressPopup() {
    auto& settings = ReaderSession::Instance().Settings();
    popup->SetTextScale(settings.PopupScale());
    popup->SetTheme(settings.PopupTheme());
    popup->SetUserCss(settings.PopupCss());
    popup->SetLook(settings.PopupLook());
    if (popup->InLayer()) {
        PlaceInLayer(true);
    } else if (popup->IsWeb()) {
        // The page lays itself out at the popup's width: it has that width before it is shown.
        popup->resize(PopupWidth(), std::max(popup->height(), 56));
    }
}

void LookupFlow::ShowWhenLaidOut() {
    if (!popup->HasLayout()) {
        // Shown once the page has said how tall it is (LayoutChanged): no jump. A page that
        // says nothing in time does not keep the popup away.
        show_pending = true;
        QTimer::singleShot(LayoutWaitMs, this, [this, shown = token] {
            if (show_pending && shown == token) {
                show_pending = false;
                ShowNow();
            }
        });
        return;
    }
    ShowNow();
}

void LookupFlow::ShowNow() {
    Position();
    const bool was_open = popup->IsOpen();
    popup->Open();
    exit_timer.stop();
    if (pointer_inside_now) {
        // A pointer that was resting on the word when its popup came up is on it.
        pointer_inside = pointer_inside_now();
    }
    KeepOpen();
    if (!was_open) {
        emit Opened();
    }
}

int LookupFlow::PopupWidth() const {
    const int room = anchor.bounds.isValid() ? anchor.bounds.width() - 2 * Margin : popup->MaxWidth();
    return std::max(120, std::min(room, popup->MaxWidth()));
}

void LookupFlow::PlaceInLayer(bool with_results) {
    if (!anchor.owner || !anchor.bounds.isValid()) {
        return;
    }
    const auto& settings = ReaderSession::Instance().Settings();
    const QRect& bounds = anchor.bounds;
    LookupPopup::Layer place;
    place.window = QRect(anchor.owner->mapToGlobal(bounds.topLeft()), bounds.size());
    place.keep_top = anchor.keep_clear.top() - bounds.top();
    place.keep_bottom = anchor.keep_clear.bottom() + 1 - bounds.top();
    place.near_x = anchor.near_x - bounds.left();
    place.width = PopupWidth();
    place.to_entry = settings.PopupFitEntry();
    place.share = place.to_entry ? ReaderApp::ReaderSettings::PopupFitLimitPercent : settings.PopupHeightPercent();
    place.margin = Margin;
    popup->setProperty("placed_at", anchor.owner->mapTo(anchor.owner->window(), bounds.topLeft()));
    popup->PlaceInLayer(place, with_results);
}

void LookupFlow::RefreshBehind() {
    if (!over_owner || painting_behind || !anchor.owner || !anchor.bounds.isValid() || !popup->WantsBackdrop()) {
        return;
    }
    // Painted small, as the game's picture is taken; blurred and packed away from the window's thread.
    const QRect bounds = anchor.bounds;
    const double scale = std::min(1.0, 480.0 / bounds.width());
    QImage picture((QSizeF(bounds.size()) * scale).toSize().expandedTo(QSize(1, 1)), QImage::Format_RGB32);
    picture.fill(Qt::black);
    {
        QPainter painter(&picture);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.scale(scale, scale);
        painting_behind = true;
        anchor.owner->render(&painter, QPoint(0, 0), QRegion(bounds), QWidget::DrawChildren);
        painting_behind = false;
    }
    const QRectF where(anchor.owner->mapToGlobal(bounds.topLeft()), QSizeF(bounds.size()));
    QThreadPool::globalInstance()->start([self = QPointer<LookupFlow>(this), picture, scale, where, asked_for = ++behind_asked] {
        const QImage blurred = ReaderApp::Blurred(picture, 8.0 * scale);
        const QByteArray packed = LookupPopup::EncodePicture(blurred);
        QMetaObject::invokeMethod(qApp, [self, blurred, packed, where, asked_for] {
            if (!self || self->behind_asked != asked_for || !self->popup || !self->popup->WantsBackdrop()) {
                return;
            }
            if (self->popup->InLayer()) {
                self->popup->SetPictureBehind(packed, where);
            } else {
                self->popup->SetBackdrop(ReaderApp::PartUnder(blurred, where, self->popup->geometry()));
            }
        });
    });
}

void LookupFlow::Position() {
    if (!anchor.owner || !anchor.bounds.isValid()) {
        return;
    }
    if (popup->InLayer()) {
        // The page places its box by the same rules (popup.js, placeFor). While a word is still
        // being looked up the anchor is that word's already, and the box stays at the one shown.
        if (answered == asked) {
            PlaceInLayer(false);
        }
        return;
    }
    // Above what it keeps clear of (the word's row) if it fits there, else below, else on the side with more room and only
    // as tall as that room. It is only as large as its content.
    const QRect& bounds = anchor.bounds;
    auto& settings = ReaderSession::Instance().Settings();
    const int widest = PopupWidth();
    const int above = anchor.keep_clear.top() - bounds.top() - 2 * Margin;
    const int below = bounds.bottom() - anchor.keep_clear.bottom() - 2 * Margin;
    const auto fit = [this, widest](int tallest) { return popup->Fit(widest, std::max(tallest, 56)); };
    // As tall as the entry in hand (the default), else as its content up to the height set; and
    // in either case never so short that the definition's first lines are out of sight.
    const bool to_entry = settings.PopupFitEntry() && popup->IsPage(); // the classic popup keeps the height set
    popup->SetFitEntry(to_entry);
    const int share = to_entry ? ReaderApp::ReaderSettings::PopupFitLimitPercent : settings.PopupHeightPercent();
    QSize size = fit(std::min(std::max(bounds.height() * share / 100, popup->Need()),
                              std::max(above, below)));
    const bool goes_above = size.height() <= above || above >= below;
    popup->SetAnchorBottom(goes_above);
    const int room = goes_above ? above : below;
    if (size.height() > room) {
        size = fit(room);
    }
    const int left = std::clamp(anchor.near_x - 10, bounds.left() + Margin,
                                std::max(bounds.left() + Margin,
                                         bounds.right() - Margin - size.width()));
    const int top = goes_above
                        ? std::max(anchor.keep_clear.top() - Margin - size.height(),
                                   bounds.top() + Margin)
                        : std::min(anchor.keep_clear.bottom() + Margin,
                                   std::max(bounds.top() + Margin,
                                            bounds.bottom() - Margin - size.height()));
    // Where it was put, for the development channel's pictures: a stand-in screen places a
    // window where it likes.
    popup->setProperty("placed_at", anchor.owner->mapTo(anchor.owner->window(), QPoint(left, top)));
    const QRect placed(anchor.owner->mapToGlobal(QPoint(left, top)), size);
    if (popup->geometry() != placed) {
        popup->setGeometry(placed);
        RefreshBehind(); // the part under the popup is another one
    }
}

void LookupFlow::Reposition(const Anchor& beside) {
    anchor = beside;
    if (popup->IsOpen()) {
        Position();
    }
    PlaceQuestion();
}

// ---- The question about a card's audio ----

void LookupFlow::Ask(const MediaCapture::Clip& clip, Miner::AudioAnswer answer) {
    asking.append(Asked{clip, std::move(answer)});
    if (asking.size() == 1) {
        ShowQuestion();
    }
}

void LookupFlow::ShowQuestion() {
    // A word's card asked from a popup the page draws: the question in the popup, in its look,
    // in the place of that word's buttons.
    asking_on_page = popup->IsWeb() && popup->IsOpen() && asking_index >= 0;
    if (asking_on_page) {
        popup->AskOnPage(asking_index);
        return;
    }
    prompt->Prepare(ReaderSession::Instance().Settings().PopupScale());
    PlaceQuestion();
    prompt->show();
    prompt->raise();
}

/**
 * Beside the popup the card was asked from, on the side away from the text the popup belongs
 * to, with its right edge at the popup's; over the popup's own edge where there is no room
 * beside it. In the middle when there is no popup.
 */
void LookupFlow::PlaceQuestion() {
    if (asking.isEmpty() || !prompt || asking_on_page) {
        return;
    }
    QWidget* owner = anchor.owner ? anchor.owner : home.data();
    if (!owner) {
        return;
    }
    const QRect bounds(owner->mapToGlobal(QPoint(0, 0)), owner->size());
    const QSize size = prompt->sizeHint();
    int left = bounds.center().x() - size.width() / 2;
    int top = bounds.center().y() - size.height() / 2;
    const QRect plus = asking_index >= 0 && popup->IsOpen() ? popup->AddBox(asking_index) : QRect();
    if (plus.isValid()) {
        // Over the plus that asked for the card, on the popup itself: no gap to cross, nothing
        // of the game's text on the way, and the answers right where the pointer is.
        const QPoint at = popup->mapToGlobal(plus.topLeft());
        left = at.x() - prompt->contentsMargins().left() - 8;
        top = at.y() + plus.height() / 2 - size.height() / 2;
    } else if (popup->IsOpen()) {
        const QRect box = popup->Box();
        left = box.right() + 1 - size.width();
        const bool popup_above_text =
            !anchor.owner ||
            box.top() < anchor.owner->mapToGlobal(anchor.keep_clear.topLeft()).y();
        if (popup_above_text) {
            const int above = box.top() - Margin - size.height();
            top = above >= bounds.top() + Margin ? above : box.top();
        } else {
            const int below = box.bottom() + 1 + Margin;
            top = below + size.height() <= bounds.bottom() - Margin
                      ? below
                      : box.bottom() + 1 - size.height();
        }
    }
    left = std::clamp(left, bounds.left() + Margin,
                      std::max(bounds.left() + Margin, bounds.right() - Margin - size.width()));
    top = std::clamp(top, bounds.top() + Margin,
                     std::max(bounds.top() + Margin, bounds.bottom() - Margin - size.height()));
    prompt->move(left, top);
}

void LookupFlow::AnswerQuestion(std::optional<bool> keep) {
    if (asking.isEmpty()) {
        return;
    }
    player.Stop();
    const Asked asked = asking.takeFirst();
    if (asking_on_page) {
        asking_on_page = false;
        popup->AskDone();
    }
    prompt->hide();
    asked.answer(keep);
    if (!asking.isEmpty()) {
        ShowQuestion();
    }
}

void LookupFlow::CancelQuestions() {
    while (!asking.isEmpty()) {
        AnswerQuestion(std::nullopt);
    }
}

void LookupFlow::Close() {
    if (asking_on_page) {
        // The question goes with the popup it stood in: the card is not made.
        CancelQuestions();
    }
    ++token;
    StopEarlier();
    answered = ++asked;
    if (pinned && mark) {
        mark(pinned->presented.backlog_id, -1, -1);
    }
    pinned.reset();
    trail.clear();
    inside_text = QString();
    inside_whole = false;
    popup->SetTrail({}, {});
    word_line = -1;
    word_first = -1;
    word_last = -1;
    hide_timer.stop();
    exit_timer.stop();
    count_timer.stop();
    show_pending = false;
    const bool was_open = popup->IsOpen();
    popup->Dismiss();
    if (was_open) {
        emit Closed();
    }
}

/**
 * Finds out which of the results Anki has already: at once from this computer's copy of the
 * deck, where it can tell (a turning ring where it cannot), then from Anki, for all of them
 * in one request. Their boxes turn into open books; where Anki does not answer, the plus
 * shows that it is away.
 */
void LookupFlow::AskAnki() {
    if (!pinned) {
        return;
    }
    using State = LookupPopup::CardState;
    using Answer = ReaderApp::AnkiIndex::Answer;
    const int request = token;
    bool set_up = false;
    for (int index = 0; index < pinned->results.size(); ++index) {
        const LookupResult& result = pinned->results.at(index);
        const int last = pinned->root_last >= 0 ? pinned->root_last
                                                 : pinned->offset + pinned->LineLength(result.matched_text.size()) - 1;
        const Miner::Known known = miner.KnownNow(pinned->presented, result, pinned->offset, last);
        if (!known.set_up) {
            // No card can be made: the plus says why when it is pressed.
            return;
        }
        set_up = true;
        if (known.answer == Answer::Present) {
            pinned->notes.insert(index, known.notes);
        }
        popup->SetUnknown(index, known.answer == Answer::Absent);
        popup->SetCardState(index, known.answer == Answer::Present  ? State::InDeck
                                   : known.answer == Answer::Absent ? State::Add
                                                                    : State::Checking);
    }
    if (!set_up) {
        return;
    }
    miner.Confirm(pinned->presented, pinned->results, pinned->offset,
                  [this, request](const Miner::Confirmed& confirmed) {
                      // The popup may show other words by now; those were asked about
                      // separately.
                      if (request != token || !pinned) {
                          return;
                      }
                      for (int index = 0; index < pinned->results.size(); ++index) {
                          const State now = popup->GetCardState(index);
                          if (now == State::Working || sending.contains(SendingKey(request, index))) {
                              continue;
                          }
                          if (!confirmed.reached) {
                              if (now != State::InDeck) {
                                  popup->SetCardState(index, State::Away);
                              }
                              continue;
                          }
                          const auto& found = confirmed.notes.value(index);
                          if (!found) {
                              if (now == State::Checking) {
                                  popup->SetCardState(index, State::Add);
                              }
                          } else if (found->isEmpty()) {
                              pinned->notes.remove(index);
                              popup->SetCardState(index, State::Add);
                              popup->SetUnknown(index, true);
                          } else {
                              pinned->notes.insert(index, *found);
                              popup->SetCardState(index, State::InDeck);
                              popup->SetUnknown(index, false);
                          }
                      }
                  },
                  pinned->root_last);
}

void LookupFlow::CountLookup() {
    if (!pinned || pinned->counted || pinned->results.isEmpty()) {
        return;
    }
    pinned->counted = true;
    const LookupResult& word = pinned->results.first();
    if (pinned->root_last < 0 && pinned->presented.backlog_id >= 0 && pinned->presented.joined.isEmpty()) {
        ReaderSession::Instance().NoteLookedUp(pinned->presented.backlog_id,
                                               {pinned->offset, pinned->offset + pinned->LineLength(word.matched_text.size()) - 1, word.expression, word.reading});
    }
    // Once a line, by the line's own text (ReaderDatabase::CountLookupOnce): a line shown again
    // has another number in the backlog, and the backlog's window looks words up by itself.
    auto& session = ReaderSession::Instance();
    ReaderApp::ReaderDatabase* database = &session.Database();
    worker.start([database, expression = word.expression, reading = word.reading, line = pinned->presented.line.text,
                  game = pinned->presented.game.isEmpty() ? session.GameKey() : pinned->presented.game, now = QDateTime::currentMSecsSinceEpoch()] {
        try {
            database->CountLookupOnce(expression, reading, game, line, now);
        } catch (const std::exception& error) {
            LOG_WARNING(Frontend, "[Reader] Could not count a lookup: {}", error.what());
        }
    });
}

void LookupFlow::Mine(int index, std::optional<bool> audio, const QList<int>& entries) {
    if (!pinned || index < 0 || index >= pinned->results.size()) {
        return;
    }
    const int request = token;
    const qint64 key = SendingKey(request, index);
    LookupPopup::CardState before = popup->GetCardState(index);
    if (before == LookupPopup::CardState::Working || sending.contains(key)) {
        return;
    }
    if (before == LookupPopup::CardState::Checking || before == LookupPopup::CardState::Away) {
        // Making the card finds out what Anki has; a card that fails leaves the plus.
        before = LookupPopup::CardState::Add;
    }
    const bool unknown_before = popup->IsUnknown(index);
    popup->SetCardState(index, LookupPopup::CardState::Working);
    CountLookup();
    const LookupResult& result = pinned->results.at(index);
    const int last = pinned->root_last >= 0 ? pinned->root_last
                                             : pinned->offset + pinned->LineLength(result.matched_text.size()) - 1;
    asking_index = index; // the question about its audio comes up over its plus
    const auto handed_over = std::make_shared<bool>(false);
    miner.Mine(pinned->presented, entries.isEmpty() ? result : ReaderApp::CardBuilder::Pick(result, entries),
               pinned->offset, last,
               [this](const MediaCapture::Clip& clip, Miner::AudioAnswer answer) {
                   Ask(clip, std::move(answer));
               },
               [this, request, key, index, before, unknown_before, presented = pinned->presented, result, handed_over,
                first = pinned->offset, length = last - pinned->offset + 1](const Miner::Outcome& outcome) {
                   sending.remove(key);
                   Report(outcome);
                   if (*handed_over && outcome.kind == Miner::Outcome::Kind::Failed && card_of_word) {
                       card_of_word(presented, first, false);
                   }
                   if (outcome.kind == Miner::Outcome::Kind::Added) {
                       ReaderSession::Instance().PublishCard(presented, result,
                                                             outcome.notes.value(0), outcome.picture, first, length);
                   }
                   if (request != token || !pinned) {
                       return;
                   }
                   using Kind = Miner::Outcome::Kind;
                   if (outcome.kind == Kind::Added) {
                       pinned->notes[index].append(outcome.notes);
                   } else if (outcome.kind == Kind::Exists || outcome.kind == Kind::Updated) {
                       pinned->notes.insert(index, outcome.notes);
                   }
                   // A queued card reaches Anki later: the word stays marked, so that it is not
                   // queued twice.
                   const bool known = outcome.kind == Kind::Added || outcome.kind == Kind::Exists ||
                                      outcome.kind == Kind::Updated || outcome.kind == Kind::Queued;
                   popup->SetCardState(index, known ? LookupPopup::CardState::InDeck : before);
                   popup->SetUnknown(index, known ? false : unknown_before);
               },
               audio,
               [this, request, key, index, handed_over, presented = pinned->presented, first = pinned->offset] {
                   *handed_over = true;
                   if (card_of_word) {
                       card_of_word(presented, first, true);
                   }
                   // The card is complete and on its way: the word shows as in the deck at once.
                   // Should Anki refuse it, the callback above puts the plus back.
                   if (request != token || !pinned) {
                       return;
                   }
                   sending.insert(key);
                   popup->SetCardState(index, LookupPopup::CardState::InDeck);
                   popup->SetUnknown(index, false);
               });
}

void LookupFlow::MineSentence(const PresentedLine& presented) {
    asking_index = -1;
    miner.Mine(presented, std::nullopt, -1, -1,
               [this](const MediaCapture::Clip& clip, Miner::AudioAnswer answer) {
                   Ask(clip, std::move(answer));
               },
               [this, presented](const Miner::Outcome& outcome) {
                   Report(outcome);
                   if (outcome.kind == Miner::Outcome::Kind::Added) {
                       ReaderSession::Instance().PublishCard(presented, std::nullopt,
                                                             outcome.notes.value(0), outcome.picture);
                   }
               });
}

void LookupFlow::ShowNotes(int index) {
    if (!pinned) {
        return;
    }
    const QList<qint64> known = pinned->notes.value(index);
    if (known.isEmpty()) {
        return;
    }
    CountLookup();
    miner.ShowNotes(known, [this](const QString& failure) {
        if (!failure.isEmpty() && notify) {
            notify(tr("Couldn't open note in Anki: %1").arg(failure));
        }
    });
}

void LookupFlow::UndoLast() {
    miner.Undo([this](bool undone, const QString& failure) {
        if (undone) {
            emit ReaderSession::Instance().CardUndone();
            // An open popup may still show the removed card's button, here or in another window.
            for (LookupFlow* flow : std::as_const(Flows())) {
                if (flow->pinned) {
                    flow->pinned->notes.clear();
                    flow->AskAnki();
                }
            }
        }
        if (!notify) {
            return;
        }
        notify(undone ? tr("Card removed")
                      : failure.isEmpty() ? tr("No card to undo") : tr("Couldn't remove card: %1").arg(failure));
    });
}

bool LookupFlow::MineShown() {
    if (!pinned || word_first < 0) {
        return false;
    }
    Mine(0);
    return true;
}

bool LookupFlow::CopyFromOpen() {
    for (LookupFlow* flow : Flows()) {
        if (!flow->IsOpen()) {
            continue;
        }
        flow->KeepOpen();
        if (!flow->popup->CopyChosen() && !flow->shown_word.isEmpty()) {
            flow->Copied(flow->shown_word);
        }
        return true;
    }
    return false;
}

void LookupFlow::Copied(const QString& text) {
    auto* data = new QMimeData;
    data->setText(text);
    data->setData(QLatin1String(CopiedFormat), QByteArrayLiteral("1"));
    QGuiApplication::clipboard()->setMimeData(data);
    if (notify) {
        notify(tr("Copied"));
    }
}

void LookupFlow::Report(const Miner::Outcome& outcome) {
    if (!notify) {
        return;
    }
    const QString note = outcome.note.isEmpty() ? QString() : QStringLiteral(". ") + outcome.note;
    switch (outcome.kind) {
    case Miner::Outcome::Kind::Added:
        notify((outcome.deck.isEmpty() ? tr("Card added") : tr("Card added to %1").arg(outcome.deck)) + note);
        break;
    case Miner::Outcome::Kind::Exists:
        notify(tr("Already in Anki"));
        break;
    case Miner::Outcome::Kind::Updated:
        notify(tr("Card updated") + note);
        break;
    case Miner::Outcome::Kind::Failed:
        notify(outcome.says_all ? outcome.message : tr("Couldn't add card: %1").arg(outcome.message));
        break;
    case Miner::Outcome::Kind::Queued:
        notify(tr("Anki not reachable. Card saved for later") + note);
        break;
    case Miner::Outcome::Kind::Cancelled:
        break; // cancelled: no notification needed
    }
}

} // namespace ReaderUi
