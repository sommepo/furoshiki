// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "popup_editor.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QThreadPool>
#include <QTimer>
#include <SDL.h>
#include "ocr_local.h"
#include "popup_custom.h"
#include "reader/desktop/japanese_text.h"
#include "reader/desktop/popup_model.h"
#include "reader/desktop/settings.h"
#include "reader/qt/lookup_popup.h"
#include "reader/qt/popup_web.h"
#include "reader/qt/reader_session.h"
#include "reader/qt/reader_word_mark.h"
#include "reader/qt/reduced_motion.h"

namespace Home {

namespace {

constexpr int SizeLow = 70, SizeHigh = 160, SizeStep = 5;
constexpr int OpacityLow = 30, OpacityHigh = 100, OpacityStep = 5;
/// The popup over a game is as wide as this at most (LookupPopup's PageMaxWidth), and this far
/// from the window's edges and from its word.
constexpr int PopupWidth = 480, Margin = 12, Gap = 6;
/// A word's entries in the preview: as many as anyone scrolls to.
constexpr int MostEntries = 6;

QString Js(const QString& text) {
    return QString::fromUtf8(QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact)).mid(1).chopped(1);
}

int Stepped(int now, int step, int low, int high, int by) {
    return std::clamp(static_cast<int>(std::lround((now + step * by) / static_cast<double>(by))) * by, low, high);
}

bool HasKanji(const QString& text) {
    const auto all = text.toUcs4();
    return std::any_of(all.cbegin(), all.cend(), [](uint c) { return ReaderApp::JapaneseText::IsKanji(static_cast<char32_t>(c)); });
}

/// Whether a character can begin a word: kana, kanji or the marks written with them.
bool IsWritten(char32_t c) {
    return (c >= 0x3041 && c <= 0x30FF && c != 0x30FB) || ReaderApp::JapaneseText::IsKanji(c) || c == 0x3005;
}

} // namespace

PopupEditor::PopupEditor(QWidget* parent, PlaySettings& play_, QString folder_)
    : SidePage(parent, QStringLiteral("POPUP")), play(play_), folder(std::move(folder_)) {
    fonts.append({QString(), QStringLiteral("Default")});
    for (const PopupCustom::FontChoice& one : PopupCustom::FontChoices()) {
        fonts.append({one.id, one.name});
    }
}

bool PopupEditor::Open(const QList<Target>& targets_, int at_target) {
    if (!Dressed() || targets_.isEmpty()) {
        return false;
    }
    targets = targets_;
    target = std::clamp(at_target, 0, static_cast<int>(targets.size()) - 1);
    open = false;
    at = 1;
    web_ended = false;
    MakePage();
    ShowPage();
    ReadSource();
    Refresh();
    return true;
}

void PopupEditor::MakePage() {
    web = ReaderUi::PopupWeb::Create(this, ReaderUi::ReaderSession::DataDirectory() + QStringLiteral("/webview2"));
    web_missing = web == nullptr;
    if (web) {
        web->resize(PopupWidth, 60);
        sent_style.clear();
        sent_css.clear();
        sheets_sent = false;
        connect(web, &ReaderUi::PopupWeb::Message, this, &PopupEditor::PageSaid);
    }
}

void PopupEditor::Left() {
    ++reading;
    trying = inside = false;
    if (web) {
        web->hide();
        web->deleteLater();
        web = nullptr;
    }
    source = Source();
    scaled = QImage();
    read_key = 0;
    words.clear();
    word = -1;
    backdrop.clear();
}

// ---- What is set ----

PopupStyle::Layer PopupEditor::Layer() const {
    const Target& one = targets.at(target);
    return {one.console, one.game};
}

QString PopupEditor::ValueOf(const QString& key) const {
    const PopupStyle::Layer layer = Layer();
    if (const auto layered = PopupStyle::Layered(play, folder, key, layer.console, layer.game)) {
        return *layered;
    }
    // The reader's own, and not what the game playing has over it.
    return ReaderUi::ReaderSession::Instance().Settings().FileValue(key).toString();
}

void PopupEditor::Refresh() {
    const PopupStyle::Layer layer = Layer();
    choices = PopupStyle::ChoicesOn(play, folder, layer);
    in_use = PopupStyle::InUseOn(play, folder, layer);
    size = std::clamp(ValueOf(ReaderApp::ReaderSettings::KeyPopupScale).toInt(), 0, 200);
    size = size == 0 ? 100 : std::max(size, 60);
    opacity = PopupStyle::LookOf([this](const QString& key) { return ValueOf(key); }).value(QStringLiteral("opacity")).toInt();

    const QString base = in_use.style == QStringLiteral("classic") ? QStringLiteral("console") : in_use.style;
    const PopupCustom::Own own = PopupCustom::OwnOf(PopupCustom::StyleSheet()(base));
    const PopupCustom::Offered offered = PopupCustom::OfferedFor(in_use.values, own);
    const auto filled = [](const QList<PopupCustom::Swatch>& swatches) {
        QList<Colour> out;
        for (const PopupCustom::Swatch& one : swatches) {
            out.append({one.name, out.isEmpty() ? QString() : one.colour.name(), one.colour});
        }
        return out;
    };
    grounds = filled(offered.grounds);
    texts = filled(offered.texts);
    highlights = filled(offered.highlights);
    FillRows();
    PlacePopup();
    ShowPopup();
    update();
}

void PopupEditor::FillRows() {
    const bool had = at >= 0 && at < rows.size();
    const Row held = had ? rows[at] : Row::Style;
    rows = {Row::Scope, Row::Style, Row::Customise};
    if (!web_missing) {
        rows.append(Row::Try);
    }
    if (open) {
        // The classic popup is drawn by the program itself: it has no font or colours to change.
        if (in_use.style == QStringLiteral("classic")) {
            rows.append({Row::Size});
        } else {
            rows.append({Row::Font, Row::Size, Row::Ground, Row::Text, Row::Highlight, Row::Opacity});
        }
        if (PopupCustom::Any(in_use.values)) {
            rows.append(Row::Reset);
        }
    }
    if (const PopupStyle::Layer layer = Layer(); !layer.console.isEmpty() && PopupStyle::HasOwn(play, folder, layer)) {
        rows.append(Row::Shared);
    }
    if (source.screenshots) {
        rows.append({Row::Another, Row::Nsfw});
    }
    // The row in hand stays in hand where it is still there.
    const qsizetype there = rows.indexOf(held);
    at = there >= 0 ? static_cast<int>(there) : std::clamp(at, 0, static_cast<int>(rows.size()) - 1);
}

void PopupEditor::Store() {
    play.Save();
    if (changed) {
        changed();
    }
    Refresh();
}

void PopupEditor::SetCustom(const QString& key, const QString& value) {
    if (!PopupStyle::SetCustom(play, folder, Layer(), key, value)) {
        Play(3);
        return;
    }
    Store();
    Play(0);
}

void PopupEditor::SetNumber(Row row, int value) {
    const PopupStyle::Layer layer = Layer();
    if (value == (row == Row::Size ? size : opacity)) {
        return;
    }
    if (row == Row::Opacity) {
        play.Set(QStringLiteral("popup.opacity"), QString::number(value), layer.console, layer.game);
    } else if (layer.console.isEmpty()) {
        // All consoles' text size is the reader's own setting, the Text size row's.
        auto& settings = ReaderUi::ReaderSession::Instance().Settings();
        settings.SetFileValue(ReaderApp::ReaderSettings::KeyPopupScale, value);
        settings.Sync();
    } else {
        play.Set(QStringLiteral("popup.scale"), QString::number(value), layer.console, layer.game);
    }
    Store();
}

const QList<PopupEditor::Colour>& PopupEditor::ColoursOf(Row row) const {
    return row == Row::Ground ? grounds : row == Row::Text ? texts : highlights;
}

namespace {
QString KeyOf(bool ground, bool text) {
    return ground ? PopupCustom::Ground : text ? PopupCustom::Text : PopupCustom::Highlight;
}
} // namespace

int PopupEditor::ColourNow(Row row) const {
    const QColor now = QColor::fromString(in_use.values.value(KeyOf(row == Row::Ground, row == Row::Text)).toString());
    const QList<Colour>& all = ColoursOf(row);
    for (int i = 1; now.isValid() && i < all.size(); ++i) {
        if (all[i].colour.rgb() == now.rgb()) {
            return i;
        }
    }
    return 0;
}

int PopupEditor::Count() const {
    return static_cast<int>(rows.size());
}

SidePage::Line PopupEditor::LineOf(int index) const {
    const Row row = rows.value(index, Row::Style);
    Line line;
    switch (row) {
    case Row::Scope:
        line = {Line::Steps, QStringLiteral("Settings for"), targets.value(target).name};
        break;
    case Row::Style:
        line = {Line::Steps, QStringLiteral("Style"), choices.all.value(choices.now).name};
        break;
    case Row::Try:
        line = {Line::Tick, QStringLiteral("Test with controller")};
        line.on = trying;
        break;
    case Row::Customise:
        line.kind = Line::Opens;
        line.label = QStringLiteral("Customise");
        line.on = open;
        break;
    case Row::Font: {
        const QString now = in_use.values.value(PopupCustom::Font).toString();
        line = {Line::Steps, QStringLiteral("Font"), fonts.first().second};
        for (const PopupCustom::FontChoice& one : PopupCustom::FontChoices()) {
            if (one.id == now) {
                line.value = one.name;
            }
        }
        break;
    }
    case Row::Size:
        line = {Line::Slider, QStringLiteral("Text size"), QStringLiteral("%1%").arg(size),
                std::clamp((size - SizeLow) / static_cast<double>(SizeHigh - SizeLow), 0.0, 1.0)};
        break;
    case Row::Opacity:
        line = {Line::Slider, QStringLiteral("Opacity"), QStringLiteral("%1%").arg(opacity),
                std::clamp((opacity - OpacityLow) / static_cast<double>(OpacityHigh - OpacityLow), 0.0, 1.0)};
        break;
    case Row::Ground:
    case Row::Text:
    case Row::Highlight:
        line.kind = Line::Steps;
        line.label = row == Row::Ground ? QStringLiteral("Background") : row == Row::Text ? QStringLiteral("Text") : QStringLiteral("Highlight");
        line.colour = ColourNow(row);
        line.value = ColoursOf(row).value(line.colour).name;
        for (const Colour& one : ColoursOf(row)) {
            line.colours.append(one.colour);
        }
        break;
    case Row::Reset: {
        // "Reset Kon": the style by its own name, without what was changed.
        QString name = choices.all.value(choices.now).name;
        line.label = QStringLiteral("Reset %1").arg(name.remove(QStringLiteral(" · custom")));
        break;
    }
    case Row::Shared:
        line.label = targets.value(target).game.isEmpty() ? QStringLiteral("Use all consoles' settings") : QStringLiteral("Use the console's settings");
        break;
    case Row::Another:
        line.label = QStringLiteral("New screenshot");
        line.value = source.loading ? QStringLiteral("Loading…") : source.failed ? QStringLiteral("Couldn't load") : QString();
        break;
    case Row::Nsfw:
        line.kind = Line::Tick;
        line.label = QStringLiteral("Allow NSFW");
        line.on = nsfw();
        break;
    }
    line.inner = row == Row::Font || row == Row::Size || row == Row::Opacity || row == Row::Reset || !line.colours.isEmpty();
    return line;
}

void PopupEditor::Move(int step) {
    const Row row = rows.value(at, Row::Style);
    switch (row) {
    case Row::Scope:
        if (targets.size() < 2) {
            Play(3);
            return;
        }
        target = static_cast<int>((target + step + targets.size()) % targets.size());
        ReadSource();
        Refresh();
        Play(0);
        return;
    case Row::Style: {
        const int count = static_cast<int>(choices.all.size());
        PopupStyle::Choose(play, choices.all[(choices.now + step + count) % count], Layer());
        Store();
        Play(0);
        return;
    }
    case Row::Customise:
        if (open != (step > 0)) {
            Take();
        }
        return;
    case Row::Try:
        SetTrying(!trying);
        Play(1);
        return;
    case Row::Font: {
        const QString now = in_use.values.value(PopupCustom::Font).toString();
        int index = 0;
        for (int i = 0; i < fonts.size(); ++i) {
            index = fonts[i].first == now ? i : index;
        }
        SetCustom(PopupCustom::Font, fonts[(index + step + fonts.size()) % fonts.size()].first);
        return;
    }
    case Row::Size:
    case Row::Opacity: {
        const int now = row == Row::Size ? size : opacity;
        const int next = row == Row::Size ? Stepped(now, step, SizeLow, SizeHigh, SizeStep) : Stepped(now, step, OpacityLow, OpacityHigh, OpacityStep);
        Play(next == now ? 3 : 0);
        SetNumber(row, next);
        return;
    }
    case Row::Ground:
    case Row::Text:
    case Row::Highlight: {
        const int count = static_cast<int>(ColoursOf(row).size());
        TakeColour(at, (ColourNow(row) + step + count) % count);
        return;
    }
    case Row::Another:
        if (source.loading || !another) {
            Play(3);
            return;
        }
        another(targets.value(target));
        Play(1);
        SourceChanged();
        return;
    case Row::Nsfw:
        set_nsfw(!nsfw());
        Play(0);
        SourceChanged();
        return;
    case Row::Reset:
    case Row::Shared:
        return;
    }
}

void PopupEditor::Take() {
    const Row row = rows.value(at, Row::Style);
    if (row == Row::Customise) {
        open = !open;
        FillRows();
        Play(1);
        update();
    } else if (row == Row::Reset) {
        if (!PopupStyle::ResetCustom(play, folder, Layer())) {
            Play(3);
            return;
        }
        at = 2;
        Store();
        Play(1);
    } else if (row == Row::Shared) {
        PopupStyle::ClearOwn(play, folder, Layer());
        at = 0;
        Store();
        Play(1);
    } else {
        Move(1);
    }
}

void PopupEditor::Slide(int row, double along) {
    const bool sizes = rows.value(row) == Row::Size;
    const int low = sizes ? SizeLow : OpacityLow, high = sizes ? SizeHigh : OpacityHigh, by = sizes ? SizeStep : OpacityStep;
    SetNumber(sizes ? Row::Size : Row::Opacity, low + static_cast<int>(std::lround(along * (high - low) / by)) * by);
}

void PopupEditor::TakeColour(int index, int colour) {
    const Row row = rows.value(index, Row::Style);
    const QList<Colour>& all = ColoursOf(row);
    if (colour >= 0 && colour < all.size()) {
        SetCustom(KeyOf(row == Row::Ground, row == Row::Text), all[colour].value);
    }
}

// ---- The picture and its words ----

void PopupEditor::ReadSource() {
    source = source_of ? source_of(targets.value(target)) : Source();
    scaled = QImage();
    ReadWords();
}

void PopupEditor::SourceChanged() {
    if (!IsOpen()) {
        return;
    }
    ReadSource();
    Refresh();
}

void PopupEditor::ReadWords() {
    const qint64 key = source.picture.cacheKey();
    if (key == read_key && (!words.isEmpty() || !note.isEmpty())) {
        return;
    }
    read_key = key;
    const int mine = ++reading;
    words.clear();
    word = -1;
    note.clear();
    if (source.picture.isNull()) {
        return;
    }
    if (!LocalOcr::Ready(&note)) {
        return;
    }
    try {
        if (!ReaderUi::ReaderSession::Instance().Dictionaries().HasEnabledDictionaries()) {
            note = QStringLiteral("No dictionary is installed. Add one in Settings › Dictionaries");
            return;
        }
    } catch (const std::exception&) {
        return;
    }
    LocalOcr::ReadNow(this, source.picture, {QRectF(0, 0, 1, 1)},
                      [this, mine](bool ok, const QString& text, const QList<QRectF>& boxes, const QString& error) {
                          if (mine != reading) {
                              return; // another picture by now
                          }
                          if (!ok) {
                              note = error;
                              update();
                              return;
                          }
                          FindWords(text, boxes);
                      });
}

void PopupEditor::FindWords(const QString& text, const QList<QRectF>& boxes) {
    auto& session = ReaderUi::ReaderSession::Instance();
    ReaderApp::DictionaryLookup* lookup = &session.Lookup();
    const QString game = targets.value(target).game.isEmpty() ? QString() : session.NamesKey();
    const int mine = reading;
    const QPointer<PopupEditor> self(this);
    // Away from the window's thread: a text box is some dozens of lookups.
    QThreadPool::globalInstance()->start([self, mine, text, boxes, lookup, game] {
        const std::u32string letters = text.toStdU32String();
        QList<Word> found;
        if (static_cast<qsizetype>(letters.size()) == boxes.size()) {
            const auto same_row = [](const QRectF& a, const QRectF& b) {
                return !b.isEmpty() && std::abs(a.center().y() - b.center().y()) < a.height() * 0.6 && b.left() >= a.left();
            };
            for (std::size_t i = 0; i < letters.size();) {
                const QRectF first = boxes[static_cast<qsizetype>(i)];
                if (!IsWritten(letters[i]) || first.isEmpty()) {
                    ++i;
                    continue;
                }
                // To the end of its row: a word is marked as one rectangle.
                std::size_t end = i + 1;
                while (end < letters.size() && end - i < ReaderApp::DictionaryLookup::MaxScanLength &&
                       same_row(boxes[static_cast<qsizetype>(end - 1)], boxes[static_cast<qsizetype>(end)])) {
                    ++end;
                }
                std::size_t long_is = 1;
                try {
                    const QList<ReaderApp::LookupResult> results =
                        lookup->Lookup(QString::fromStdU32String(letters.substr(i, end - i)), 24, game);
                    if (!results.isEmpty()) {
                        long_is = std::clamp<std::size_t>(results.first().matched_text.toUcs4().size(), 1, end - i);
                        QRectF box = first;
                        for (std::size_t j = i; j < i + long_is; ++j) {
                            box = box.united(boxes[static_cast<qsizetype>(j)]);
                        }
                        found.append({box, results.mid(0, MostEntries)});
                    }
                } catch (const std::exception&) {
                    break; // the dictionaries are being changed: no words this time
                }
                i += long_is;
            }
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, mine, found] {
            if (!self || mine != self->reading) {
                return;
            }
            self->words = found;
            if (found.isEmpty()) {
                self->note = QStringLiteral("No Japanese text was found in this picture");
                self->update();
                return;
            }
            // The one shown at first: in the text box, where a game's lines mostly stand, a word
            // of kanji that is more than one character.
            int best = 0, best_worth = -1;
            for (int i = 0; i < found.size(); ++i) {
                const QString matched = found[i].results.first().matched_text;
                const int worth = (found[i].box.center().y() > 0.55 ? 4 : 0) + (HasKanji(matched) ? 2 : 0) + (matched.size() > 1 ? 1 : 0);
                if (worth > best_worth) {
                    best = i;
                    best_worth = worth;
                }
            }
            self->Choose(best);
        });
    });
}

void PopupEditor::Choose(int index) {
    word = index;
    PlacePopup();
    ShowPopup();
    update(PreviewArea());
}

// ---- With the controller ----

void PopupEditor::SetTrying(bool on) {
    trying = on;
    inside = false;
    pad_held = ~0U; // what is down now does nothing until it is let go
    repeat_bit = 0;
    if (web) {
        web->Call(QStringLiteral("Reader.stick(0, 0)"));
    }
    if (on && word < 0 && !words.isEmpty()) {
        Choose(0);
    } else if (web) {
        // Only the marks change: a click inside the popup goes on to what it was made on.
        web->Call(QStringLiteral("Reader.setPad(%1, %2)")
                      .arg(on ? QStringLiteral("true") : QStringLiteral("false"),
                           QString::fromUtf8(QJsonDocument(pad_keys ? pad_keys() : QJsonObject()).toJson(QJsonDocument::Compact))));
    }
    update();
}

void PopupEditor::mousePressEvent(QMouseEvent* event) {
    const bool panel = PanelArea().contains(event->position());
    if (trying && (event->button() == Qt::BackButton || event->button() == Qt::RightButton)) {
        event->accept();
        Key(Qt::Key_Escape);
        return;
    }
    const bool was = trying;
    SidePage::mousePressEvent(event);
    if (event->button() != Qt::LeftButton || !isVisible()) {
        return;
    }
    if (!panel && !was) {
        SetTrying(true);
    } else if (panel && was && trying) {
        SetTrying(false);
    }
}

bool PopupEditor::Key(int key) {
    if (!trying) {
        return SidePage::Key(key);
    }
    switch (key) {
    case Qt::Key_Left:
    case Qt::Key_Right:
        StepWord(key == Qt::Key_Left ? -1 : 1, 0);
        break;
    case Qt::Key_Up:
    case Qt::Key_Down:
        StepWord(0, key == Qt::Key_Up ? -1 : 1);
        break;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
        SetTrying(false);
        Play(2);
        break;
    default:
        break;
    }
    return true;
}

void PopupEditor::StepWord(int across, int down) {
    if (words.isEmpty()) {
        Play(3);
        return;
    }
    int next = -1;
    if (word < 0) {
        next = 0;
    } else if (across != 0) {
        next = word + across;
    } else {
        // The nearest word that begins on another line, that way.
        const QRectF from = words[word].box;
        double best = 0;
        for (int i = 0; i < words.size(); ++i) {
            const QRectF box = words[i].box;
            const double along = (box.center().y() - from.center().y()) * down;
            if (along < from.height() / 2) {
                continue;
            }
            const double far = along * 4 + std::abs(box.center().x() - from.center().x());
            if (next < 0 || far < best) {
                next = i;
                best = far;
            }
        }
    }
    if (next < 0 || next >= words.size()) {
        Play(3);
        return;
    }
    Choose(next);
}

void PopupEditor::TakePad(uint32_t down, float left_y, float right_x, float right_y) {
    const uint32_t before = std::exchange(pad_held, down);
    if (!trying || !web) {
        return;
    }
    const auto bit = [](int button) { return 1U << button; };
    const uint32_t pressed = down & ~before, released = before & ~down;
    const auto is = [&](int button) { return (pressed & bit(button)) != 0; };
    const auto call = [this](const char* what) { web->Call(QString::fromLatin1(what)); };
    // South collapses what was opened, then leaves the popup for the text, then the preview.
    if (is(SDL_CONTROLLER_BUTTON_A)) {
        if (opened) {
            call("Reader.collapse()");
        } else if (inside) {
            inside = false;
            call("Reader.stick(0, 0)");
            update();
        } else {
            SetTrying(false);
            Play(2);
        }
        return;
    }
    if (is(SDL_CONTROLLER_BUTTON_RIGHTSTICK)) {
        inside = !inside;
        call("Reader.stick(0, 0)");
        update();
        return;
    }
    // The d-pad: the words, and in the popup its entries, its dictionaries and the kanji.
    const std::pair<int, QPoint> ways[] = {{SDL_CONTROLLER_BUTTON_DPAD_LEFT, {-1, 0}}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, {1, 0}},
                                           {SDL_CONTROLLER_BUTTON_DPAD_UP, {0, -1}},   {SDL_CONTROLLER_BUTTON_DPAD_DOWN, {0, 1}}};
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const auto& [button, way] : ways) {
        const bool first = is(button);
        if (!first && (inside || repeat_bit != bit(button) || (down & bit(button)) == 0 || now < repeat_at)) {
            continue;
        }
        repeat_bit = bit(button);
        repeat_at = now + (first ? 380 : 170);
        if (!inside) {
            StepWord(way.x(), way.y());
        } else {
            web->Call(way.x() != 0 ? QStringLiteral("Reader.kanjiStep(%1)").arg(way.x()) : QStringLiteral("Reader.entry(%1)").arg(way.y()));
        }
    }
    for (const int step : {-1, 1}) {
        if (is(step < 0 ? SDL_CONTROLLER_BUTTON_LEFTSHOULDER : SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) {
            if (step < 0 ? part_before : part_after) {
                web->Call(QStringLiteral("Reader.part(%1)").arg(step));
            } else if (inside) {
                web->Call(QStringLiteral("Reader.tab(%1)").arg(step));
            } else {
                StepWord(step, 0);
            }
        }
        if ((pressed & (step < 0 ? LeftTrigger : RightTrigger)) != 0) {
            web->Call(QStringLiteral("Reader.tab(%1)").arg(step));
        }
    }
    if (is(SDL_CONTROLLER_BUTTON_B)) {
        call("Reader.morePress()");
    } else if ((released & bit(SDL_CONTROLLER_BUTTON_B)) != 0) {
        call("Reader.moreRelease()");
    }
    if (inside) {
        if (is(SDL_CONTROLLER_BUTTON_START)) {
            call("Reader.pick()");
        }
        if (std::abs(right_x - stick_x) >= 0.05F || std::abs(right_y - stick_y) >= 0.05F) {
            stick_x = right_x;
            stick_y = right_y;
            web->Call(QStringLiteral("Reader.stick(%1, %2)").arg(static_cast<double>(right_x), 0, 'f', 2).arg(static_cast<double>(right_y), 0, 'f', 2));
        }
    }
    const float scroll = inside ? left_y : right_y;
    if (std::abs(scroll) >= 0.25F) {
        web->Call(QStringLiteral("Reader.scrollBy(%1)").arg(static_cast<int>(scroll * std::abs(scroll) * 26.0F)));
    }
}

void PopupEditor::PointPreview(const QPointF& at_point) {
    const QRectF picture = PictureArea();
    for (int i = 0; i < words.size(); ++i) {
        const QRectF& box = words[i].box;
        const QRectF area(picture.left() + box.left() * picture.width(), picture.top() + box.top() * picture.height(),
                          box.width() * picture.width(), box.height() * picture.height());
        if (area.contains(at_point)) {
            setCursor(Qt::PointingHandCursor);
            if (i != word) {
                Choose(i);
            }
            return;
        }
    }
}

void PopupEditor::PointAt(const QPointF& sheet) {
    PointPreview(QPointF(sheet.x() * width() / 1280.0, sheet.y() * height() / 720.0));
}

QString PopupEditor::Said() const {
    QStringList out;
    for (int i = 0; i < Count(); ++i) {
        const Line line = LineOf(i);
        out.append(line.value.isEmpty() ? line.label : line.label + QLatin1Char('=') + line.value);
    }
    QStringList found;
    for (const Word& one : words) {
        found.append(QStringLiteral("%1@%2,%3").arg(one.results.first().matched_text)
                         .arg(std::lround((PictureArea().left() + one.box.center().x() * PictureArea().width()) * 1280 / std::max(1, width())))
                         .arg(std::lround((PictureArea().top() + one.box.center().y() * PictureArea().height()) * 720 / std::max(1, height()))));
    }
    return QStringLiteral("%1 | words: %2 | word: %3 | note: %4")
        .arg(out.join(QStringLiteral(" / ")), found.join(QLatin1Char(' ')),
             word >= 0 ? words[word].results.first().expression : QString(), note);
}

// ---- The preview ----

QRectF PopupEditor::PictureArea() const {
    const QRectF stage(0, 0, PanelArea().left(), height());
    const double aspect = source.aspect > 0 ? source.aspect : 16.0 / 9.0;
    QSizeF fit(stage.height() * aspect, stage.height());
    if (fit.width() > stage.width()) {
        fit = QSizeF(stage.width(), stage.width() / aspect);
    }
    return QRectF(QPointF(stage.center().x() - fit.width() / 2, stage.center().y() - fit.height() / 2), fit);
}

QRectF PopupEditor::WordArea() const {
    const QRectF picture = PictureArea();
    // Without a word, where a line of text mostly stands.
    const QRectF box = word >= 0 ? words[word].box : QRectF(0.3, 0.74, 0.1, 0.04);
    return QRectF(picture.left() + box.left() * picture.width(), picture.top() + box.top() * picture.height(), box.width() * picture.width(),
                  box.height() * picture.height());
}

void PopupEditor::Resized() {
    scaled = QImage();
    if (isVisible() && !targets.isEmpty()) {
        PlacePopup();
        ShowPopup();
    }
}

void PopupEditor::PlacePopup() {
    if (!web) {
        return;
    }
    const QRectF stage = PreviewArea(), mark = WordArea();
    const int set = PopupStyle::LookOf([this](const QString& key) { return ValueOf(key); }).value(QStringLiteral("width")).toInt();
    const int wide = std::min(static_cast<int>((set > 0 ? set : PopupWidth) * size / 100.0), static_cast<int>(stage.width()) - 2 * Margin);
    const int above_room = static_cast<int>(mark.top()) - Gap - Margin, below_room = static_cast<int>(stage.bottom() - mark.bottom()) - Gap - Margin;
    below = below_room > above_room;
    room = std::max(60, below ? below_room : above_room);
    const int left = std::clamp(static_cast<int>(mark.left()) - 20, Margin, std::max(Margin, static_cast<int>(stage.right()) - wide - Margin));
    const int tall = std::clamp(wanted, 40, room);
    const QRect place(left, below ? static_cast<int>(mark.bottom()) + Gap : static_cast<int>(mark.top()) - Gap - tall, wide, tall);
    if (web->geometry() != place) {
        web->setGeometry(place);
    }
    // The picture behind the popup goes into its page, so that the popup is as see-through there as
    // over a game whatever the engine does with the window under it.
    const QRect behind(left, below ? place.top() : place.bottom() + 1 - room, wide, room);
    const double ratio = devicePixelRatioF();
    QImage cut((QSizeF(behind.size()) * ratio).toSize(), QImage::Format_RGB32);
    cut.fill(Qt::black);
    if (!source.picture.isNull()) {
        QPainter p(&cut);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.scale(ratio, ratio);
        p.translate(-behind.topLeft());
        p.drawImage(PictureArea(), source.picture);
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    cut.save(&buffer, "JPG", 90);
    backdrop = QStringLiteral("url(data:image/jpeg;base64,%1) left %2 / %3px %4px no-repeat")
                   .arg(QString::fromLatin1(bytes.toBase64()), below ? QStringLiteral("top") : QStringLiteral("bottom"))
                   .arg(behind.width()).arg(behind.height());
}

void PopupEditor::ShowPopup() {
    if (!web) {
        return;
    }
    auto& settings = ReaderUi::ReaderSession::Instance().Settings();
    const QString style_name = in_use.style == QStringLiteral("classic") ? QStringLiteral("console") : in_use.style;
    QJsonArray entries;
    if (word >= 0) {
        const QHash<QString, QString> kinds = settings.DictionaryKinds();
        for (const ReaderApp::LookupResult& result : words[word].results) {
            QJsonObject entry = ReaderApp::PopupModel::Entry(result, QString(), kinds);
            entry.insert(QStringLiteral("unknown"), entries.isEmpty());
            entries.append(entry);
        }
    } else {
        entries = ReaderApp::PopupModel::Sample();
    }
    const QString mark = ValueOf(QStringLiteral("reader_popup_mark_unknown"));
    QJsonObject model{{QStringLiteral("entries"), entries},
                      {QStringLiteral("corner"), settings.CardCorner()},
                      {QStringLiteral("duplicates"), false},
                      {QStringLiteral("markUnknown"), mark != QStringLiteral("false") && mark != QStringLiteral("0")},
                      {QStringLiteral("scale"), size},
                      {QStringLiteral("choose"), true},
                      {QStringLiteral("pad"), trying},
                      {QStringLiteral("tellPress"), true},
                      {QStringLiteral("keys"), pad_keys ? pad_keys() : QJsonObject()},
                      {QStringLiteral("still"), ReaderUi::ReducedMotion()},
                      {QStringLiteral("look"), PopupStyle::LookOf([this](const QString& key) { return ValueOf(key); })},
                      {QStringLiteral("labels"), QJsonObject{{QStringLiteral("forms"), QStringLiteral("forms")},
                                                                   {QStringLiteral("more"), QStringLiteral("more")}}}};
    if (!sheets_sent) {
        QJsonObject sheets;
        const QHash<QString, QString> all = ReaderUi::ReaderSession::Instance().Dictionaries().Styles();
        for (auto it = all.cbegin(); it != all.cend(); ++it) {
            sheets.insert(it.key(), it.value());
        }
        model.insert(QStringLiteral("styles"), sheets);
        sheets_sent = true;
    }
    web->Call(QStringLiteral("document.documentElement.style.background = %1").arg(Js(backdrop)));
    if (style_name != sent_style) {
        web->Call(QStringLiteral("Reader.setStyle(\"console\", %1)").arg(Js(ReaderUi::LookupPopup::ConsoleStyle())));
        web->Call(QStringLiteral("Reader.setStyle(\"theme\", %1)").arg(Js(ReaderUi::LookupPopup::ThemeStyle(style_name))));
        sent_style = style_name;
    }
    QString css = ValueOf(QStringLiteral("reader_popup_css"));
    if (opacity < 100) {
        css += QStringLiteral("\n.popup { -webkit-backdrop-filter: blur(8px); backdrop-filter: blur(8px); }\n");
    }
    if (css != sent_css) {
        web->SetUserStyle(css);
        sent_css = css;
    }
    part_before = part_after = opened = false;
    web->Call(QStringLiteral("Reader.show(%1)").arg(QString::fromUtf8(QJsonDocument(model).toJson(QJsonDocument::Compact))));
    web->show();
    web->raise();
}

void PopupEditor::PageSaid(const QJsonObject& message) {
    const QString type = message.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("failed") || type == QStringLiteral("gone")) {
        web_missing = true;
        if (web) {
            web->hide();
            web->deleteLater();
            web = nullptr;
        }
        if (type == QStringLiteral("gone") && !std::exchange(web_ended, true)) {
            MakePage();
            Refresh();
        }
        update();
        return;
    }
    if (type == QStringLiteral("press")) {
        if (!trying) {
            SetTrying(true);
        }
        return;
    }
    if (type == QStringLiteral("parts")) {
        part_before = message.value(QStringLiteral("before")).toBool();
        part_after = message.value(QStringLiteral("after")).toBool();
        return;
    }
    if (type == QStringLiteral("opened")) {
        opened = message.value(QStringLiteral("on")).toBool();
        update();
        return;
    }
    if (type != QStringLiteral("size")) {
        return;
    }
    const auto& settings = ReaderUi::ReaderSession::Instance().Settings();
    const auto whole = [&](const char* key, double otherwise) {
        return static_cast<int>(std::ceil(message.value(QLatin1String(key)).toDouble(otherwise)));
    };
    const int content = whole("height", 0), entry = whole("fit", content), need = whole("need", 0);
    // As tall as it would be over a game: its entry, or the height set.
    const int tall = settings.PopupFitEntry() ? std::min(entry, height() * ReaderApp::ReaderSettings::PopupFitLimitPercent / 100)
                                              : std::min(content, std::max(need, height() * settings.PopupHeightPercent() / 100));
    // After the message: WebView2 can freeze when it is resized from inside its own callback.
    QTimer::singleShot(0, this, [this, tall] {
        wanted = tall;
        if (web) {
            const int high = std::clamp(wanted, 40, room);
            const QRect now = web->geometry();
            const QRect place(now.left(), below ? now.top() : now.bottom() + 1 - high, now.width(), high);
            if (place != now) {
                web->setGeometry(place);
            }
        }
    });
}

void PopupEditor::PaintPreview(QPainter& p) {
    const QRectF picture = PictureArea();
    if (!source.picture.isNull()) {
        const double ratio = devicePixelRatioF();
        if (scaled.isNull()) {
            scaled = source.picture.scaled((picture.size() * ratio).toSize(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            scaled.setDevicePixelRatio(ratio);
        }
        p.drawImage(picture.topLeft(), scaled);
    }
    if (word >= 0) {
        const auto& settings = ReaderUi::ReaderSession::Instance().Settings();
        ReaderUi::WordMark::Draw(p, {WordArea()}, settings.WordMark(),
                                 ReaderUi::WordMark::ColourOf(settings.WordMarkColour(), QColor(0xff, 0xd5, 0x4f)), false);
    }
    const QString said = web_missing ? QStringLiteral("The popup can't be shown on this computer")
                         : trying && try_words && note.isEmpty() ? try_words(inside, opened) : note;
    if (!said.isEmpty()) {
        // Along the stage's foot, on a ground of its own: the picture can have any colour.
        const double s = Scale();
        QFont face = style.row;
        face.setPixelSize(std::max(1, static_cast<int>(std::lround(13 * s))));
        p.setFont(face);
        const QRectF strip(0, height() - 34 * s, PanelArea().left(), 34 * s);
        p.fillRect(strip, style.ground);
        p.setPen(style.muted);
        p.drawText(strip.adjusted(14 * s, 0, -14 * s, 0), Qt::AlignVCenter | Qt::AlignLeft, said);
    }
    if (trying) {
        const double thick = std::max(1.0, std::round(3 * Scale()));
        const QRectF stage(0, 0, PanelArea().left(), height());
        p.setPen(QPen(style.accent, thick, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRect(stage.adjusted(thick / 2, thick / 2, -thick / 2, -thick / 2));
    }
}

void PopupEditor::PaintPanel(QPainter& p) {
    // Which side has the controller and the keyboard: the picture framed and the panel dimmed.
    if (!trying) {
        return;
    }
    QColor shade = style.ground;
    shade.setAlphaF(0.55F);
    p.fillRect(PanelArea(), shade);
}

} // namespace Home
