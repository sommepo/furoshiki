// SPDX-FileCopyrightText: Flycast Reader fork contributors (from the Flycast Reader fork)
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>
#include <QDateTime>
#include <QEvent>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>
#include "reader/desktop/word_audio.h"
#include "reader/qt/host.h"
#include "reader/qt/lookup_flow.h"
#include "reader/qt/reader_session.h"

namespace ReaderUi {

using ReaderApp::LookupResult;
using ReaderApp::PresentedLine;

namespace {
constexpr int Margin = 6;
} // namespace

LookupFlow::LookupFlow(QWidget* popup_parent)
    : popup{new LookupPopup(popup_parent)}, prompt{new AudioPrompt(popup_parent)},
      home{popup_parent} {
    worker.setMaxThreadCount(1);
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
        } else if (popup->isVisible()) {
            Position();
        }
    });
    count_timer.setSingleShot(true);
    count_timer.setInterval(CountAfterMs);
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
    connect(popup, &LookupPopup::BackRequested, this, &LookupFlow::Back);
    connect(popup, &LookupPopup::SayRequested, this, &LookupFlow::Say);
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
    connect(popup, &LookupPopup::AddRequested, this, [this](int index, int audio) {
        // The page's two pluses: -1 as the settings say, 0 without the line's audio, 1 with it.
        Mine(index, audio < 0 ? std::nullopt : std::optional<bool>(audio == 1));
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
    worker.waitForDone();
    // What still waits for an answer is dropped: nobody is left to hear how it ended.
    asking.clear();
    player.Stop();
    delete prompt.data();
    delete popup.data();
}

bool LookupFlow::IsOpen() const {
    return popup->isVisible();
}

bool LookupFlow::OnPad(PadKey key) {
    if (!IsOpen()) {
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
        CountLookup();
        popup->PadAdd(key == PadKey::CardWithAudio);
        break;
    case PadKey::ToggleMore:
        popup->PadToggleMore();
        break;
    case PadKey::Close:
        Close();
        break;
    case PadKey::Say:
        popup->PadSay();
        break;
    }
    return true;
}

void LookupFlow::PadScroll(float y) {
    if (!IsOpen() || std::abs(y) < 0.25F) {
        return;
    }
    // Further over, faster: the square of how far the stick is pushed (as on Android).
    KeepOpen();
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
    const bool was_open = popup->isVisible();
    popup->setParent(parent, popup->windowFlags());
    if (was_open) {
        popup->show();
    }
    const bool was_asking = prompt->isVisible();
    prompt->setParent(parent, prompt->windowFlags());
    if (was_asking) {
        prompt->show();
    }
}

int LookupFlow::NotInAnki(const PresentedLine& presented, const LookupResult& word, int first,
                          int last) {
    const Miner::Known known = miner.KnownNow(presented, word, first, last);
    if (!known.set_up) {
        return -1;
    }
    // With the reviews threshold on, a card not reviewed that often is still to learn.
    const bool weak = known.answer == ReaderApp::AnkiIndex::Answer::Present && known.reviewed == false;
    return known.answer == ReaderApp::AnkiIndex::Answer::Absent || weak ? 1 : 0;
}

void LookupFlow::Lookup(const PresentedLine& presented, int offset, const Anchor& beside,
                        bool quiet, int longest) {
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
    // The line's breaks and the settings' text replacements change what is looked up, never the
    // line (scan_text.h): a word wrapped onto the next row is found whole.
    const QString rules_text = session.Settings().ScanReplacements();
    if (rules_text != scan_rules_text) {
        scan_rules_text = rules_text;
        scan_rules = rules_text.trimmed().isEmpty() ? QList<ReaderApp::ScanText::Rule>{} : ReaderApp::ScanText::Parse(rules_text);
    }
    const std::optional<ReaderApp::ScanText::Replaced> replaced =
        ReaderApp::ScanText::ForLookup(longest > 0 ? text.mid(offset, longest) : text.mid(offset), scan_rules);
    const QString rest = replaced->text;
    anchor = beside;
    ReaderApp::DictionaryDatabase* dictionaries = &session.Dictionaries();
    ReaderApp::DictionaryLookup* lookup = &session.Lookup();
    ReaderApp::ReaderDatabase* database = &session.Database();
    const bool histories = session.Settings().PopupLookups() != QStringLiteral("off");
    // The running game's names dictionaries are used, and first (DictionaryLookup::Lookup).
    const QString game = session.NamesKey();
    worker.start([this, request, presented, offset, quiet, rest, dictionaries, lookup, database,
                  histories, game, replaced] {
        if (request != asked) {
            return; // the pointer has gone on to another word since
        }
        bool has_dictionaries = false;
        QList<LookupResult> results;
        QList<ReaderApp::LookupHistory> history;
        QString kept_as;
        try {
            has_dictionaries = dictionaries->HasEnabledDictionaries();
            if (has_dictionaries) {
                kept_as = QString::number(dictionaries->Changes()) + u'\n' + game + u'\n' + rest;
                bool known = false;
                {
                    QMutexLocker lock(&hover_mutex);
                    if (const QList<LookupResult>* found = hovers.object(kept_as)) {
                        results = *found;
                        known = true;
                    }
                }
                if (!known) {
                    results = lookup->Lookup(rest, 24, game);
                    if (!results.isEmpty()) {
                        Keep(kept_as, results);
                    }
                }
            }
            if (histories) {
                for (const LookupResult& result : results) {
                    history.append(database->Lookups(result.expression, result.reading));
                }
            }
        } catch (const std::exception& error) {
            LOG_ERROR(Frontend, "[Reader] Lookup failed: {}", error.what());
        }
        QMetaObject::invokeMethod(
            this,
            [this, request, presented, offset, quiet, has_dictionaries, replaced, results, history] {
                OnLookupDone(request, presented, offset, quiet, has_dictionaries, replaced, results,
                             history);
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
    auto& session = ReaderSession::Instance();
    session.NoteInteraction();
    const int request = ++asked;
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
        replaced = ReaderApp::ScanText::ForLookup(pinned->presented.line.text.mid(pinned->offset), scan_rules);
        rest = replaced->text;
    } else {
        rest = !scan_rules.isEmpty() ? ReaderApp::ScanText::Apply(text, scan_rules).text : text;
    }
    ReaderApp::DictionaryLookup* lookup = &session.Lookup();
    ReaderApp::ReaderDatabase* database = &session.Database();
    const bool histories = session.Settings().PopupLookups() != QStringLiteral("off");
    const QString game = session.NamesKey();
    worker.start([this, request, text, step, whole, back_to, replaced, rest, lookup, database, histories, game] {
        if (request != asked) {
            return;
        }
        QList<LookupResult> results;
        QList<ReaderApp::LookupHistory> history;
        try {
            results = lookup->Lookup(rest, 24, game);
            if (whole && !text.isNull()) {
                results = ReaderApp::DictionaryLookup::FilterWholeMatch(results, rest);
            }
            if (histories) {
                for (const LookupResult& result : results) {
                    history.append(database->Lookups(result.expression, result.reading));
                }
            }
        } catch (const std::exception& error) {
            LOG_ERROR(Frontend, "[Reader] Lookup failed: {}", error.what());
        }
        QMetaObject::invokeMethod(
            this,
            [this, request, text, step, whole, back_to, replaced, results, history] {
                OnInsideDone(request, text, step, whole, back_to, replaced, results, history);
            },
            Qt::QueuedConnection);
    });
}

void LookupFlow::OnInsideDone(int request, const QString& text, int step, bool whole, int back_to,
                              const std::optional<ReaderApp::ScanText::Replaced>& replaced,
                              const QList<LookupResult>& results,
                              const QList<ReaderApp::LookupHistory>& history) {
    if (request != asked || !pinned || results.isEmpty()) {
        return; // nothing under the click: the popup and trail stay as they are
    }
    ++token;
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
    next.replaced = text.isNull() ? replaced : std::nullopt;
    pinned = next;
    auto& settings = ReaderSession::Instance().Settings();
    QStringList words;
    for (const Step& one : trail) {
        words.append(one.word);
    }
    popup->SetTrail(words, shown_word);
    popup->ShowResults(results, history, settings.PopupLookups() == QStringLiteral("where"));
    AskAnki();
    count_timer.start();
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
                              bool has_dictionaries, const std::optional<ReaderApp::ScanText::Replaced>& replaced,
                              const QList<LookupResult>& results,
                              const QList<ReaderApp::LookupHistory>& history) {
    if (request != asked) {
        return;
    }
    if (quiet && has_dictionaries && results.isEmpty()) {
        // No word here: the popup about the word the pointer came from goes.
        Close();
        return;
    }
    ++token;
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
    auto& settings = ReaderSession::Instance().Settings();
    popup->SetTextScale(settings.PopupScale());
    popup->SetTheme(settings.PopupTheme());
    popup->SetUserCss(settings.PopupCss());
    popup->SetLook(settings.PopupLook());
    if (popup->IsWeb()) {
        // The page lays itself out at the popup's width: it has that width before it is shown.
        popup->resize(PopupWidth(), std::max(popup->height(), 56));
    }
    if (!has_dictionaries) {
        popup->ShowMessage(tr("No dictionaries installed"), true);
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
        popup->SetAllowDuplicates(settings.AnkiAllowDuplicates() || settings.AnkiUpdateExisting());
        popup->SetCardCorner(LookupPopup::CornerOf(settings.CardCorner()));
        popup->SetMarkUnknown(settings.PopupMarkUnknown());
        popup->ShowResults(results, history, settings.PopupLookups() == QStringLiteral("where"));
        AskAnki();
        count_timer.start();
    }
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
    const bool was_open = popup->isVisible();
    popup->show();
    popup->update();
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

void LookupFlow::Position() {
    if (!anchor.owner || !anchor.bounds.isValid()) {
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
    popup->setGeometry(QRect(anchor.owner->mapToGlobal(QPoint(left, top)), size));
}

void LookupFlow::Reposition(const Anchor& beside) {
    anchor = beside;
    if (popup->isVisible()) {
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
    asking_on_page = popup->IsWeb() && popup->isVisible() && asking_index >= 0;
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
    const QRect plus = asking_index >= 0 && popup->isVisible() ? popup->AddBox(asking_index) : QRect();
    if (plus.isValid()) {
        // Over the plus that asked for the card, on the popup itself: no gap to cross, nothing
        // of the game's text on the way, and the answers right where the pointer is.
        const QPoint at = popup->mapToGlobal(plus.topLeft());
        left = at.x() - prompt->contentsMargins().left() - 8;
        top = at.y() + plus.height() / 2 - size.height() / 2;
    } else if (popup->isVisible()) {
        const QRect box = popup->geometry();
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
    ++asked;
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
    const bool was_open = popup->isVisible();
    popup->hide();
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
    // Once a line, by the line's own text (ReaderDatabase::CountLookupOnce): a line shown again
    // has another number in the backlog, and the backlog's window looks words up by itself.
    auto& session = ReaderSession::Instance();
    ReaderApp::ReaderDatabase* database = &session.Database();
    worker.start([database, expression = word.expression, reading = word.reading, line = pinned->presented.line.text,
                  game = session.GameKey(), now = QDateTime::currentMSecsSinceEpoch()] {
        try {
            database->CountLookupOnce(expression, reading, game, line, now);
        } catch (const std::exception& error) {
            LOG_WARNING(Frontend, "[Reader] Could not count a lookup: {}", error.what());
        }
    });
}

void LookupFlow::Mine(int index, std::optional<bool> audio) {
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
    miner.Mine(pinned->presented, result, pinned->offset, last,
               [this](const MediaCapture::Clip& clip, Miner::AudioAnswer answer) {
                   Ask(clip, std::move(answer));
               },
               [this, request, key, index, before, unknown_before, presented = pinned->presented, result,
                first = pinned->offset, length = last - pinned->offset + 1](const Miner::Outcome& outcome) {
                   sending.remove(key);
                   Report(outcome);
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
               [this, request, key, index] {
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
        }
        if (!notify) {
            return;
        }
        notify(undone ? tr("Card removed")
                      : failure.isEmpty() ? tr("No card to undo") : tr("Couldn't remove card: %1").arg(failure));
    });
}

bool LookupFlow::MineShown() {
    if (!pinned) {
        return false;
    }
    Mine(0);
    return true;
}

void LookupFlow::Report(const Miner::Outcome& outcome) {
    if (!notify) {
        return;
    }
    switch (outcome.kind) {
    case Miner::Outcome::Kind::Added:
        notify(tr("Card added"));
        break;
    case Miner::Outcome::Kind::Exists:
        notify(tr("Already in Anki"));
        break;
    case Miner::Outcome::Kind::Updated:
        notify(tr("Card updated"));
        break;
    case Miner::Outcome::Kind::Failed:
        notify(tr("Couldn't add card: %1").arg(outcome.message));
        break;
    case Miner::Outcome::Kind::Queued:
        notify(tr("Anki not reachable. Card saved for later"));
        break;
    case Miner::Outcome::Kind::Cancelled:
        break; // cancelled: no notification needed
    }
}

} // namespace ReaderUi
