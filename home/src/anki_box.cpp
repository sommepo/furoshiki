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
#include "anki/field_style.h"
#include "reader/desktop/anki.h"
#include "reader/desktop/card_builder.h"
#include "reader/desktop/dictionary.h"
#include "reader/desktop/settings.h"
#include "reader/qt/reader_media.h"
#include "reader/qt/reader_session.h"
#include "ask_card.h"
#include "card_preview.h"
#include "library/console_rules.h"
#include "paint_util.h"
#include "panel_paint.h"
#include "scene_store.h"

namespace Home {

namespace {

constexpr double BoxW = 880;
constexpr double BoxH = 620;
constexpr double Edge = 28;      ///< The box's margin at the left and the right
constexpr double ValueLeft = 150; ///< Where a row's value begins
constexpr double RowTall = 26;
constexpr double ListTop = 172;
constexpr double ContentLeft = 250; ///< A field's content, right of its name
constexpr double PreviewTop = 126; ///< Where the previewed card begins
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

const QString SceneMarker = QStringLiteral("{scene}");
const QString SceneText = QStringLiteral("A scene link opens the game at the line on the card. Furoshiki stores a savestate on this computer for "
                                         "each card you make, so links only work here. They work for PlayStation, PlayStation\u00A02, and PSP games.");
const QString SceneRoom = QStringLiteral("Each card takes about 2 MB for PlayStation, 4 MB for PSP, and 5 to 15 MB for PlayStation\u00A02. Saved scenes can use "
                                         "up to 5 GB. After that, the oldest ones are deleted and their links stop working. Deleting a card in Anki "
                                         "doesn't free its space.");
const QString SceneWhere = QStringLiteral("To turn off scene links for one game, open Settings › Cores, choose the console and game, then choose Anki.");

/// A console's name in a list of scene links' consoles.
QString SceneConsole(const QString& key) {
    return key == QStringLiteral("psp") ? QStringLiteral("PSP") : QString::fromStdString(::Library::ConsoleName(key.toStdString()));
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
    scenes = settings.AnkiScenes();
    scenes_off.clear();
    for (const QString& console : Scenes::Suiting()) {
        if (scenes_on && !scenes_on(console)) {
            scenes_off.append(console);
        }
    }
    scene_help = false;
    mapping = ReaderApp::CardBuilder::ParseMapping(settings.AnkiFieldMap());
    styles = ReaderApp::CardBuilder::ParseMapping(settings.AnkiFieldStyles());
    style_word = true;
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
    ClosePreview();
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
    QMap<QString, QString> kept_styles;
    for (const QString& name : names) {
        kept.insert(name, mapping.value(name));
        if (!styles.value(name).isEmpty()) {
            kept_styles.insert(name, styles.value(name));
        }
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
    if (enabled && scenes && !names.isEmpty() && SceneField().isEmpty()) {
        status = QStringLiteral("Choose a field for scene links, or turn them off.");
        trouble = true;
        more = true; // where the field is chosen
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
    settings.SetValue(Settings::KeyAnkiFieldStyles, kept_styles.isEmpty() ? QString() : ReaderApp::CardBuilder::MappingToJson(kept_styles));
    settings.SetValue(Settings::KeyAnkiTags, tags.trimmed());
    settings.SetValue(Settings::KeyAnkiDuplicates, duplicates);
    settings.SetValue(Settings::KeyAnkiDuplicatesAnywhere, anywhere);
    settings.SetValue(Settings::KeyAnkiUpdateExisting, update_existing);
    if (scenes != settings.AnkiScenes()) {
        settings.SetValue(Settings::KeyAnkiScenes, scenes);
        Scenes::Register(scenes);
    }
    for (const QString& console : Scenes::Suiting()) {
        const bool on = !scenes_off.contains(console);
        if (set_scenes_on && scenes_on && scenes_on(console) != on) {
            set_scenes_on(console, on);
        }
    }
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
    const QString scene_field = SceneField();
    const auto suggested = ReaderApp::CardBuilder::SuggestMapping(Fields());
    for (auto it = suggested.constBegin(); it != suggested.constEnd(); ++it) {
        mapping.insert(it.key(), it.value());
    }
    if (!scene_field.isEmpty()) {
        ReaderApp::CardBuilder::PlaceMarker(mapping, SceneMarker, scene_field); // no note type has a field for it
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
    if (what.startsWith(QStringLiteral("style:"))) {
        return styles.value(what.mid(6));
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
    } else if (what.startsWith(QStringLiteral("style:"))) {
        styles.insert(what.mid(6), QString::fromStdString(Anki::FieldStyle::Of(value.toStdString()).Text()));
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
    if (!further && scenes) {
        choices.append({QStringLiteral("{scene}"), QStringLiteral("Link to this scene in the game (PlayStation, PlayStation 2 and PSP)")});
        values.append(QStringLiteral("{scene}"));
    }
    const bool has_more = !further && !others.isEmpty();
    if (has_more) {
        choices.append({QStringLiteral("More markers…"), QStringLiteral("One category's or one dictionary's definitions")});
    }
    if (!further && Styled(field)) {
        choices.append({QStringLiteral("Text style…"), QStringLiteral("Bold, italic, underline and highlight")});
    }
    const int now = static_cast<int>(values.indexOf(mapping.value(field)));
    Ask(field.toUpper(), choices, std::max(0, now), [this, field, values, has_more](int index) {
        if (has_more && index == values.size()) {
            AskMarker(field, true);
            return;
        }
        if (index >= values.size()) {
            AskStyle(field, HasWord(field), 0);
            return;
        }
        if (index >= 0 && index < values.size()) {
            SetValue(QStringLiteral("field:") + field, values[index]);
        }
    });
}

QString AnkiBox::SceneField() const {
    return ReaderApp::CardBuilder::FieldWith(mapping, Fields(), SceneMarker);
}

void AnkiBox::AskScenes() {
    const auto on = [this] {
        scenes = true;
        changed = true;
        leave_asked = false;
        if (SceneField().isEmpty() && !field_order.isEmpty()) {
            AskSceneField();
        }
        update();
    };
    AskCard::Question ask;
    ask.title = QStringLiteral("Turn on scene links?");
    ask.body = SceneText + QStringLiteral("\n\n") + SceneRoom;
    ask.accept = QStringLiteral("Turn on");
    ask.page = this;
    ask.careful = true;
    if (AskCard::Open(parentWidget(), ask, [on](const QString&) { on(); }) == nullptr) {
        on();
    }
}

void AnkiBox::AskSceneField() {
    const QStringList names = field_order.mid(1);
    if (names.isEmpty()) {
        Connect(false); // the fields are Anki's: asked for first
        return;
    }
    const QString now = SceneField();
    QList<Choice> choices;
    int at = -1, empty = -1;
    for (int i = 0; i < names.size(); ++i) {
        const QString text = mapping.value(names[i]);
        const bool here = names[i] == now;
        choices.append({names[i], here ? text : text.trimmed().isEmpty() ? QStringLiteral("Empty") : QStringLiteral("After ") + text});
        at = here ? i : at;
        empty = empty < 0 && text.trimmed().isEmpty() ? i : empty;
    }
    Ask(QStringLiteral("SCENE LINK FIELD"), choices, at >= 0 ? at : empty >= 0 ? empty : static_cast<int>(names.size()) - 1, [this, names](int index) {
        if (index >= 0 && index < names.size()) {
            ReaderApp::CardBuilder::PlaceMarker(mapping, SceneMarker, names[index]);
            changed = true;
            leave_asked = false;
        }
    });
}

void AnkiBox::AskSceneConsoles(int now) {
    const QStringList consoles = Scenes::Suiting();
    QList<Choice> choices;
    for (const QString& console : consoles) {
        choices.append({SceneConsole(console), scenes_off.contains(console) ? QStringLiteral("Off") : QStringLiteral("On")});
    }
    choices.append({QStringLiteral("Done"), {}});
    Ask(QStringLiteral("SCENE LINKS FOR"), choices, now, [this, consoles](int index) {
        if (index < 0 || index >= consoles.size()) {
            return;
        }
        if (!scenes_off.removeOne(consoles[index])) {
            scenes_off.append(consoles[index]);
        }
        changed = true;
        leave_asked = false;
        AskSceneConsoles(index);
    });
}

namespace {
/// A button of the style row: the mark it turns over, its letter and its name.
struct StyleButton {
    const char* mark;
    const char* letter;
    const char* name;
};
constexpr StyleButton StyleButtons[] = {{"bold", "B", "Bold"}, {"italic", "I", "Italic"}, {"underline", "U", "Underline"}};

struct Highlight {
    const char* mark;
    const char* name;
};
constexpr Highlight Highlights[] = {{"", "None"}, {"yellow", "Yellow"}, {"green", "Green"}, {"blue", "Blue"}, {"pink", "Pink"}};

/// The highlight that is on, as its place in Highlights.
int HighlightOf(const std::string& style, bool word) {
    for (int i = 1; i < static_cast<int>(std::size(Highlights)); ++i) {
        if (Anki::HasMark(style, word, Highlights[i].mark)) {
            return i;
        }
    }
    return 0;
}

/// A highlight as the card shows it: rgba(r, g, b, a).
QColor HighlightInk(const char* name) {
    const QString css = QString::fromUtf8(Anki::HighlightColour(name).data(), static_cast<qsizetype>(Anki::HighlightColour(name).size()));
    const QStringList parts = css.mid(5, css.size() - 6).split(u',');
    if (parts.size() != 4) {
        return {};
    }
    return QColor(parts[0].trimmed().toInt(), parts[1].trimmed().toInt(), parts[2].trimmed().toInt(),
                  static_cast<int>(std::lround(parts[3].trimmed().toDouble() * 255)));
}
} // namespace

bool AnkiBox::Styled(const QString& field) const {
    return !field_order.isEmpty() && field != field_order.first() && Anki::TakesStyle(mapping.value(field).toStdString());
}

bool AnkiBox::HasWord(const QString& field) const {
    return mapping.value(field).contains(QStringLiteral("{sentence}"));
}

void AnkiBox::ToggleStyle(const QString& field, bool word, const char* mark) {
    SetValue(QStringLiteral("style:") + field, QString::fromStdString(Anki::ToggleMark(styles.value(field).toStdString(), word, mark)));
}

void AnkiBox::AskHighlight(const QString& field, bool word, std::function<void()> then) {
    QList<Choice> choices;
    for (const Highlight& one : Highlights) {
        choices.append({QString::fromUtf8(one.name), {}});
    }
    const int now = HighlightOf(styles.value(field).toStdString(), word);
    Ask(QStringLiteral("HIGHLIGHT"), choices, now, [this, field, word, now, then = std::move(then)](int index) {
        if (index != now && index >= 0 && index < static_cast<int>(std::size(Highlights))) {
            ToggleStyle(field, word, Highlights[index == 0 ? now : index].mark);
        }
        if (then) {
            then();
        }
    });
}

void AnkiBox::AskStyle(const QString& field, bool word, int now) {
    const std::string style_now = styles.value(field).toStdString();
    QList<Choice> choices;
    for (const StyleButton& one : StyleButtons) {
        choices.append({QString::fromUtf8(one.name), Anki::HasMark(style_now, word, one.mark) ? QStringLiteral("On") : QStringLiteral("Off")});
    }
    choices.append({QStringLiteral("Highlight…"), QString::fromUtf8(Highlights[HighlightOf(style_now, word)].name)});
    if (HasWord(field)) {
        choices.append({QStringLiteral("Apply to"), word ? QStringLiteral("Word") : QStringLiteral("Whole field")});
    }
    choices.append({QStringLiteral("Done"), {}});
    Ask(field.toUpper(), choices, now, [this, field, word](int index) {
        if (index < static_cast<int>(std::size(StyleButtons))) {
            ToggleStyle(field, word, StyleButtons[index].mark);
            AskStyle(field, word, index);
        } else if (index == 3) {
            AskHighlight(field, word, [this, field, word] { AskStyle(field, word, 3); });
        } else if (index == 4 && HasWord(field)) {
            AskStyle(field, !word, 4);
        }
    });
}

namespace {
/// Why a waiting card is not sent by itself.
QString WhyWaiting(const QString& refused, bool missing_picture, bool missing_clip) {
    if (!refused.isEmpty()) {
        // Furoshiki's own sentences name Anki already; what Anki itself said gets the label.
        return refused.contains(QStringLiteral("Anki")) ? refused : QStringLiteral("Anki error: ") + refused;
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

void AnkiBox::OpenPreview() {
    EndEdit(true);
    if (busy) {
        return;
    }
    card_types.clear();
    card_css.clear();
    card_type = 0;
    sample.reset();
    status.clear();
    trouble = false;
    stop = 0;
    hover_hit = -1;
    preview = new CardPreview(this);
    PlacePreview();
    LoadPreview(true, -1);
}

void AnkiBox::ClosePreview() {
    if (preview == nullptr) {
        return;
    }
    preview->hide();
    preview->deleteLater();
    preview = nullptr;
    status.clear();
    trouble = false;
    stop = -1;
    hover_hit = -1;
    update();
}

void AnkiBox::LoadPreview(bool templates, qint64 before) {
    const QString address = url.trimmed();
    const QString secret = key;
    const QString of = model.trimmed();
    Run([this, address, secret, of, templates, before]() -> std::function<void()> {
        ReaderUi::CardSample found = ReaderUi::FindCardSample(before);
        QList<Anki::CardType> types;
        QString css, problem;
        if (templates && !of.isEmpty()) {
            try {
                ReaderApp::AnkiConnectClient anki(address, secret, 4000, 15000);
                types = anki.CardTypes(of);
                css = anki.Styling(of);
            } catch (const ReaderApp::AnkiError& error) {
                types.clear();
                problem = error.Message();
            }
        }
        return [this, found, templates, types, css, problem] {
            if (preview == nullptr) {
                return;
            }
            sample = found;
            if (templates) {
                card_types = types;
                card_css = css.toStdString();
                status = problem;
                trouble = !problem.isEmpty();
            }
            ShowPreview();
        };
    });
}

void AnkiBox::ShowPreview() {
    if (preview == nullptr || !sample) {
        return;
    }
    auto& session = ReaderUi::ReaderSession::Instance();
    ReaderApp::CardContext card = sample->card;
    card.scene_url = scenes ? Scenes::LinkOf(QString(16, u'0')) : QString();
    card.dictionary_kinds = session.Settings().DictionaryKinds();
    card.dictionary_categories = session.Settings().DictionaryCategories();
    for (const QStringList& titles : std::as_const(of_category)) {
        card.dictionary_titles += titles;
    }
    const QStringList names = Fields();
    QMap<QString, QString> with = styles;
    if (!names.isEmpty()) {
        with.remove(names.first());
    }
    const QMap<QString, QString> made = ReaderApp::CardBuilder::Build(mapping, card, with);
    Anki::NoteFields fields;
    for (const QString& name : names) {
        fields.emplace_back(name.toStdString(), made.value(name).toStdString());
    }
    if (card_types.isEmpty()) {
        preview->SetPages(QString::fromStdString(Anki::FieldsPage(fields)), {});
        return;
    }
    card_type = std::clamp(card_type, 0, static_cast<int>(card_types.size()) - 1);
    const Anki::CardType& type = card_types[card_type];
    if (!trouble) {
        status = Anki::HasScript(type) ? QStringLiteral("Card scripts don't run in the preview") : QString();
    }
    preview->SetPages(QString::fromStdString(Anki::CardPage(type, card_css, fields, false)),
                      QString::fromStdString(Anki::CardPage(type, card_css, fields, true)));
}

void AnkiBox::PlacePreview() {
    if (preview == nullptr) {
        return;
    }
    const QRectF panel = Panel();
    const double s = std::max(0.01, style.scale);
    preview->setGeometry(QRectF(panel.left() + Edge * s, panel.top() + PreviewTop * s, (BoxW - 2 * Edge) * s, (BoxH - 56 - 14 - PreviewTop) * s).toRect());
    // A list over the box is over the card too.
    preview->setVisible(!menu_on);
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
    if (scene_help && key_ != Qt::Key_Return && key_ != Qt::Key_Enter && key_ != Qt::Key_Space) {
        scene_help = false; // the next key puts the explanation away; Esc does no more than that
        if (key_ == Qt::Key_Escape || key_ == Qt::Key_Backspace) {
            Play(2);
            update();
            return true;
        }
    }
    if (preview != nullptr) {
        switch (key_) {
        case Qt::Key_Up:
        case Qt::Key_Down:
            preview->ScrollBy(key_ == Qt::Key_Up ? -60 : 60);
            return true;
        case Qt::Key_PageUp:
        case Qt::Key_PageDown:
            preview->ScrollBy((key_ == Qt::Key_PageUp ? -1 : 1) * preview->height() * 4 / 5);
            return true;
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
            Play(2);
            ClosePreview();
            return true;
        default:
            break;
        }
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
        const QString field = editing.startsWith(QStringLiteral("field:")) ? editing.mid(6) : QString();
        if (pressed->modifiers() == Qt::ControlModifier && !field.isEmpty()) {
            const char* mark = pressed->key() == Qt::Key_B ? "bold" : pressed->key() == Qt::Key_I ? "italic" : pressed->key() == Qt::Key_U ? "underline" : nullptr;
            if (mark != nullptr) {
                SetValue(editing, edit->text());
                if (Styled(field)) {
                    ToggleStyle(field, style_word && HasWord(field), mark);
                    update();
                }
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void AnkiBox::Place() {
    if (parentWidget() != nullptr) {
        setGeometry(parentWidget()->rect());
    }
    PlaceEdit();
    PlacePreview();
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
    const int hit = HitAt(at);
    if (hit >= 0 && hits[hit].in_edit && !editing.isEmpty()) {
        SetValue(editing, edit->text());
    } else {
        EndEdit(true);
    }
    scene_help = false; // a click anywhere puts the explanation away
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
    if (preview != nullptr && !menu_on) {
        event->accept();
        return;
    }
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
    QRectF help_at;
    bool help_up = false;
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
        PaintSwitch(p, pill, on, style);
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

    if (preview != nullptr) {
        const double half = (right - Edge - CardPreview::Gap / s) / 2;
        Put(p, style.head, Edge, 34, QStringLiteral("CARD PREVIEW"), style.muted);
        p.fillRect(QRectF(Edge, 50, right - Edge, 1), style.rule);
        if (card_types.size() > 1) {
            value(QStringLiteral("card"), Edge, 64, 290, QString::fromStdString(card_types.value(card_type).name), QString(), true, [this] {
                QList<Choice> choices;
                for (const Anki::CardType& type : std::as_const(card_types)) {
                    choices.append({QString::fromStdString(type.name), {}});
                }
                Ask(QStringLiteral("CARD TYPE"), choices, card_type, [this](int index) {
                    card_type = index;
                    ShowPreview();
                });
            });
        }
        const QString said = busy ? QStringLiteral("Loading…") : status;
        const double said_left = card_types.size() > 1 ? Edge + 306 : Edge;
        Put(p, style.row, said_left, 82, Fit(said, style.row, right - said_left), trouble && !busy ? style.accent : style.muted);
        if (!card_types.isEmpty()) {
            Put(p, style.head, Edge, PreviewTop - 10, QStringLiteral("FRONT"), style.muted);
            Put(p, style.head, right - half, PreviewTop - 10, QStringLiteral("BACK"), style.muted);
        } else if (!busy) {
            Put(p, style.head, Edge, PreviewTop - 10, QStringLiteral("FIELDS"), style.muted);
        }
        const double close_left = button(right, BoxH - 41, QStringLiteral("CLOSE"), true, [this] { ClosePreview(); });
        button(close_left - 10, BoxH - 41, QStringLiteral("ANOTHER LINE"), false, [this] {
            if (!busy && sample) {
                // After the oldest line, and after the line that is from no game: the newest again.
                LoadPreview(false, sample->line);
            }
        });
    } else {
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
    const double more_tall = more ? 144 : 0;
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
        const bool open = editing == what;
        const std::string look = styles.value(name).toStdString();
        if (!open) {
            // The template in the style that its text gets on the card.
            QFont face = style.mono;
            face.setBold(face.bold() || Anki::HasMark(look, false, "bold"));
            face.setItalic(Anki::HasMark(look, false, "italic"));
            face.setUnderline(Anki::HasMark(look, false, "underline"));
            const QString said = Fit(content.isEmpty() ? QStringLiteral("–") : content, face, cell.width() - 16);
            if (const int colour = HighlightOf(look, false); colour > 0 && !content.isEmpty()) {
                p.fillRect(QRectF(ContentLeft - 2, y + 5, QFontMetricsF(face).horizontalAdvance(said) + 4, RowTall - 10), HighlightInk(Highlights[colour].mark));
            }
            Put(p, face, ContentLeft, y + 18, said, content.isEmpty() ? Faded(style.muted, 0.7) : style.ink);
        }
        const bool styled = Styled(name);
        const bool has_word = HasWord(name);
        // The open row has the style buttons at its right; the line typed in is shorter for them.
        const double buttons_wide = !styled ? 0 : has_word ? 4 * 26 + 118 : 4 * 26 + 6;
        const QRectF typed = cell.adjusted(0, 0, -buttons_wide, 0);
        add(cell, [this, what, typed] { Edit(what, typed); }, index);
        if (open && styled) {
            const bool word = style_word && has_word;
            double x = typed.right() + 8;
            const auto press = [&](double wide, bool on, std::function<void()> act) {
                const QRectF box(x, y + 2, wide, RowTall - 4);
                const bool over = lit();
                p.setPen(QPen(on ? style.accent : over ? style.ink : style.rule, 1));
                p.setBrush(on ? QBrush(Faded(style.accent, 0.18)) : over ? QBrush(Faded(style.ink, 0.08)) : QBrush(Qt::NoBrush));
                p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
                add(box, std::move(act), index);
                drawn.last().in_edit = true;
                x += wide + 4;
                return std::pair{box, on || over ? style.ink : style.muted};
            };
            if (has_word) {
                for (const bool to_word : {true, false}) {
                    const auto [box, ink] = press(50, word == to_word, [this, to_word] { style_word = to_word; });
                    Put(p, style.mono_small, box.center().x(), y + 17, to_word ? QStringLiteral("WORD") : QStringLiteral("FIELD"), ink, 2);
                }
            }
            for (const StyleButton& one : StyleButtons) {
                const auto [box, ink] = press(22, Anki::HasMark(look, word, one.mark), [this, name, word, mark = one.mark] { ToggleStyle(name, word, mark); });
                QFont face = style.row;
                face.setBold(one.mark == std::string_view("bold"));
                face.setItalic(one.mark == std::string_view("italic"));
                face.setUnderline(one.mark == std::string_view("underline"));
                Put(p, face, box.center().x(), y + 18, QString::fromUtf8(one.letter), ink, 2);
            }
            const int colour = HighlightOf(look, word);
            const auto [box, ink] = press(22, colour > 0, [this, name, word, what, typed] {
                AskHighlight(name, word, [this, what, typed] { Edit(what, typed); });
            });
            p.fillRect(box.adjusted(4, 4, -4, -4), HighlightInk(colour > 0 ? Highlights[colour].mark : "yellow"));
            Put(p, style.row, box.center().x(), y + 18, QStringLiteral("A"), ink, 2);
        }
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
        // Scene links: what they are, whether they are made, in which field, and for which consoles.
        {
            const QString said = QStringLiteral("SCENE LINKS");
            Put(p, style.head, Edge, y + 130, said, style.muted);
            help_at = QRectF(Edge + QFontMetricsF(style.head).horizontalAdvance(said) + 8, y + 117, 18, 18);
            const bool over = lit();
            help_up = over || scene_help;
            p.setPen(QPen(help_up ? style.ink : style.muted, 1));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(help_at.adjusted(1.5, 1.5, -1.5, -1.5));
            Put(p, style.mono_small, help_at.center().x(), help_at.center().y() + 4, QStringLiteral("?"), help_up ? style.ink : style.muted, 2);
            const bool pinned = scene_help;
            add(help_at, [this, pinned] { scene_help = !pinned; });
            const double switch_right = std::max(ValueLeft + 36, help_at.right() + 48);
            toggle(switch_right, y + 114, QString(), scenes, [this] {
                if (!scenes) {
                    AskScenes();
                    return;
                }
                scenes = false;
                changed = true;
            });
            if (scenes) {
                const double field_left = switch_right + 22;
                Put(p, style.head, field_left, y + 130, QStringLiteral("FIELD"), style.muted);
                const double field_box = field_left + QFontMetricsF(style.head).horizontalAdvance(QStringLiteral("FIELD")) + 12;
                value(QStringLiteral("scene-field"), field_box, y + 112, 450 - field_box, SceneField(), QStringLiteral("Not chosen"), true,
                      [this] { AskSceneField(); });
                Put(p, style.head, 470, y + 130, QStringLiteral("CONSOLES"), style.muted);
                QStringList on;
                for (const QString& console : Scenes::Suiting()) {
                    if (!scenes_off.contains(console)) {
                        on.append(SceneConsole(console));
                    }
                }
                value(QStringLiteral("scene-consoles"), 560, y + 112, right - 560, on.join(QStringLiteral(", ")), QStringLiteral("None"), true,
                      [this] { AskSceneConsoles(0); });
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
    const double cancel_left = button(save_left - 10, foot_top + 15, QStringLiteral("CANCEL"), false, [this] { Close(false); });
    if (!names.isEmpty()) {
        button(cancel_left - 10, foot_top + 15, QStringLiteral("PREVIEW"), false, [this] { OpenPreview(); });
    }
    if (help_up && !menu_on) {
        // What scene links are, over the rows above the question mark.
        const QString text = SceneText + QStringLiteral("\n\n") + SceneRoom + QStringLiteral("\n\n") + SceneWhere;
        const double wide = 470;
        const QRectF room = QFontMetricsF(style.row).boundingRect(QRectF(0, 0, wide - 32, 1000), Qt::TextWordWrap, text);
        const double tall = room.height() + 28;
        const QRectF sheet(Edge, help_at.top() - 8 - tall, wide, tall);
        p.fillRect(sheet, style.ground);
        p.setPen(style.rule);
        p.setBrush(Qt::NoBrush);
        p.drawRect(sheet.adjusted(0.5, 0.5, -0.5, -0.5));
        p.setFont(style.row);
        p.setPen(style.ink);
        p.drawText(sheet.adjusted(16, 14, -16, -10), Qt::TextWordWrap, text);
    }
    }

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
    if (preview != nullptr && preview->isVisible() == menu_on) {
        QMetaObject::invokeMethod(this, [this] { PlacePreview(); }, Qt::QueuedConnection);
    }
    if (!menu_on && keys_on) {
        stop = std::clamp(stop, 0, std::max(0, static_cast<int>(hits.size()) - 1));
    }
}

} // namespace Home
