// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "often_words.h"

#include <algorithm>

#include "home_window.h"
#include "reader/desktop/names.h"
#include "reader/lookup/function_words.h"
#include "reader/qt/reader_session.h"

namespace Home {

namespace {

constexpr int Asked = 2000; ///< Words compared with the deck, the most looked up first
constexpr int Shown = 100;

ReaderUi::ReaderSession& Session() {
    return ReaderUi::ReaderSession::Instance();
}

QString Named(const ReaderApp::LookedUpWord& word) {
    return word.reading.isEmpty() || word.reading == word.expression ? word.expression
                                                                     : word.expression + QStringLiteral("  ") + word.reading;
}

} // namespace

OftenWords::OftenWords(HomeWindow* home_) : QObject(home_), home(home_) {
    worker.setMaxThreadCount(1);
}

OftenWords::~OftenWords() {
    stopping = true;
    worker.waitForDone();
}

bool OftenWords::IsOpen() const {
    return lines != nullptr && lines->isVisible();
}

bool OftenWords::Key(int key) {
    return IsOpen() && lines->Key(key);
}

void OftenWords::Open() {
    if (asking) {
        return;
    }
    QList<ReaderApp::LookedUpWord> words;
    try {
        words = Session().Database().OftenLookedUp(Times, Asked);
    } catch (const std::exception& error) {
        qWarning("often looked up: %s", error.what());
    }
    const QStringList ignored = Session().Settings().IgnoredWords();
    words.removeIf([&](const ReaderApp::LookedUpWord& word) {
        return ignored.contains(ReaderApp::ReaderSettings::IgnoredWord(word.expression, word.reading)) ||
               ReaderLookup::IsFunctionWord(word.expression.toStdU16String(), word.reading.toStdU16String());
    });
    if (words.isEmpty()) {
        ShowEmpty(QStringLiteral("Words appear here after you look them up %1 times.").arg(Times));
        return;
    }
    asking = true;
    home->Say(QStringLiteral("Checking Anki…"));
    miner.NotInAnki(words, [this](const std::optional<QList<ReaderApp::LookedUpWord>>& absent, const QString& problem) {
        if (!absent) {
            asking = false;
            home->Say(problem);
            return;
        }
        Sift(*absent);
    });
}

void OftenWords::Sift(const QList<ReaderApp::LookedUpWord>& absent) {
    auto& session = Session();
    // Where each was looked up, asked here: which names a game uses is the main thread's to know.
    QList<QList<std::pair<QString, int>>> places;
    try {
        for (const ReaderApp::LookedUpWord& word : absent) {
            places.append(session.Database().LookupsByGame(word.expression, word.reading));
            for (auto& place : places.last()) {
                place.first = session.NamesKeyOf(place.first);
            }
        }
    } catch (const std::exception& error) {
        qWarning("often looked up: %s", error.what());
    }
    worker.start([this, absent, places, lookup = &session.Lookup(), kinds = session.Settings().DictionaryKinds(),
                  common = session.Settings().ReadStepSkipRank()] {
        QList<ReaderApp::LookedUpWord> kept;
        try {
            for (qsizetype at = 0; at < places.size() && kept.size() < Shown && !stopping; ++at) {
                ReaderApp::LookedUpWord word = absent.at(at);
                // A word that is a name in one game counts by its lookups in the others.
                word.count = 0;
                std::optional<std::int64_t> rank;
                for (const auto& [game, times] : places.at(at)) {
                    const auto found = lookup->Lookup(word.expression, 24, game);
                    if (ReaderApp::Names::IsName(found, word.expression, word.reading, kinds)) {
                        continue;
                    }
                    word.count += times;
                    for (const ReaderApp::LookupResult& result : found) {
                        if (result.expression == word.expression && result.reading == word.reading) {
                            rank = ReaderApp::DictionaryLookup::ShownRank(result.frequencies);
                        }
                    }
                }
                if (word.count >= Times && ReaderLookup::IsWorthListing(word.expression.toStdU16String(), word.reading.toStdU16String(),
                                                                        false, rank, common)) {
                    kept.append(word);
                }
            }
        } catch (const std::exception& error) {
            qWarning("often looked up: %s", error.what());
        }
        std::ranges::stable_sort(kept, std::ranges::greater{}, &ReaderApp::LookedUpWord::count);
        QMetaObject::invokeMethod(this, [this, kept, all_there = absent.isEmpty()] {
            asking = false;
            home->Say({});
            if (!kept.isEmpty()) {
                Show(kept);
            } else {
                ShowEmpty(all_there ? QStringLiteral("Every word you look up often is in Anki.")
                                    : QStringLiteral("No words to add yet. Names and very common words are left out."));
            }
        }, Qt::QueuedConnection);
    });
}

void OftenWords::Show(const QList<ReaderApp::LookedUpWord>& words) {
    QStringList rows;
    for (const ReaderApp::LookedUpWord& word : words) {
        rows.append(Named(word) + QStringLiteral("  ·  %1 lookups").arg(word.count));
    }
    if (const qsizetype ignored = Session().Settings().IgnoredWords().size(); ignored > 0) {
        rows.append(QStringLiteral("Ignored words  ·  %1").arg(ignored));
    }
    home->Choose(QStringLiteral("Most looked up missing from Anki"), rows, [this, words](int index) {
        if (index >= 0 && index < words.size()) {
            Chosen(words[index]);
        } else if (index == words.size()) {
            ShowIgnored();
        }
    });
}

void OftenWords::ShowEmpty(const QString& note) {
    const qsizetype ignored = Session().Settings().IgnoredWords().size();
    QStringList rows;
    if (ignored > 0) {
        rows.append(QStringLiteral("Ignored words  ·  %1").arg(ignored));
    }
    rows.append(QStringLiteral("Close"));
    home->Ask(QStringLiteral("Lookup records"), rows, [this, ignored](int index) {
        if (ignored > 0 && index == 0) {
            ShowIgnored();
        }
    }, note);
}

void OftenWords::Chosen(const ReaderApp::LookedUpWord& word) {
    home->Choose(Named(word), {QStringLiteral("Show in backlog"), QStringLiteral("Ignore word")}, [this, word](int index) {
        if (index == 1) {
            AskIgnore(word);
            return;
        }
        if (index != 0) {
            return;
        }
        std::optional<ReaderApp::WordPlace> place;
        try {
            place = Session().Database().PlaceOfWord(word.expression, word.reading);
        } catch (const std::exception& error) {
            qWarning("often looked up: %s", error.what());
        }
        if (!place) {
            home->Say(QStringLiteral("%1 isn't in any backlog").arg(word.expression));
            return;
        }
        const QImage page = home->grab().toImage();
        lines = GameBacklogOverlay::OpenAt(home, home->ShelfThemeColours(home->width(), home->height()), place->game, place->query);
        lines->SetGamePicture(page, home->rect());
    });
}

void OftenWords::AskIgnore(const ReaderApp::LookedUpWord& word) {
    home->Ask(QStringLiteral("Ignore %1?").arg(word.expression), {QStringLiteral("Cancel"), QStringLiteral("Ignore word")},
              [this, word](int index) {
                  if (index == 1) {
                      Session().Settings().SetIgnored(word.expression, word.reading, true);
                      Open();
                  }
              },
              QStringLiteral("It leaves this list, and lookup mode will no longer treat it as unknown."));
}

void OftenWords::ShowIgnored() {
    // The one ignored last first.
    QList<ReaderApp::LookedUpWord> words;
    QStringList rows;
    for (const QString& each : Session().Settings().IgnoredWords()) {
        words.prepend({each.section(u'\t', 0, 0), each.section(u'\t', 1), 0});
        rows.prepend(Named(words.first()));
    }
    home->Choose(QStringLiteral("Ignored words"), rows, [this, words](int index) {
        if (index < 0 || index >= words.size()) {
            return;
        }
        home->Choose(Named(words[index]), {QStringLiteral("Stop ignoring")}, [this, word = words[index]](int chosen) {
            if (chosen == 0) {
                Session().Settings().SetIgnored(word.expression, word.reading, false);
                Open();
            }
        });
    });
}

} // namespace Home
