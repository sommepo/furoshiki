// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "anki_box.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <QClipboard>
#include <QCoreApplication>
#include <QEvent>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPointer>
#include <QTextOption>
#include <QThreadPool>
#include <QWheelEvent>
#include "reader/desktop/anki.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/dictionary.h"
#include "reader/desktop/settings.h"
#include "reader/qt/reader_media.h"
#include "reader/qt/reader_session.h"
#include "paint_util.h"

namespace Home {

namespace {

constexpr double BoxW = 880;
constexpr double BoxH = 620;
constexpr double Edge = 28;      ///< The box's margin at the left and the right
constexpr double ValueLeft = 150; ///< Where a row's value begins
constexpr double RowTall = 26;
constexpr double ListTop = 172;
constexpr double ContentLeft = 250; ///< A field's content, right of its name
constexpr double MenuW = 620;
constexpr double MenuRowTall = 24;

/// A small triangle that says a list opens (down) or a part does (right).
void Arrow(QPainter& p, const QPointF& centre, bool down, const QColor& colour) {
    QPainterPath path;
    if (down) {
        path.moveTo(centre.x() - 4, centre.y() - 2);
        path.lineTo(centre.x() + 4, centre.y() - 2);
        path.lineTo(centre.x(), centre.y() + 3);
    } else {
        path.moveTo(centre.x() - 2, centre.y() - 4);
        path.lineTo(centre.x() - 2, centre.y() + 4);
        path.lineTo(centre.x() + 3, centre.y());
    }
    path.closeSubpath();
    p.fillPath(path, colour);
}

} // namespace

AnkiBox::AnkiBox(QWidget* parent) : QWidget(parent) {
    hide();
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus); // the page keeps the keys and hands them on (Key)
    parent->installEventFilter(this); // its size: the box covers the whole page
    edit = new QLineEdit(this);
    edit->setFrame(false);
    edit->hide();
    edit->installEventFilter(this);
    connect(edit, &QLineEdit::editingFinished, this, [this] { EndEdit(true); });
}

void AnkiBox::SetStyle(const DictionaryPanel::Style& style_) {
    style = style_;
    QFont font = style.row;
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(style.row.pixelSize() * style.scale))));
    edit->setFont(font);
    edit->setStyleSheet(QStringLiteral("QLineEdit { background: %1; color: %2; border: 1px solid %3; padding: 0 %4px; "
                                       "selection-background-color: %3; selection-color: %1; }")
                            .arg(style.ground.name(), style.ink.name(), style.accent.name(), QString::number(std::lround(7 * style.scale))));
    QPalette palette = edit->palette();
    palette.setColor(QPalette::PlaceholderText, style.muted);
    edit->setPalette(palette);
    Place();
    update();
}

bool AnkiBox::Open() {
    if (style.scale <= 0 || !style.ink.isValid()) {
        return false;
    }
    auto& session = ReaderUi::ReaderSession::Instance();
    const auto& settings = session.Settings();
    enabled = settings.AnkiTransport() == QStringLiteral("ankiconnect");
    url = settings.AnkiConnectUrl();
    key = settings.AnkiConnectKey();
    deck = settings.AnkiDeck();
    model = settings.AnkiModel();
    tags = settings.AnkiTags();
    duplicates = settings.AnkiAllowDuplicates();
    anywhere = settings.AnkiDuplicatesAnywhere();
    update_existing = settings.AnkiUpdateExisting();
    mapping = ReaderApp::CardBuilder::ParseMapping(settings.AnkiFieldMap());
    field_order.clear();
    decks.clear();
    models.clear();
    dictionary_markers.clear();
    of_category.clear();
    try {
        // Each installed dictionary of terms has a marker of its own ({single-glossary-...}); not
        // a game's own names dictionary, whose marker is {name-glossary}.
        QStringList titles;
        const QHash<QString, QString> chosen = settings.DictionaryCategories();
        for (const ReaderApp::DictionaryInfo& info : session.Dictionaries().Dictionaries()) {
            if (info.term_count > 0 && info.scope.isEmpty()) {
                titles.append(info.title);
            }
            if (info.term_count > 0 && info.enabled) {
                of_category[ReaderApp::CardBuilder::CategoryOf(info.title, chosen, !info.scope.isEmpty())].append(info.title);
            }
        }
        dictionary_markers = ReaderApp::CardBuilder::SingleGlossaryMarkers(titles);
    } catch (const std::exception&) {
        // Without the list the common markers are still offered.
    }
    pending.clear();
    for (const ReaderUi::Miner::Pending& card : ReaderUi::Miner::PendingCards()) {
        pending.append({card.id, card.title, card.deck, card.refused, card.missing_picture, card.missing_clip});
    }
    status.clear();
    trouble = false;
    busy = false;
    more = false;
    changed = false;
    leave_asked = false;
    first_field = 0;
    hover_hit = -1;
    stop = -1;
    keys_on = false;
    menu_on = false;
    EndEdit(false);
    Place();
    show();
    raise();
    Connect(true);
    return true;
}

void AnkiBox::Play(int which) const {
    if (sound) {
        sound(which);
    }
}

void AnkiBox::Close(bool saved) {
    EndEdit(false);
    menu_on = false;
    hide();
    if (parentWidget() != nullptr) {
        parentWidget()->setFocus();
    }
    if (closed) {
        closed(saved);
    }
}

QStringList AnkiBox::Fields() const {
    // Not asked yet: what was saved, in no particular order.
    return field_order.isEmpty() ? QStringList(mapping.keys()) : field_order;
}

void AnkiBox::Save() {
    EndEdit(true);
    using Settings = ReaderApp::ReaderSettings;
    auto& settings = ReaderUi::ReaderSession::Instance().Settings();
    // Only the fields of the chosen note type are kept.
    const QStringList names = Fields();
    QMap<QString, QString> kept;
    for (const QString& name : names) {
        kept.insert(name, mapping.value(name));
    }
    // Cards with nothing in them help nobody: said here, while the fields are in front of the
    // user, instead of at the first card.
    const bool any = std::any_of(kept.cbegin(), kept.cend(), [](const QString& value) { return !value.trimmed().isEmpty(); });
    if (enabled && (deck.trimmed().isEmpty() || model.trimmed().isEmpty())) {
        status = QStringLiteral("Connect to Anki and choose a deck and note type first, or turn Anki off.");
        trouble = true;
        Play(3);
        update();
        return;
    }
    if (enabled && !names.isEmpty() && !any) {
        status = QStringLiteral("Nothing saved: map at least one field first.");
        trouble = true;
        Play(3);
        update();
        return;
    }
    settings.SetValue(Settings::KeyAnkiTransport, enabled ? QStringLiteral("ankiconnect") : QStringLiteral("none"));
    settings.SetValue(Settings::KeyAnkiConnectUrl, url.trimmed());
    settings.SetValue(Settings::KeyAnkiConnectKey, key);
    settings.SetValue(Settings::KeyAnkiDeck, deck.trimmed());
    settings.SetValue(Settings::KeyAnkiModel, model.trimmed());
    settings.SetValue(Settings::KeyAnkiFields, ReaderApp::CardBuilder::MappingToJson(kept));
    settings.SetValue(Settings::KeyAnkiTags, tags.trimmed());
    settings.SetValue(Settings::KeyAnkiDuplicates, duplicates);
    settings.SetValue(Settings::KeyAnkiDuplicatesAnywhere, anywhere);
    settings.SetValue(Settings::KeyAnkiUpdateExisting, update_existing);
    // The note type's first field is what Anki tells notes apart by: recorded while it is known,
    // so that asking "does Anki have this word" needs no extra question.
    if (!field_order.isEmpty()) {
        settings.SetValue(Settings::KeyAnkiKeyField, Settings::KeyFieldValue(model.trimmed(), field_order.first()));
    }
    settings.Sync();
    ReaderUi::Miner::Forget();
    Play(1);
    Close(true);
}

void AnkiBox::Run(std::function<std::function<void()>()> work) {
    busy = true;
    update();
    QPointer<AnkiBox> self(this);
    QThreadPool::globalInstance()->start([self, work = std::move(work)] {
        std::function<void()> done = work();
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, done = std::move(done)] {
                if (self) {
                    self->busy = false;
                    done();
                    self->update();
                }
            },
            Qt::QueuedConnection);
    });
}

void AnkiBox::TakeFields(const QStringList& names) {
    field_order = names;
    first_field = 0;
    // A note type none of whose fields has anything yet (a first setup): what its field names
    // suggest, so that a common mining note type needs no filling in by hand.
    const bool untouched = std::all_of(names.cbegin(), names.cend(), [this](const QString& field) { return mapping.value(field).isEmpty(); });
    if (untouched) {
        const auto suggested = ReaderApp::CardBuilder::SuggestMapping(names);
        for (auto it = suggested.constBegin(); it != suggested.constEnd(); ++it) {
            mapping.insert(it.key(), it.value());
        }
    }
}

void AnkiBox::Suggest() {
    const auto suggested = ReaderApp::CardBuilder::SuggestMapping(Fields());
    for (auto it = suggested.constBegin(); it != suggested.constEnd(); ++it) {
        mapping.insert(it.key(), it.value());
    }
    changed = true;
}

void AnkiBox::Connect(bool quiet) {
    if (busy) {
        return;
    }
    EndEdit(true);
    const QString address = url.trimmed();
    const QString secret = key;
    const QString wanted = model.trimmed();
    const bool choose = deck.trimmed().isEmpty() && wanted.isEmpty();
    status = QStringLiteral("Connecting…");
    trouble = false;
    Run([this, address, secret, wanted, choose, quiet]() -> std::function<void()> {
        QStringList all_decks, all_models, names;
        QString problem, first_deck, first_model;
        bool key_refused = false;
        int version = 0;
        try {
            ReaderApp::AnkiConnectClient anki(address, secret, 4000, 15000);
            version = anki.Version();
            all_decks = anki.DeckNames();
            all_models = anki.ModelNames();
            if (choose) {
                // Nothing chosen yet: the deck cards are mined into and the note type most of
                // its notes are (CardBuilder::ChooseDeck, ChooseNoteType). Shown, not saved.
                first_deck = ReaderApp::CardBuilder::ChooseDeck(all_decks);
                first_model = ReaderApp::CardBuilder::ChooseNoteType(
                    all_models,
                    [&](const QString& each) {
                        return anki
                            .FindNotesWhere(QStringLiteral("\"deck:%1\" \"note:%2\"")
                                                .arg(ReaderApp::AnkiSearch::Escape(first_deck), ReaderApp::AnkiSearch::Escape(each)))
                            .size();
                    },
                    [&](const QString& each) { return anki.FieldNames(each); });
            }
            const QString of = choose ? first_model : wanted;
            if (!of.isEmpty() && all_models.contains(of)) {
                names = anki.FieldNames(of);
            }
        } catch (const ReaderApp::AnkiKeyRefused& error) {
            problem = error.Message();
            key_refused = true;
        } catch (const ReaderApp::AnkiError& error) {
            problem = error.Message();
        }
        return [this, all_decks, all_models, names, problem, key_refused, first_deck, first_model, version, choose, quiet, wanted]() mutable {
            if (key_refused) {
                // Anki is there: the key is what to correct, also when the page connects by itself.
                trouble = true;
                more = true;
                status = problem + QStringLiteral(". Check it, then press Connect.");
                return;
            }
            if (!problem.isEmpty()) {
                // Explain connection prerequisites when the initial connect attempt fails.
                trouble = !quiet;
                status = quiet ? QStringLiteral("Couldn't connect to Anki. Open Anki with the AnkiConnect add-on (code 2055492159), then press Connect.")
                               : problem + QStringLiteral(" Anki must be open, with the AnkiConnect add-on (code 2055492159).");
                if (!quiet) {
                    more = true; // the address is the next thing to look at
                }
                return;
            }
            all_decks.sort(Qt::CaseInsensitive);
            all_models.sort(Qt::CaseInsensitive);
            decks = all_decks;
            models = all_models;
            status = QStringLiteral("Connected: %1, %2")
                         .arg(decks.size() == 1 ? QStringLiteral("1 deck") : QStringLiteral("%1 decks").arg(decks.size()),
                              models.size() == 1 ? QStringLiteral("1 note type") : QStringLiteral("%1 note types").arg(models.size()));
            Q_UNUSED(version);
            if (choose) {
                deck = first_deck;
                model = first_model;
                if (!deck.isEmpty() && !model.isEmpty()) {
                    // Enable Anki integration automatically on first setup when a deck and note type are found.
                    enabled = true;
                    changed = true;
                    status = QStringLiteral("Connected. Auto-selected deck \"%1\" and note type \"%2\". Review the fields, then Save.").arg(deck, model);
                } else {
                    status = QStringLiteral("Connected. Choose the deck and the note type your cards use, then Save.");
                }
            } else if (!wanted.isEmpty() && !models.contains(wanted)) {
                trouble = true;
                status = QStringLiteral("Anki has no note type \"%1\". Choose the one your cards use.").arg(wanted);
            }
            if (!names.isEmpty()) {
                TakeFields(names);
            }
        };
    });
}

void AnkiBox::ChooseModel(const QString& name) {
    model = name;
    changed = true;
    const QString address = url.trimmed();
    const QString secret = key;
    Run([this, address, secret, name]() -> std::function<void()> {
        QStringList names;
        QString problem;
        try {
            ReaderApp::AnkiConnectClient anki(address, secret, 4000, 15000);
            names = anki.FieldNames(name);
        } catch (const ReaderApp::AnkiError& error) {
            problem = error.Message();
        }
        return [this, names, problem] {
            if (!problem.isEmpty()) {
                status = problem;
                trouble = true;
                return;
            }
            TakeFields(names);
        };
    });
}

QStringList AnkiBox::CategoryLines() const {
    // Which dictionaries {monolingual-definition} and {bilingual-definition} take from, in the
    // user's order, and a word when a field uses one that no dictionary is set to. Said only to
    // a user whose fields take a category's definitions.
    QString used;
    for (const QString& name : Fields()) {
        used += mapping.value(name) + u' ';
    }
    QStringList lines;
    const bool any = used.contains(QStringLiteral("{monolingual-definition")) || used.contains(QStringLiteral("{bilingual-definition"));
    const auto line = [&](const QString& category, const QString& name) {
        if (!any) {
            return;
        }
        const QStringList titles = of_category.value(category);
        if (!titles.isEmpty()) {
            lines.append(name + QStringLiteral(": ") + titles.join(QStringLiteral(", ")));
        } else if (used.contains(u'{' + category + QStringLiteral("-definition"))) {
            lines.append(QStringLiteral("No dictionary is set to %1. Set one in Dictionaries, or that field stays empty.").arg(name));
        }
    };
    line(QStringLiteral("monolingual"), QStringLiteral("Monolingual"));
    line(QStringLiteral("bilingual"), QStringLiteral("Bilingual"));
    const QStringList never = of_category.value(QStringLiteral("exclude"));
    if (!never.isEmpty() && (any || used.contains(QStringLiteral("glossary")))) {
        lines.append(QStringLiteral("Never on cards: ") + never.join(QStringLiteral(", ")));
    }
    return lines;
}

QString AnkiBox::ValueOf(const QString& what) const {
    if (what == QStringLiteral("url")) {
        return url;
    }
    if (what == QStringLiteral("key")) {
        return key;
    }
    if (what == QStringLiteral("tags")) {
        return tags;
    }
    if (what == QStringLiteral("deck")) {
        return deck;
    }
    if (what == QStringLiteral("model")) {
        return model;
    }
    if (what.startsWith(QStringLiteral("field:"))) {
        return mapping.value(what.mid(6));
    }
    return {};
}

void AnkiBox::SetValue(const QString& what, const QString& value) {
    if (ValueOf(what) == value) {
        return;
    }
    if (what == QStringLiteral("url")) {
        url = value.trimmed();
    } else if (what == QStringLiteral("key")) {
        key = value;
    } else if (what == QStringLiteral("tags")) {
        tags = value.simplified();
    } else if (what == QStringLiteral("deck")) {
        deck = value.trimmed();
    } else if (what == QStringLiteral("model")) {
        model = value.trimmed();
    } else if (what.startsWith(QStringLiteral("field:"))) {
        mapping.insert(what.mid(6), value);
    } else {
        return;
    }
    changed = true;
    leave_asked = false;
}

void AnkiBox::Set(const QString& what, const QString& value) {
    SetValue(what, value);
    update();
}

void AnkiBox::Edit(const QString& what, const QRectF& at) {
    EndEdit(true);
    editing = what;
    edit_at = at;
    edit->setEchoMode(what == QStringLiteral("key") ? QLineEdit::Password : QLineEdit::Normal);
    edit->setPlaceholderText(what == QStringLiteral("tags") ? QStringLiteral("furoshiki {source} {console} {speaker}")
                             : what == QStringLiteral("key") ? QStringLiteral("Optional")
                             : what.startsWith(QStringLiteral("field:")) ? QStringLiteral("{expression}")
                                                                         : QString());
    edit->setText(ValueOf(what));
    PlaceEdit();
    edit->show();
    edit->raise();
    edit->setFocus();
    edit->selectAll();
}

void AnkiBox::EndEdit(bool keep) {
    if (editing.isEmpty()) {
        return;
    }
    const QString what = editing;
    editing.clear(); // first: hiding the line ends its editing again
    if (keep) {
        SetValue(what, edit->text());
    }
    const bool had = edit->hasFocus();
    edit->hide();
    if (had && parentWidget() != nullptr) {
        parentWidget()->setFocus();
    }
    update();
}

void AnkiBox::PlaceEdit() {
    if (editing.isEmpty()) {
        return;
    }
    const QRectF panel = Panel();
    const double s = std::max(0.01, style.scale);
    edit->setGeometry(QRectF(panel.left() + edit_at.left() * s, panel.top() + edit_at.top() * s, edit_at.width() * s, edit_at.height() * s).toRect());
}

void AnkiBox::Ask(const QString& title, const QList<Choice>& choices, int now, std::function<void(int)> take) {
    EndEdit(true);
    menu_title = title;
    menu = choices;
    menu_now = std::clamp(now, 0, std::max(0, static_cast<int>(choices.size()) - 1));
    menu_first = std::clamp(menu_now - MenuRows() / 2, 0, std::max(0, static_cast<int>(choices.size()) - MenuRows()));
    menu_take = std::move(take);
    menu_on = true;
    hover_hit = -1;
    update();
}

int AnkiBox::MenuRows() const {
    return std::min(18, static_cast<int>(menu.size()));
}

void AnkiBox::AskMarker(const QString& field, bool further) {
    // The common markers first; behind a further step the ones for a user with several
    // dictionaries: a category's definitions, and each dictionary's own.
    QList<std::pair<QString, QString>> common, others;
    for (const auto& one : ReaderApp::CardBuilder::Markers()) {
        (one.first.contains(QStringLiteral("lingual-definition")) ? others : common).append(one);
    }
    others += dictionary_markers;
    const auto& from = further ? others : common;
    QList<Choice> choices;
    QStringList values;
    if (!further) {
        choices.append({QStringLiteral("Empty"), QStringLiteral("Nothing goes in this field")});
        values.append(QString());
    }
    for (const auto& [marker, description] : from) {
        choices.append({u'{' + marker + u'}', description});
        values.append(u'{' + marker + u'}');
    }
    const bool has_more = !further && !others.isEmpty();
    if (has_more) {
        choices.append({QStringLiteral("More markers…"), QStringLiteral("One category's or one dictionary's definitions")});
    }
    const int now = static_cast<int>(values.indexOf(mapping.value(field)));
    Ask(field.toUpper(), choices, std::max(0, now), [this, field, values, has_more](int index) {
        if (has_more && index == values.size()) {
            AskMarker(field, true);
            return;
        }
        if (index >= 0 && index < values.size()) {
            SetValue(QStringLiteral("field:") + field, values[index]);
        }
    });
}

namespace {
/// Why a waiting card is not sent by itself.
QString WhyWaiting(const QString& refused, bool missing_picture, bool missing_clip) {
    if (!refused.isEmpty()) {
        return QStringLiteral("Anki error: ") + refused;
    }
    return missing_picture && missing_clip ? QStringLiteral("Screenshot and audio are no longer available")
           : missing_picture               ? QStringLiteral("Screenshot is no longer available")
                                           : QStringLiteral("Audio clip is no longer available");
}
} // namespace

void AnkiBox::AskPending() {
    pending.clear();
    for (const ReaderUi::Miner::Pending& card : ReaderUi::Miner::PendingCards()) {
        pending.append({card.id, card.title, card.deck, card.refused, card.missing_picture, card.missing_clip});
    }
    if (pending.isEmpty()) {
        update();
        return;
    }
    QList<Choice> choices;
    for (const PendingCard& card : std::as_const(pending)) {
        choices.append({card.title.isEmpty() ? QStringLiteral("Card") : card.title,
                        WhyWaiting(card.refused, card.missing_picture, card.missing_clip)});
    }
    Ask(QStringLiteral("PENDING CARDS"), choices, 0, [this](int index) { AskPendingAnswer(index); });
}

void AnkiBox::AskPendingAnswer(int index) {
    if (index < 0 || index >= pending.size()) {
        return;
    }
    const PendingCard card = pending[index];
    using Answer = ReaderUi::Miner::Answer;
    // The whole reason, which the list may have cut short.
    status = WhyWaiting(card.refused, card.missing_picture, card.missing_clip);
    trouble = true;
    QList<Choice> choices;
    QList<int> answers;
    const QString to = QStringLiteral("Deck: ") + card.deck;
    if (card.missing_picture || card.missing_clip) {
        choices.append({card.missing_picture && card.missing_clip ? QStringLiteral("Send without screenshot and audio")
                        : card.missing_picture                    ? QStringLiteral("Send without screenshot")
                                                                  : QStringLiteral("Send without audio"),
                        to});
        answers.append(static_cast<int>(Answer::SendWithoutMissing));
    } else {
        choices.append({QStringLiteral("Try again"), to});
        answers.append(static_cast<int>(Answer::Retry));
    }
    choices.append({QStringLiteral("Discard…"), QStringLiteral("Deletes the card from this computer")});
    answers.append(static_cast<int>(Answer::Discard));
    Ask(card.title.isEmpty() ? QStringLiteral("CARD") : card.title, choices, 0, [this, card, answers](int chosen) {
        if (chosen < 0 || chosen >= answers.size()) {
            return;
        }
        if (answers[chosen] != static_cast<int>(Answer::Discard)) {
            AnswerPending(card.id, answers[chosen]);
            return;
        }
        Ask(QStringLiteral("DISCARD THIS CARD?"),
            {{QStringLiteral("Keep"), {}}, {QStringLiteral("Discard"), card.title}}, 0, [this, card](int sure) {
                if (sure == 1) {
                    AnswerPending(card.id, static_cast<int>(Answer::Discard));
                }
            });
    });
}

void AnkiBox::AnswerPending(const QString& id, int answer) {
    const auto asked = static_cast<ReaderUi::Miner::Answer>(answer);
    std::function<QString()> work = ReaderUi::Miner::AnswerPending(id, asked);
    Run([this, work = std::move(work), asked] {
        const QString failure = work();
        return std::function<void()>([this, failure, asked] {
            pending.clear();
            for (const ReaderUi::Miner::Pending& card : ReaderUi::Miner::PendingCards()) {
                pending.append({card.id, card.title, card.deck, card.refused, card.missing_picture, card.missing_clip});
            }
            trouble = !failure.isEmpty();
            status = trouble ? failure
                     : asked == ReaderUi::Miner::Answer::Discard ? QStringLiteral("Card discarded.")
                                                                 : QStringLiteral("Card sent to Anki.");
            Play(trouble ? 3 : 1);
        });
    });
}

bool AnkiBox::Key(int key_) {
    if (!isVisible()) {
        return false;
    }
    if (menu_on) {
        const int count = static_cast<int>(menu.size());
        const int rows = MenuRows();
        keys_on = true;
        switch (key_) {
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_PageUp:
        case Qt::Key_PageDown: {
            const int step = key_ == Qt::Key_Up ? -1 : key_ == Qt::Key_Down ? 1 : key_ == Qt::Key_PageUp ? -rows : rows;
            const int next = std::clamp(menu_now + step, 0, std::max(0, count - 1));
            if (next != menu_now) {
                menu_now = next;
                menu_first = std::clamp(menu_first, std::max(0, menu_now - rows + 1), menu_now);
                Play(0);
            }
            break;
        }
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space: {
            menu_on = false;
            Play(1);
            const auto take = menu_take;
            if (take) {
                take(menu_now);
            }
            break;
        }
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
            menu_on = false;
            Play(2);
            break;
        default:
            break;
        }
        update();
        return true;
    }
    switch (key_) {
    case Qt::Key_Up:
    case Qt::Key_Left:
    case Qt::Key_Down:
    case Qt::Key_Right: {
        const bool back = key_ == Qt::Key_Up || key_ == Qt::Key_Left;
        if (!keys_on || stop < 0 || stop >= hits.size()) {
            keys_on = true;
            stop = std::clamp(stop, 0, std::max(0, static_cast<int>(hits.size()) - 1));
            break;
        }
        // At the list's first or last row shown: the list moves, the keys stay on the row.
        const int field = hits[stop].field;
        const int count = static_cast<int>(Fields().size());
        if (field >= 0 && (key_ == Qt::Key_Up || key_ == Qt::Key_Down)) {
            if (!back && field == first_field + field_rows - 1 && field < count - 1) {
                ++first_field;
                Play(0);
                break;
            }
            if (back && field == first_field && first_field > 0) {
                --first_field;
                Play(0);
                break;
            }
        }
        int next = stop;
        // Up and down go a row at a time (a field's row has two places), left and right a place.
        const int steps = (key_ == Qt::Key_Up || key_ == Qt::Key_Down) && field >= 0 ? 2 : 1;
        next = std::clamp(stop + (back ? -steps : steps), 0, std::max(0, static_cast<int>(hits.size()) - 1));
        if (next != stop) {
            stop = next;
            Play(0);
        }
        break;
    }
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
        first_field = std::clamp(first_field + (key_ == Qt::Key_PageUp ? -field_rows : field_rows), 0,
                                 std::max(0, static_cast<int>(Fields().size()) - field_rows));
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        if (keys_on && stop >= 0 && stop < hits.size() && hits[stop].act) {
            Play(1);
            const auto act = hits[stop].act;
            act();
        }
        break;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        if (changed && !leave_asked) {
            // Asked once: what was chosen here is lost otherwise.
            leave_asked = true;
            trouble = true;
            status = QStringLiteral("Your changes are not saved. Press Save to keep them, or Esc again to close without saving.");
            Play(3);
        } else {
            Play(2);
            Close(false);
        }
        break;
    default:
        break;
    }
    update();
    return true; // the page under it waits while the box is up
}

bool AnkiBox::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        Place();
    }
    if (watched == edit && event->type() == QEvent::KeyPress) {
        const auto* pressed = static_cast<QKeyEvent*>(event);
        if (pressed->key() == Qt::Key_Escape) {
            EndEdit(false);
            return true;
        }
        if (pressed->key() == Qt::Key_Return || pressed->key() == Qt::Key_Enter) {
            EndEdit(true);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void AnkiBox::Place() {
    if (parentWidget() != nullptr) {
        setGeometry(parentWidget()->rect());
    }
    PlaceEdit();
}

QRectF AnkiBox::Panel() const {
    const double s = std::max(0.01, style.scale);
    return QRectF((width() - BoxW * s) / 2, (height() - BoxH * s) / 2, BoxW * s, BoxH * s);
}

QPointF AnkiBox::Box(const QPointF& at) const {
    const QRectF panel = Panel();
    const double s = std::max(0.01, style.scale);
    return QPointF((at.x() - panel.left()) / s, (at.y() - panel.top()) / s);
}

int AnkiBox::HitAt(const QPointF& box) const {
    // The last drawn is on top (a list over the box).
    for (int i = static_cast<int>(hits.size()) - 1; i >= 0; --i) {
        if (hits[i].area.contains(box)) {
            return i;
        }
    }
    return -1;
}

void AnkiBox::ClickAt(const QPointF& at) {
    EndEdit(true);
    const int hit = HitAt(at);
    if (hit >= 0 && hits[hit].act) {
        const auto act = hits[hit].act;
        act();
    } else if (menu_on) {
        menu_on = false;
    }
    update();
}

void AnkiBox::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        keys_on = false;
        const int hit = HitAt(Box(event->position()));
        if (hit >= 0 && hits[hit].act) {
            Play(1);
        }
        ClickAt(Box(event->position()));
    }
    event->accept(); // nothing under the box takes a click while it is up
}

void AnkiBox::mouseDoubleClickEvent(QMouseEvent* event) {
    mousePressEvent(event);
}

void AnkiBox::mouseMoveEvent(QMouseEvent* event) {
    const int hit = HitAt(Box(event->position()));
    if (hit != hover_hit || keys_on) {
        hover_hit = hit;
        keys_on = false;
        update();
    }
    setCursor(hit >= 0 && hits[hit].act ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void AnkiBox::wheelEvent(QWheelEvent* event) {
    const int step = event->angleDelta().y() > 0 ? -2 : event->angleDelta().y() < 0 ? 2 : 0;
    if (menu_on) {
        menu_first = std::clamp(menu_first + step, 0, std::max(0, static_cast<int>(menu.size()) - MenuRows()));
    } else {
        EndEdit(true);
        first_field = std::clamp(first_field + step, 0, std::max(0, static_cast<int>(Fields().size()) - field_rows));
    }
    hover_hit = -1;
    update();
    event->accept();
}

void AnkiBox::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    // The page dimmed under it.
    p.fillRect(rect(), QColor(0, 0, 0, 140));
    const QRectF panel = Panel();
    const QColor paper = style.raised.alpha() > 0 ? style.raised : style.ground;
    p.fillRect(panel, paper);
    p.setPen(style.rule);
    p.drawRect(panel.adjusted(0.5, 0.5, -0.5, -0.5));
    p.fillRect(QRectF(panel.left(), panel.top(), panel.width(), 2), style.accent);

    p.translate(panel.topLeft());
    const double s = std::max(0.01, style.scale);
    p.scale(s, s);
    const double right = BoxW - Edge;
    QList<Hit> drawn;
    const bool live = !menu_on; // under a list the box's own places wait
    const auto lit = [&] {
        // Whether the place about to be added is the one the pointer or the keys are on.
        return live && (keys_on ? stop == drawn.size() : hover_hit == drawn.size());
    };
    const auto add = [&](const QRectF& area, std::function<void()> act, int field = -1) {
        drawn.append({area, live ? std::move(act) : std::function<void()>(), field});
    };
    const auto button = [&](double x_right, double y, const QString& text, bool strong, std::function<void()> act) {
        const double wide = QFontMetricsF(style.mono).horizontalAdvance(text) + 24;
        const QRectF box(x_right - wide, y, wide, 26);
        const bool over = lit();
        if (strong) {
            p.fillRect(box, over ? style.ink : style.accent);
        } else {
            p.setPen(QPen(over ? style.ink : style.rule, 1));
            p.setBrush(over ? QBrush(Faded(style.ink, 0.08)) : QBrush(Qt::NoBrush));
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        Put(p, style.mono, box.center().x(), y + 17, text, strong ? paper : style.ink, 2);
        add(box, std::move(act));
        return box.left();
    };
    const auto toggle = [&](double x_right, double y, const QString& text, bool on, std::function<void()> act) {
        const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(text) + 38;
        const QRectF box(x_right - wide, y, wide, 24);
        const bool over = lit();
        Put(p, style.mono_small, box.left(), y + 16, text, over || on ? style.ink : style.muted);
        const QRectF pill(box.right() - 28, y + 5.5, 28, 13);
        p.setPen(Qt::NoPen);
        p.setBrush(on ? style.accent : Faded(style.muted, 0.35));
        p.drawRoundedRect(pill, 6.5, 6.5);
        p.setBrush(on ? paper : style.ink);
        p.drawEllipse(QPointF(on ? pill.right() - 6.5 : pill.left() + 6.5, pill.center().y()), 4.5, 4.5);
        if (over && keys_on) {
            p.setPen(QPen(style.ink, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(box.adjusted(-5.5, 0.5, 5.5, -0.5));
        }
        add(box.adjusted(-5, 0, 5, 0), std::move(act));
        return box.left();
    };
    const auto value = [&](const QString& what, double x, double y, double wide, const QString& shown, const QString& empty, bool list,
                           std::function<void()> act) {
        // A value in a box of its own: typed in place, or (with the triangle) chosen from a list.
        const QRectF box(x, y, wide, 26);
        const bool over = lit();
        p.setPen(QPen(over ? style.ink : style.rule, 1));
        p.setBrush(over ? QBrush(Faded(style.ink, 0.06)) : QBrush(Qt::NoBrush));
        p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        if (editing != what) {
            const double room = wide - (list ? 34 : 16);
            Put(p, style.row, x + 8, y + 18, Fit(shown.isEmpty() ? empty : shown, style.row, room), shown.isEmpty() ? style.muted : style.ink);
        }
        if (list) {
            Arrow(p, QPointF(box.right() - 14, box.center().y()), true, over ? style.ink : style.muted);
        }
        add(box, std::move(act));
        return box;
    };

    // The head: what this is, and whether cards are added at all.
    Put(p, style.head, Edge, 34, QStringLiteral("ANKI SETUP"), style.muted);
    toggle(right, 16, QStringLiteral("ADD CARDS TO ANKI"), enabled, [this] {
        enabled = !enabled;
        changed = true;
        leave_asked = false;
    });
    p.fillRect(QRectF(Edge, 50, right - Edge, 1), style.rule);

    // Anki asked, and what it said.
    const double connect_left = Edge;
    {
        const QString said = busy ? QStringLiteral("CONNECTING…") : QStringLiteral("CONNECT");
        const double said_wide = QFontMetricsF(style.mono).horizontalAdvance(said) + 24;
        const double wide = QFontMetricsF(style.mono).horizontalAdvance(QStringLiteral("CONNECTING…")) + 24;
        button(connect_left + said_wide, 64, said, false, [this] { Connect(false); });
        double status_right = right;
        if (!busy && decks.isEmpty() && status.contains(QStringLiteral("2055492159"))) {
            status_right = button(right, 64, QStringLiteral("COPY CODE"), false, [this] {
                if (QClipboard* clip = QGuiApplication::clipboard()) {
                    clip->setText(QStringLiteral("2055492159"));
                }
                status = QStringLiteral("Copied 2055492159. Paste it in Anki › Tools › Add-ons › Get Add-ons, restart Anki, then press Connect.");
                trouble = false;
            }) - 12;
        }
        p.setFont(style.row);
        p.setPen(trouble ? style.accent : style.muted);
        QTextOption wrap;
        wrap.setWrapMode(QTextOption::WordWrap);
        wrap.setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        p.drawText(QRectF(connect_left + wide + 16, 58, std::max(80.0, status_right - connect_left - wide - 16), 40), status, wrap);
    }

    // Where the cards go.
    const auto choose = [this](const QString& title, const QStringList& from, const QString& now, std::function<void(const QString&)> take) {
        if (from.isEmpty()) {
            Connect(false); // the lists are Anki's: asked for first
            return;
        }
        QList<Choice> choices;
        for (const QString& one : from) {
            choices.append({one, {}});
        }
        Ask(title, choices, std::max(0, static_cast<int>(from.indexOf(now))), [from, take = std::move(take)](int index) {
            if (index >= 0 && index < from.size()) {
                take(from[index]);
            }
        });
    };
    Put(p, style.head, Edge, 128, QStringLiteral("DECK"), style.muted);
    value(QStringLiteral("deck"), ValueLeft, 110, 290, deck, QStringLiteral("Not chosen"), true, [this, choose] {
        choose(QStringLiteral("DECK"), decks, deck, [this](const QString& one) { SetValue(QStringLiteral("deck"), one); });
    });
    Put(p, style.head, 470, 128, QStringLiteral("NOTE TYPE"), style.muted);
    value(QStringLiteral("model"), 560, 110, right - 560, model, QStringLiteral("Not chosen"), true, [this, choose] {
        choose(QStringLiteral("NOTE TYPE"), models, model, [this](const QString& one) { ChooseModel(one); });
    });

    // What goes in each field of the note type.
    const QStringList names = Fields();
    Put(p, style.head, Edge, 164, QStringLiteral("FIELD"), style.muted);
    Put(p, style.head, ContentLeft, 164, QStringLiteral("CONTENT"), style.muted);
    if (!names.isEmpty()) {
        // A popular note type is named, as its whole template is filled in.
        const QString known = ReaderApp::CardBuilder::KnownNoteType(names);
        const QString said = known.isEmpty() ? QStringLiteral("AUTO-FILL FIELDS")
                                             : QStringLiteral("FILL FIELDS FOR %1").arg(known.toUpper());
        const double wide = QFontMetricsF(style.head).horizontalAdvance(said);
        const bool over = lit();
        Put(p, style.head, right, 164, said, over ? style.ink : style.muted, 1);
        if (over) {
            p.fillRect(QRectF(right - wide, 167, wide, 1), style.ink);
        }
        add(QRectF(right - wide - 6, 150, wide + 12, 20), [this] { Suggest(); });
    }
    p.fillRect(QRectF(Edge, ListTop - 1, right - Edge, 1), style.rule);

    // From the foot up: the buttons, what few change (More), what the categories take from.
    const double foot_top = BoxH - 56;
    const double more_tall = more ? 112 : 0;
    const QStringList category_lines = CategoryLines();
    const double note_tall = category_lines.isEmpty() ? 0 : 10 + 17 * std::min(3, static_cast<int>(category_lines.size()));
    const double list_bottom = foot_top - more_tall - note_tall - 6;
    field_rows = std::max(1, static_cast<int>(std::floor((list_bottom - ListTop) / RowTall)));
    first_field = std::clamp(first_field, 0, std::max(0, static_cast<int>(names.size()) - field_rows));
    if (names.isEmpty()) {
        Put(p, style.row, Edge, ListTop + 26, busy ? QStringLiteral("Connecting to Anki…") : QStringLiteral("Fields appear here once Anki is connected."),
            style.muted);
    }
    for (int row = 0; row < field_rows && first_field + row < names.size(); ++row) {
        const int index = first_field + row;
        const QString& name = names[index];
        const QString what = QStringLiteral("field:") + name;
        const QString content = mapping.value(name);
        const double y = ListTop + row * RowTall;
        const QRectF cell(ContentLeft - 8, y + 1, right - 30 - (ContentLeft - 8), RowTall - 2);
        const bool over_cell = lit();
        if (over_cell) {
            p.fillRect(cell, Faded(style.ink, 0.08));
            if (keys_on) {
                p.setPen(QPen(style.ink, 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(cell.adjusted(0.5, 0.5, -0.5, -0.5));
            }
        }
        Put(p, style.row, Edge, y + 18, Fit(name, style.row, ContentLeft - Edge - 16), style.ink);
        if (editing != what) {
            Put(p, style.mono, ContentLeft, y + 18, Fit(content.isEmpty() ? QStringLiteral("–") : content, style.mono, cell.width() - 16),
                content.isEmpty() ? Faded(style.muted, 0.7) : style.ink);
        }
        add(cell, [this, what, cell] { Edit(what, cell); }, index);
        // Beside it: the list of markers, each with what it gives.
        const QRectF pick(right - 28, y + 1, 28, RowTall - 2);
        const bool over_pick = lit();
        if (over_pick) {
            p.fillRect(pick, Faded(style.ink, 0.12));
        }
        Arrow(p, pick.center(), true, over_pick ? style.ink : style.muted);
        add(pick, [this, name] { AskMarker(name, false); }, index);
        p.fillRect(QRectF(Edge, y + RowTall - 0.5, right - Edge, 0.5), Faded(style.rule, 0.5));
    }
    if (names.size() > field_rows) {
        // More fields than the list shows: where it stands among them.
        const double tall = field_rows * RowTall;
        const double part = static_cast<double>(field_rows) / names.size();
        const double at = static_cast<double>(first_field) / names.size();
        p.fillRect(QRectF(BoxW - 14, ListTop + tall * at, 3, std::max(12.0, tall * part)), Faded(style.muted, 0.7));
    }
    if (!category_lines.isEmpty()) {
        double y = list_bottom + 20;
        for (int i = 0; i < std::min(3, static_cast<int>(category_lines.size())); ++i) {
            const bool warn = category_lines[i].startsWith(QStringLiteral("No dictionary"));
            Put(p, style.mono_small, Edge, y, Fit(category_lines[i], style.mono_small, right - Edge), warn ? style.accent : style.muted);
            y += 17;
        }
    }
    if (more) {
        const double y = foot_top - more_tall;
        p.fillRect(QRectF(Edge, y, right - Edge, 1), Faded(style.rule, 0.6));
        Put(p, style.head, Edge, y + 30, QStringLiteral("ADDRESS"), style.muted);
        const QRectF url_box(ValueLeft, y + 12, 290, 26);
        value(QStringLiteral("url"), url_box.x(), url_box.y(), url_box.width(), url, QStringLiteral("http://127.0.0.1:8765"), false,
              [this, url_box] { Edit(QStringLiteral("url"), url_box); });
        Put(p, style.head, 470, y + 30, QStringLiteral("API KEY"), style.muted);
        const QRectF key_box(560, y + 12, right - 560, 26);
        value(QStringLiteral("key"), key_box.x(), key_box.y(), key_box.width(), QString(key.size(), QChar(0x2022)), QStringLiteral("Optional"), false,
              [this, key_box] { Edit(QStringLiteral("key"), key_box); });
        Put(p, style.head, Edge, y + 68, QStringLiteral("TAGS"), style.muted);
        const QRectF tags_box(ValueLeft, y + 50, 290, 26);
        value(QStringLiteral("tags"), tags_box.x(), tags_box.y(), tags_box.width(), tags, QStringLiteral("furoshiki {source} {console} {speaker}"), false,
              [this, tags_box] { Edit(QStringLiteral("tags"), tags_box); });
        const double left = toggle(right, y + 51, QStringLiteral("CHECK ALL DECKS"), anywhere, [this] {
            anywhere = !anywhere;
            changed = true;
        });
        toggle(left - 26, y + 51, QStringLiteral("ALLOW DUPLICATES"), duplicates, [this] {
            duplicates = !duplicates;
            changed = true;
        });
        toggle(right, y + 80, QStringLiteral("UPDATE EXISTING CARD"), update_existing, [this] {
            update_existing = !update_existing;
            changed = true;
        });
        // Toggle buttons for inserting or removing dynamic tag placeholders from the tags field;
        // typing the placeholder directly has the same effect.
        {
            double x = ValueLeft;
            const QFontMetricsF small(style.mono_small);
            for (const auto& [label, variable] : {std::pair{QStringLiteral("GAME"), QStringLiteral("{source}")},
                                                  std::pair{QStringLiteral("CONSOLE"), QStringLiteral("{console}")},
                                                  std::pair{QStringLiteral("SPEAKER"), QStringLiteral("{speaker}")}}) {
                const bool on = tags.split(QLatin1Char(' '), Qt::SkipEmptyParts).contains(variable);
                const QString said = (on ? QStringLiteral("✓ ") : QStringLiteral("+ ")) + label;
                const QRectF box(x, y + 80, small.horizontalAdvance(said) + 16, 20);
                const bool over = lit();
                p.setPen(QPen(on ? style.accent : over ? style.ink : style.rule, 1));
                p.setBrush(on ? QBrush(Faded(style.accent, 0.18)) : over ? QBrush(Faded(style.ink, 0.08)) : QBrush(Qt::NoBrush));
                p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
                Put(p, style.mono_small, box.center().x(), y + 94, said, on || over ? style.ink : style.muted, 2);
                add(box, [this, variable = variable] {
                    if (editing == QStringLiteral("tags")) {
                        EndEdit(true);
                    }
                    QStringList now = tags.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                    if (now.contains(variable)) {
                        now.removeAll(variable);
                    } else {
                        now.append(variable);
                    }
                    SetValue(QStringLiteral("tags"), now.join(QLatin1Char(' ')));
                    update();
                });
                x = box.right() + 8;
            }
        }
    }

    // The foot.
    p.fillRect(QRectF(Edge, foot_top, right - Edge, 1), style.rule);
    {
        const QString said = QStringLiteral("MORE");
        const double wide = QFontMetricsF(style.mono_small).horizontalAdvance(said);
        const QRectF box(Edge - 4, foot_top + 16, wide + 28, 24);
        const bool over = lit();
        Arrow(p, QPointF(Edge + 5, box.center().y()), more, over || more ? style.ink : style.muted);
        Put(p, style.mono_small, Edge + 16, foot_top + 32, said, over || more ? style.ink : style.muted);
        if (over && keys_on) {
            p.setPen(QPen(style.ink, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
        }
        add(box, [this] { more = !more; });
        // Only while a waiting card needs an answer: the way to those cards.
        if (!pending.isEmpty()) {
            const QString waiting = pending.size() == 1 ? QStringLiteral("1 CARD NEEDS AN ANSWER")
                                                        : QStringLiteral("%1 CARDS NEED AN ANSWER").arg(pending.size());
            const double left = box.right() + 22;
            const QRectF link(left - 6, foot_top + 16, QFontMetricsF(style.mono_small).horizontalAdvance(waiting) + 12, 24);
            const bool on = lit();
            Put(p, style.mono_small, left, foot_top + 32, waiting, on ? style.ink : style.accent);
            if (on && keys_on) {
                p.setPen(QPen(style.ink, 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(link.adjusted(0.5, 0.5, -0.5, -0.5));
            }
            add(link, [this] { AskPending(); });
        }
    }
    const bool can_save = !enabled || (!deck.trimmed().isEmpty() && !model.trimmed().isEmpty());
    const double save_left = button(right, foot_top + 15, QStringLiteral("SAVE"), can_save, [this] { Save(); });
    button(save_left - 10, foot_top + 15, QStringLiteral("CANCEL"), false, [this] { Close(false); });

    if (menu_on) {
        // A list over the box: what can be chosen, each with what it gives.
        p.fillRect(QRectF(0, 0, BoxW, BoxH), Faded(paper, 0.72));
        const int rows = MenuRows();
        const double tall = 44 + rows * MenuRowTall + 12;
        const QRectF sheet((BoxW - MenuW) / 2, std::max(12.0, (BoxH - tall) / 2), MenuW, tall);
        add(QRectF(0, 0, BoxW, BoxH), {}); // a click beside the list puts it away
        drawn.last().act = [this] { menu_on = false; };
        p.fillRect(sheet, style.ground);
        p.setPen(style.rule);
        p.setBrush(Qt::NoBrush);
        p.drawRect(sheet.adjusted(0.5, 0.5, -0.5, -0.5));
        p.fillRect(QRectF(sheet.left(), sheet.top(), sheet.width(), 2), style.accent);
        Put(p, style.head, sheet.left() + 18, sheet.top() + 26, Fit(menu_title, style.head, MenuW - 36), style.muted);
        bool noted = false;
        double said_wide = 0;
        for (const Choice& one : std::as_const(menu)) {
            noted = noted || !one.note.isEmpty();
            said_wide = std::max(said_wide, QFontMetricsF(style.mono).horizontalAdvance(one.said));
        }
        const double note_left = sheet.left() + 18 + std::min(said_wide + 24, 300.0);
        for (int row = 0; row < rows && menu_first + row < menu.size(); ++row) {
            const int index = menu_first + row;
            const QRectF line(sheet.left() + 6, sheet.top() + 40 + row * MenuRowTall, MenuW - 12, MenuRowTall);
            const bool over = keys_on ? index == menu_now : hover_hit == drawn.size();
            if (over || (index == menu_now && !keys_on && hover_hit < 0)) {
                p.fillRect(line, over ? style.accent : Faded(style.ink, 0.1));
            }
            const QColor ink = over ? style.ground : style.ink;
            const QFont& face = noted ? style.mono : style.row;
            Put(p, face, sheet.left() + 18, line.top() + 17, Fit(menu[index].said, face, noted ? note_left - sheet.left() - 30 : MenuW - 40), ink);
            if (noted) {
                Put(p, style.row, note_left, line.top() + 17, Fit(menu[index].note, style.row, sheet.right() - note_left - 18),
                    over ? style.ground : style.muted);
            }
            drawn.append({line, [this, index] {
                              menu_on = false;
                              const auto take = menu_take;
                              if (take) {
                                  take(index);
                              }
                          }});
        }
        if (menu.size() > rows) {
            const double all = rows * MenuRowTall;
            p.fillRect(QRectF(sheet.right() - 5, sheet.top() + 40 + all * menu_first / menu.size(), 3, std::max(12.0, all * rows / menu.size())),
                       Faded(style.muted, 0.7));
        }
    }
    hits = drawn;
    if (!menu_on && keys_on) {
        stop = std::clamp(stop, 0, std::max(0, static_cast<int>(hits.size()) - 1));
    }
}

} // namespace Home
